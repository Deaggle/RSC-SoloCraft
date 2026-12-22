"""Integration checks with private copies of a populated RSC installation."""

from contextlib import closing, contextmanager
import hashlib
import os
from pathlib import Path
import socket
import sqlite3
import struct
import subprocess
import sys
import tempfile
import time
import unittest

from import_sqlite import ROOT, read_schema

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
        path = self.data / "auth.db"
        path.unlink()
        with closing(sqlite3.connect(path)) as db:
            db.executescript(read_schema("auth"))
            db.executemany("INSERT INTO account(username, salt, verifier) VALUES (?,zeroblob(32),zeroblob(32))",
                           [("RSC_TEST_ONE",), ("RSC_TEST_TWO",)])
            db.commit()
            accounts = db.execute("SELECT id, username FROM account ORDER BY id").fetchall()
            self.assert_rejected(b"002_single_profile.sql")
            self.assertEqual(db.execute("SELECT id, username FROM account ORDER BY id").fetchall(), accounts)

    def add_deleted_character(self, foreign=False):
        with closing(sqlite3.connect(self.data / "auth.db")) as db:
            owner = db.execute("SELECT id FROM account").fetchone()[0]
        with closing(sqlite3.connect(self.data / "characters.db")) as db:
            db.execute("INSERT INTO characters(guid,account,taximask,deleteInfos_Account,deleteInfos_Name,deleteDate) "
                       "SELECT COALESCE(MAX(guid),0)+1,0,'',?,'Deleted',? FROM characters",
                       (owner + int(foreign), int(time.time())))
            db.commit()

    def test_reject_deleted_character_from_another_account(self):
        self.add_deleted_character(foreign=True)
        self.assert_rejected(b"World initialization failed")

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

    @contextmanager
    def running(self):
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
                yield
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

    def test_client_exit_and_duplicate_runtime(self):
        with self.running():
            for port in (self.auth, self.world):
                with socket.create_connection(("127.0.0.1", port), timeout=2):
                    pass
            self.assert_rejected(b"already using this save")
            migration = subprocess.run(self.command() + ["--migrate-databases"], cwd=self.root,
                                       env=self.env, capture_output=True, timeout=10)
            self.assertIn(b"already using this save", migration.stderr)
            with closing(sqlite3.connect(self.data / "auth.db")) as db:
                self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (2,))
                self.assertEqual(db.execute("SELECT port,flag & 2 FROM realmlist").fetchall(), [(self.world, 0)])

    @unittest.skipUnless(os.environ.get("RSC_TEST_BOTTLE"), "requires a disposable Whisky bottle and RSCClientTest")
    def test_warcraftxl_startup(self):
        import shutil

        binaries = ROOT / "build-wxl-client"
        profile = self.root / "Test client"
        extension = profile / "Extensions/RSCClient"
        extension.mkdir(parents=True)
        shutil.copy2(binaries / "RSCClient.dll", extension)
        host = profile / "RSCClientTest.exe"
        shutil.copy2(binaries / host.name, host)
        shutil.copy2(host, profile / "RSC.Runtime.exe")
        realm = profile / "Data/enUS/realmlist.wtf"
        realm.parent.mkdir(parents=True)
        realm.write_text("set realmlist 127.0.0.1\n")
        settings = profile / "WTF/Config.wtf"
        settings.parent.mkdir()
        settings.write_text('SET realmList "other.invalid"\n')

        # Use the same test binary as a child to verify the Windows PID and working directory.
        wine = Path(self.env.get("RSC_WINE", Path.home() / "Library/Application Support/com.franke.Whisky/Libraries/Wine/bin/wine64"))
        bottle = self.env["RSC_TEST_BOTTLE"]
        env = dict(self.env, WINEPREFIX=bottle, WINEDEBUG="-all", WINEMSYNC="1",
                   RSC_RUNTIME_HOME="Z:" + str(profile).replace("/", "\\"))
        env.pop("RSC_MAC_SESSION", None)
        with self.log.open("wb") as output:
            def run_host():
                return subprocess.run([wine, host.name], cwd=profile, env=env, stdout=output,
                                      stderr=subprocess.STDOUT, timeout=90).returncode

            self.assertEqual(run_host(), 7)
            self.assertFalse((profile / "child.pid").exists())
            settings.write_text('SET realmList "127.0.0.1"\n')
            self.assertEqual(run_host(), 0, self.log.read_bytes()[-1000:])

        # The Mac bridge must use only this test's databases and ephemeral ports.
        self.command()
        self.config.write_text(self.config.read_text().replace("local/sqlite", str(self.data)))
        env = dict(self.env, RSC_WINEPREFIX=bottle, RSC_CLIENT=str(host))
        with self.log.open("wb") as output:
            process = subprocess.Popen([ROOT / "Tools/Mac/run.sh", "--background", "-c", self.config],
                                       env=env, stdout=output, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 100
            while b"RSC.Runtime ready" not in self.log.read_bytes():
                if process.poll() is not None or time.monotonic() > deadline:
                    self.fail(self.log.read_bytes()[-1500:])
                time.sleep(0.2)
            log = self.log.read_bytes()
            self.assertLess(log.index(b"Requested the native macOS runtime"), log.index(b"RSC.Runtime ready"))
            for port in (self.auth, self.world):
                with socket.create_connection(("127.0.0.1", port), timeout=3):
                    pass
        finally:
            (profile / "finish").touch()
            process.wait(timeout=45)
        self.assertEqual(process.returncode, 0, self.log.read_bytes()[-1500:])
        self.assert_stopped()

    def test_create_default_profile(self):
        with closing(sqlite3.connect(self.data / "auth.db")) as db:
            db.execute("PRAGMA foreign_keys = ON")
            db.execute("DELETE FROM account")
            db.execute("DELETE FROM realmlist")
            db.execute("DELETE FROM realmcharacters")
            db.commit()
        path = self.data / "characters.db"
        path.unlink()
        with closing(sqlite3.connect(path)) as db:
            db.executescript(read_schema("characters"))
        with self.running(), closing(sqlite3.connect(self.data / "auth.db")) as db:
            self.assertEqual(db.execute("SELECT username FROM account").fetchall(), [("DEV",)])
            self.assertEqual(db.execute("SELECT name FROM realmlist").fetchall(), [("RSC-SoloCraft",)])

    def test_reconnect_returns_one_realm_and_live_character_count(self):
        # Use a synthetic session on a private copy and deliberately stale legacy counts.
        session = os.urandom(40)
        login = b"SOLOTEST"
        with closing(sqlite3.connect(self.data / "auth.db")) as db:
            db.execute("UPDATE account SET username=?, session_key_auth=?", (login.decode(), session))
            db.execute("UPDATE realmlist SET name='Solo', flag=2")
            db.execute("UPDATE realmcharacters SET numchars=99")
            db.commit()
        self.add_deleted_character()
        with closing(sqlite3.connect(self.data / "characters.db")) as db:
            count = db.execute("SELECT COUNT(*) FROM characters WHERE deleteDate IS NULL").fetchone()[0]

        with self.running(), socket.create_connection(("127.0.0.1", self.auth), timeout=5) as sock, \
                sock.makefile("rb") as stream:
            body = struct.pack("<4sBBBH4s4s4sI4sB", b"WoW", 3, 3, 5, 12340, b"68x", b"niW",
                               b"SUne", 0, socket.inet_aton("127.0.0.1"), len(login)) + login
            sock.sendall(struct.pack("<BBH", 2, 0, len(body)) + body)
            self.assertEqual(stream.read(2), b"\x02\x00")
            challenge = stream.read(32)
            nonce = os.urandom(16)
            proof = hashlib.sha1(login + nonce + challenge[:16] + session).digest()
            version = hashlib.sha1(nonce + bytes(20)).digest()
            sock.sendall(b"\x03" + nonce + proof + version + b"\x00")
            self.assertEqual(stream.read(4), b"\x03\x00\x00\x00")
            sock.sendall(b"\x10" + bytes(4))
            opcode, size = struct.unpack("<BH", stream.read(3))
            self.assertEqual(opcode, 0x10)
            packet = stream.read(size)
            self.assertEqual(struct.unpack_from("<IH", packet), (0, 1))
            self.assertEqual(packet[8] & 2, 0)
            name, address, details = packet[9:].split(b"\0", 2)
            self.assertEqual(name, b"Solo")
            self.assertEqual(address, f"127.0.0.1:{self.world}".encode())
            self.assertEqual(struct.unpack("<fBBBH", details), (0.0, count, 1, 1, 0x10))


if __name__ == "__main__":
    unittest.main()
