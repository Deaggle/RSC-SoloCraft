"""Integration checks with private copies of a populated RSC installation."""

from contextlib import closing
import os
from pathlib import Path
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time
import unittest

from import_sqlite import ROOT

BIN = Path(os.environ.get("RSC_BIN", ROOT / "build-sqlite/bin/Release/bin")).resolve()
RUNTIME = BIN / ("RSC.Runtime.exe" if os.name == "nt" else "RSC.Runtime")
LOCAL = ROOT / "local"


def listener():
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    sock.listen()
    return sock


@unittest.skipUnless((LOCAL / "sqlite/world.db").is_file() and (LOCAL / "terrain").is_dir(),
                     "requires the local world database and extracted terrain")
class RuntimeTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.data = self.root / "local/sqlite"
        self.data.mkdir(parents=True)
        for name in ("auth.db", "characters.db", "world.db"):
            source = (LOCAL / "sqlite" / name).as_uri() + "?mode=ro"
            with closing(sqlite3.connect(source, uri=True)) as db, closing(sqlite3.connect(self.data / name)) as copy:
                db.backup(copy)

        with listener() as auth, listener() as world:
            self.auth = auth.getsockname()[1]
            self.world = world.getsockname()[1]
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("TC_")}
        self.log = self.root / "runtime.log"
        self.config = self.root / "runtime.conf"

    def command(self):
        config = (ROOT / "src/server/runtime/RSC.Runtime.conf.dist").read_text(encoding="utf-8")
        config = config.replace("local/terrain", (LOCAL / "terrain").as_posix())
        config = config.replace("RealmServerPort = 3724", f"RealmServerPort = {self.auth}")
        config = config.replace("WorldServerPort = 8085", f"WorldServerPort = {self.world}")
        self.config.write_text(config, encoding="utf-8")
        return [RUNTIME, "-c", self.config]

    def assert_rejected(self, reason):
        result = subprocess.run(self.command(), cwd=self.root, env=self.env, capture_output=True, timeout=100)
        self.assertEqual(result.returncode, 1, (result.stdout + result.stderr)[-1500:])
        self.assertIn(reason, result.stderr)

    def test_ambiguous_accounts_are_not_reassigned(self):
        with closing(sqlite3.connect(self.data / "auth.db")) as db:
            db.executemany("INSERT INTO account(username, salt, verifier) VALUES (?,zeroblob(32),zeroblob(32))",
                           [("RSC_TEST_ONE",), ("RSC_TEST_TWO",)])
            db.commit()
            accounts = db.execute("SELECT id, username FROM account ORDER BY id").fetchall()
            self.assert_rejected(b"World initialization failed")
            self.assertEqual(db.execute("SELECT id, username FROM account ORDER BY id").fetchall(), accounts)

    def test_auth_failure_releases_world(self):
        with listener() as occupied:
            self.auth = occupied.getsockname()[1]
            self.assert_rejected(b"Authentication initialization failed")
        self.assert_stopped()

    def assert_stopped(self):
        for port in (self.auth, self.world):
            with socket.socket() as sock:
                self.assertNotEqual(sock.connect_ex(("127.0.0.1", port)), 0)
        with closing(sqlite3.connect(self.data / "auth.db")) as db:
            self.assertEqual(db.execute("SELECT flag & 2 FROM realmlist").fetchall(), [(2,)])

    def test_client_exit_and_duplicate_runtime(self):
        client = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(180)"])
        try:
            with self.log.open("wb") as output:
                runtime = subprocess.Popen(self.command() + ["--client-pid", str(client.pid)],
                                           cwd=self.root, env=self.env, stdout=output, stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + 100
                while b"RSC.Runtime ready" not in self.log.read_bytes():
                    if runtime.poll() is not None or time.monotonic() > deadline:
                        self.fail(self.log.read_bytes()[-1500:])
                    time.sleep(0.2)
                for port in (self.auth, self.world):
                    with socket.create_connection(("127.0.0.1", port), timeout=2):
                        pass
                self.assert_rejected(b"already using this save")
                client.kill()
                client.wait()
                self.assertEqual(runtime.wait(timeout=45), 0, self.log.read_bytes()[-1500:])
            finally:
                if runtime.poll() is None:
                    runtime.terminate()
                    runtime.wait(timeout=45)
        finally:
            if client.poll() is None:
                client.kill()
                client.wait()
        self.assert_stopped()


if __name__ == "__main__":
    unittest.main()
