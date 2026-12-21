#!/usr/bin/env python3
"""Import a game database from an isolated, read-only MySQL 8.4 snapshot."""

import argparse
from contextlib import closing
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def read_schema(name):
    return (ROOT / "sql/base" / f"{name}_database.sql").read_text(encoding="utf-8")


def query(mysql, socket, sql):
    command = [mysql, "--no-defaults", "--no-login-paths", "--protocol=SOCKET", f"--socket={socket}",
               "--user=root", "--batch", "--raw", "--quick", "--skip-column-names",
               "--default-character-set=utf8mb4", "--execute", "SET SESSION time_zone = '+00:00'; " + sql]
    with subprocess.Popen(command, stdout=subprocess.PIPE, text=True, encoding="utf-8",
                          env={k: v for k, v in os.environ.items() if k != "MYSQL_PWD"}) as process:
        for line in process.stdout:
            yield line.rstrip("\n").split("\t")
    if process.returncode:
        raise subprocess.CalledProcessError(process.returncode, command)


def decode(value, kind):
    if value == "NULL":
        return None
    data = bytes.fromhex(value)
    if kind == "BLOB":
        return data
    if kind == "INTEGER":
        number = int(data)
        # Keep all 64 bits of packed unsigned GUIDs in SQLite's signed storage.
        return number - (1 << 64) if (1 << 63) <= number < (1 << 64) else number
    if kind == "REAL":
        return float(data)
    return data.decode("utf-8")


def copy_tables(db, read, schema):
    if list(read("SELECT @@global.super_read_only, @@global.skip_networking")) != [["1", "1"]]:
        raise ValueError("Expected an offline MySQL copy with super_read_only and skip_networking")

    source = read("SELECT table_name, column_name FROM information_schema.columns "
                  f"WHERE table_schema='{schema}' AND table_name IN "
                  f"(SELECT table_name FROM information_schema.tables WHERE table_schema='{schema}' "
                  "AND table_type='BASE TABLE') ORDER BY table_name, ordinal_position")
    columns = db.execute("SELECT m.name, c.name, c.type FROM sqlite_schema AS m "
                         "JOIN pragma_table_info(m.name) AS c "
                         "WHERE m.type='table' AND m.name NOT LIKE 'sqlite_%' ORDER BY m.name, c.cid").fetchall()
    if list(source) != [[table, name] for table, name, _ in columns]:
        raise ValueError("Source schema differs from the expected SQLite v1 columns")

    total = 0
    tables = sorted({row[0] for row in columns})
    for table in tables:
        fields = [(name, kind) for t, name, kind in columns if t == table]
        # Hex encoding distinguishes binary data, control characters, empty strings and SQL NULL.
        projection = ", ".join(
            "HEX(CAST(CAST(winner AS UNSIGNED) AS BINARY))" if (table, name) == ("pvpstats_players", "winner")
            else f"HEX(CAST(`{name}` AS BINARY))" for name, _ in fields)
        placeholders = ", ".join("?" for _ in fields)
        insert = f'INSERT INTO "{table}" VALUES ({placeholders}) RETURNING *'
        for row in read(f"SELECT {projection} FROM {schema}.`{table}`"):
            values = tuple(decode(value, kind) for value, (_, kind) in zip(row, fields, strict=True))
            if db.execute(insert, values).fetchone() != values:
                raise ValueError(f"Data mismatch in {table}")
            total += 1

    # Preserve the next generated ID even after the highest row was deleted.
    sequences = read("SELECT table_name, auto_increment FROM information_schema.tables "
                     f"WHERE table_schema='{schema}' AND auto_increment IS NOT NULL")
    for name, next_id in sequences:
        if name not in ("autobroadcast", "gm_subsurvey"):
            db.execute("DELETE FROM sqlite_sequence WHERE name=?", (name,))
            db.execute("INSERT INTO sqlite_sequence(name, seq) VALUES (?, ?)", (name, int(next_id) - 1))
    return len(tables), total


def migrate(destination, read, schema="auth"):
    if schema not in ("auth", "characters", "world"):
        raise ValueError("Invalid database name")
    if destination.exists():
        raise FileExistsError(f"Refusing to overwrite {destination}")
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        path = Path(temp) / f"{schema}.db"
        with closing(sqlite3.connect(path)) as db:
            path.chmod(0o600)
            db.execute("PRAGMA foreign_keys = ON")
            db.executescript("BEGIN;\n" + read_schema(schema))
            db.execute("PRAGMA defer_foreign_keys = ON")
            counts = copy_tables(db, read, schema)
            if db.execute("PRAGMA foreign_key_check").fetchone():
                raise ValueError("Invalid foreign key in snapshot")
            db.commit()
        with closing(sqlite3.connect(path.absolute().as_uri() + "?mode=ro", uri=True)) as db:
            if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
                raise ValueError("SQLite integrity check failed")
        # A same-volume hard link publishes a complete file and never overwrites an existing one.
        os.link(path, destination)
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mysql", default="mysql")
    parser.add_argument("--socket", type=Path, required=True)
    parser.add_argument("--database", choices=("auth", "characters", "world"), default="auth")
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        tables, rows = migrate(args.destination.absolute(), lambda sql: query(args.mysql, args.socket, sql), args.database)
    except (OSError, sqlite3.Error, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Import failed: {error}\n")
    print(f"Verified {rows} rows across {tables} tables in {args.destination}")


if __name__ == "__main__":
    main()
