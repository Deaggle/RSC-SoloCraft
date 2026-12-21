"""Regression tests for the offline SQLite importer."""

from contextlib import closing
from pathlib import Path
import sqlite3
import tempfile
import unittest

from import_sqlite import migrate, read_schema


class ImportAuthTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.destination = Path(folder.name) / "référence locale.db"
        self.make_source("auth")
        self.source.execute("INSERT INTO account(id,username,salt,verifier,email) VALUES(7,'DEV',?,?,?)",
                            (bytes(range(32)), bytes(32), "é\t\nNULL"))

    def make_source(self, schema):
        self.schema = schema
        self.source = sqlite3.connect(":memory:")
        self.addCleanup(self.source.close)
        self.source.executescript(read_schema(schema))
        self.columns = self.source.execute(
            "SELECT m.name, c.name FROM sqlite_schema m JOIN pragma_table_info(m.name) c "
            "WHERE m.type='table' AND m.name <> 'sqlite_sequence' ORDER BY m.name, c.cid"
        ).fetchall()

    def read(self, sql):
        if "super_read_only" in sql:
            return [["1", "1"]]
        if "information_schema.columns" in sql:
            return [list(row) for row in self.columns]
        if "auto_increment" in sql:
            if self.schema == "characters":
                return [["gm_subsurvey", "12"]]
            return [["account", "25"], ["autobroadcast", "10"]]
        table = sql.split(f"FROM {self.schema}.")[1]
        rows = self.source.execute(f"SELECT * FROM {table}")
        return [[self.encode(value) for value in row] for row in rows]

    @staticmethod
    def encode(value):
        if value is None:
            return "NULL"
        if isinstance(value, bytes):
            return value.hex()
        return str(value).encode().hex()

    def test_round_trip(self):
        self.assertEqual(migrate(self.destination, self.read), (21, 1))
        with closing(sqlite3.connect(self.destination)) as db:
            row = db.execute("SELECT id, salt, verifier, email, last_login, reg_mail "
                             "FROM account WHERE username='dev'").fetchone()
            self.assertEqual(row, (7, bytes(range(32)), bytes(32), "é\t\nNULL", None, ""))
            self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (1,))
            with self.assertRaises(sqlite3.IntegrityError):
                db.execute("INSERT INTO account(username,salt,verifier) VALUES('dev',zeroblob(32),zeroblob(32))")
            result = db.execute("INSERT INTO account(username,salt,verifier) VALUES('other',zeroblob(32),zeroblob(32))")
            self.assertEqual(result.lastrowid, 25)

    def test_broadcasts_keep_global_and_local_rows_with_same_id(self):
        rows = [(-1, 9, 0, "Bienvenue"), (1, 9, 1, "Été")]
        self.source.executemany("INSERT INTO autobroadcast VALUES (?,?,?,?)", rows)
        migrate(self.destination, self.read)
        with closing(sqlite3.connect(self.destination)) as db:
            self.assertEqual(db.execute("SELECT * FROM autobroadcast ORDER BY realmid").fetchall(), rows)
            self.assertIsNone(db.execute("SELECT 1 FROM sqlite_sequence WHERE name='autobroadcast'").fetchone())

    def test_survey_questions_keep_composite_keys(self):
        self.make_source("characters")
        rows = [(11, 1, 2, "Un"), (11, 2, 1, "Deux")]
        self.source.executemany("INSERT INTO gm_subsurvey VALUES (?,?,?,?)", rows)
        migrate(self.destination, self.read, self.schema)
        with closing(sqlite3.connect(self.destination)) as db:
            self.assertEqual(db.execute("SELECT * FROM gm_subsurvey ORDER BY questionId").fetchall(), rows)
            self.assertIsNone(db.execute("SELECT 1 FROM sqlite_sequence WHERE name='gm_subsurvey'").fetchone())

    def test_existing_destination_is_untouched(self):
        self.destination.write_bytes(b"existing save")
        with self.assertRaises(FileExistsError):
            migrate(self.destination, self.read)
        self.assertEqual(self.destination.read_bytes(), b"existing save")

    def test_reject_live_server(self):
        with self.assertRaises(ValueError):
            migrate(self.destination, lambda sql: [["0", "1"]])
        self.assertFalse(self.destination.exists())

    def test_reject_schema_drift(self):
        self.columns.pop()
        with self.assertRaises(ValueError):
            migrate(self.destination, self.read)
        self.assertFalse(self.destination.exists())

    def test_reject_incomplete_import(self):
        self.source.execute("INSERT INTO rbac_linked_permissions VALUES(1,2)")
        with self.assertRaisesRegex(ValueError, "foreign key"):
            migrate(self.destination, self.read)
        self.assertEqual(list(self.destination.parent.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
