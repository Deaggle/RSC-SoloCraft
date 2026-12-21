#include "DatabaseEnv.h"
#include <array>
#include <iostream>
#include <sqlite3.h>

#include "auth_updates.inc"
#include "characters_updates.inc"
#include "world_updates.inc"

namespace
{
// Scripts must not close their transaction or change database settings.
int AuthorizeUpdate(void*, int Action, char const*, char const*, char const*, char const*)
{
    switch (Action)
    {
        case SQLITE_TRANSACTION:
        case SQLITE_SAVEPOINT:
        case SQLITE_ATTACH:
        case SQLITE_DETACH:
        case SQLITE_PRAGMA:
            return SQLITE_DENY;
        default:
            return SQLITE_OK;
    }
}
}

bool SQLiteConnection::PrepareSchema(bool CheckOnly)
{
    if (Open(CheckOnly))
        return false;

    auto Pending = GetUpdates().subspan(_SchemaVersion - 1);
    if (!Pending.empty() && CheckOnly)
    {
        // Validate pending updates against a private copy, even for read-only saves.
        sqlite3* Copy = nullptr;
        int Status = sqlite3_open("", &Copy);
        std::unique_ptr<sqlite3, decltype(&sqlite3_close)> Temporary(Copy, sqlite3_close);
        if (Status == SQLITE_OK)
        {
            sqlite3_backup* Backup = sqlite3_backup_init(Copy, "main", _Handle, "main");
            if (Backup)
            {
                int Step = sqlite3_backup_step(Backup, -1);
                int Finish = sqlite3_backup_finish(Backup);
                Status = Step == SQLITE_DONE ? Finish : Step;
            }
            else
                Status = sqlite3_errcode(Copy);
        }
        if (Status != SQLITE_OK)
        {
            std::cerr << "Cannot copy " << _Path << " for schema check: " << sqlite3_errstr(Status) << '\n';
            return false;
        }
        sqlite3_close(_Handle);
        _Handle = Temporary.release();
        if (!Execute("PRAGMA foreign_keys = ON"))
            return false;
    }

    if (!Pending.empty())
    {
        if (!Execute("BEGIN IMMEDIATE"))
            return false;
        for (auto const& Update : Pending)
        {
            std::cout << (CheckOnly ? "Checking " : "Applying ") << Update.Name << " [" << _Path << "]\n";
            if (sqlite3_set_authorizer(_Handle, AuthorizeUpdate, nullptr) != SQLITE_OK)
                return false;
            bool Success = Execute(Update.Sql);
            sqlite3_set_authorizer(_Handle, nullptr, nullptr);
            if (!Success)
            {
                std::cerr << "SQLite migration failed: " << Update.Name << " [" << _Path << "]: " << sqlite3_errmsg(_Handle) << '\n';
                return false;
            }
        }

        std::unique_ptr<ResultSet> Violations(Query("PRAGMA foreign_key_check"));
        if (!Violations || Violations->NextRow())
        {
            std::cerr << "SQLite foreign key violation in " << _Path << '\n';
            return false;
        }
        if (!Execute(("PRAGMA user_version = " + std::to_string(GetUpdates().size() + 1)).c_str()))
            return false;
    }

    // Validate both worker and synchronous statements before committing any update.
    _ValidateAll = true;
    return PrepareStatements();
}

bool SQLiteConnection::CommitSchema()
{
    return sqlite3_get_autocommit(_Handle) || Execute("COMMIT");
}
