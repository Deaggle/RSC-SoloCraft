"""Exercise the native SQLite loader with disposable schemas and no network."""

from contextlib import closing
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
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

    def check_server(self, name, valid):
        config = ROOT / "src/server" / name / f"{name}.conf.dist"
        executable = BIN / (name + (".exe" if os.name == "nt" else ""))
        result = subprocess.run([executable, "-c", config, "--check-databases"], cwd=self.root,
                                env={k: v for k, v in os.environ.items() if not k.startswith("TC_")},
                                capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 0 if valid else 1, (result.stdout + result.stderr)[-2000:])

    def test_prepare_all_statements_without_changing_files(self):
        files = {path: path.read_bytes() for path in self.data.glob("*.db")}
        self.check_server("authserver", True)
        self.check_server("worldserver", True)
        for path, contents in files.items():
            self.assertEqual(path.read_bytes(), contents, path.name)

    def test_missing_database_is_not_created(self):
        path = self.data / "characters.db"
        path.unlink()
        self.check_server("worldserver", False)
        self.assertFalse(path.exists())

    def test_reject_unsupported_version(self):
        with closing(sqlite3.connect(self.data / "auth.db")) as db:
            db.execute("PRAGMA user_version = 2")
        self.check_server("authserver", False)

    def test_reject_missing_table(self):
        with closing(sqlite3.connect(self.data / "world.db")) as db:
            db.execute("DROP TABLE linked_respawn")
        self.check_server("worldserver", False)


if __name__ == "__main__":
    unittest.main()
