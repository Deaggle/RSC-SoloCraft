"""Exercise the native SQLite loader with disposable schemas and no network."""

from contextlib import closing
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import time
import unittest

from import_sqlite import ROOT, read_schema

BIN = Path(os.environ.get("RSC_BIN", ROOT / "build-sqlite/bin/Release/bin")).resolve()


class SQLiteLoaderTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.data = self.root / "local/sqlite"
        self.data.mkdir(parents=True)
        for name in ("auth", "characters", "world"):
            with closing(sqlite3.connect(self.data / f"{name}.db")) as db:
                db.executescript(read_schema(name))
                self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (1,))

        self.command = [BIN / ("RSC.Runtime.exe" if os.name == "nt" else "RSC.Runtime"),
                        "-c", ROOT / "src/server/runtime/RSC.Runtime.conf.dist"]
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("TC_")}

    def check_runtime(self, valid, *args, migrate=False):
        option = "--migrate-databases" if migrate else "--check-databases"
        result = subprocess.run([*self.command, option, *args], cwd=self.root, env=self.env,
                                capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 0 if valid else 1, (result.stdout + result.stderr)[-2000:])
        return result

    def test_single_profile_migration_is_idempotent(self):
        path = self.data / "auth.db"
        with closing(sqlite3.connect(path)) as db:
            db.execute("INSERT INTO account(id,username,salt,verifier) VALUES(7,'existing',randomblob(32),randomblob(32))")
            db.execute("INSERT INTO realmlist(id,name) VALUES(4,'Local')")
            db.commit()
            original = db.execute("SELECT * FROM account").fetchone()
        self.check_runtime(True, migrate=True)
        contents = path.read_bytes()
        self.check_runtime(True, migrate=True)
        self.check_runtime(True)
        self.assertEqual(path.read_bytes(), contents)
        with closing(sqlite3.connect(path)) as db:
            self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (2,))
            self.assertEqual(db.execute("SELECT * FROM account").fetchone(), original)
            self.assertEqual(db.execute("SELECT id,name FROM realmlist").fetchall(), [(4, "Local")])
            with self.assertRaises(sqlite3.IntegrityError):
                db.execute("INSERT INTO account(username,salt,verifier) VALUES('new',zeroblob(32),zeroblob(32))")
            with self.assertRaises(sqlite3.IntegrityError):
                db.execute("INSERT INTO realmlist(name) VALUES('Other')")

    def test_duplicate_realms_roll_back_first_index(self):
        path = self.data / "auth.db"
        with closing(sqlite3.connect(path)) as db:
            db.executemany("INSERT INTO realmlist(name) VALUES(?)", [("One",), ("Two",)])
            db.commit()
        original = path.read_bytes()
        for migrate in (False, True):
            self.assertIn(b"002_single_profile.sql", self.check_runtime(False, migrate=migrate).stderr)
            self.assertEqual(path.read_bytes(), original)

    def test_failed_validation_rolls_back_pending_auth_update(self):
        path = self.data / "auth.db"
        original = path.read_bytes()
        with closing(sqlite3.connect(self.data / "world.db")) as db:
            db.execute("DROP TABLE linked_respawn")
        self.check_runtime(False, migrate=True)
        self.assertEqual(path.read_bytes(), original)

    def test_invalid_foreign_keys_block_updates(self):
        path = self.data / "auth.db"
        with closing(sqlite3.connect(path)) as db:
            db.execute("PRAGMA foreign_keys = OFF")
            db.execute("INSERT INTO rbac_linked_permissions VALUES(1,2)")
            db.commit()
        original = path.read_bytes()
        self.check_runtime(False, migrate=True)
        self.assertEqual(path.read_bytes(), original)

    def test_interrupted_migration_can_be_restarted(self):
        path = self.data / "auth.db"
        original = path.read_bytes()
        # Hold the next database while auth has a pending schema transaction.
        with closing(sqlite3.connect(self.data / "characters.db")) as blocker:
            blocker.execute("BEGIN EXCLUSIVE")
            with subprocess.Popen([*self.command, "--migrate-databases"], cwd=self.root, env=self.env,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as process:
                try:
                    deadline = time.monotonic() + 4
                    while not (self.data / "auth.db-journal").exists():
                        if process.poll() is not None or time.monotonic() > deadline:
                            self.fail("No pending auth transaction")
                        time.sleep(0.01)
                finally:
                    if process.poll() is None:
                        process.kill()
                    process.wait(timeout=10)
        with closing(sqlite3.connect(path)) as db:
            self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (1,))
        self.assertEqual(path.read_bytes(), original)
        self.check_runtime(True, migrate=True)

    def test_check_and_migrate_are_exclusive(self):
        self.check_runtime(False, "--migrate-databases")

    def test_prepare_all_statements_without_changing_files(self):
        files = {path: path.read_bytes() for path in self.data.glob("*.db")}
        self.check_runtime(True)
        for path, contents in files.items():
            self.assertEqual(path.read_bytes(), contents, path.name)

    def test_runtime_cannot_launch_a_client(self):
        for option in ("--client", "--wine"):
            result = self.check_runtime(False, option, str(os.getpid()))
            self.assertIn(option.encode(), result.stderr)

    def test_runtime_rejects_invalid_client_pid(self):
        self.assertIn(b"positive client PID", self.check_runtime(False, "--client-pid", "0").stderr)

    def test_missing_database_is_not_created(self):
        path = self.data / "characters.db"
        path.unlink()
        self.check_runtime(False)
        self.check_runtime(False, migrate=True)
        self.assertFalse(path.exists())

    def test_reject_unsupported_version(self):
        with closing(sqlite3.connect(self.data / "auth.db")) as db:
            db.execute("PRAGMA user_version = 999")
        self.check_runtime(False)
        self.check_runtime(False, migrate=True)

    def test_reject_missing_table(self):
        with closing(sqlite3.connect(self.data / "world.db")) as db:
            db.execute("DROP TABLE linked_respawn")
        self.check_runtime(False)


if __name__ == "__main__":
    unittest.main()
