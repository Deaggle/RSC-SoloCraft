/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "DatabaseLoader.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include <stdexcept>

template<class T>
DatabaseLoader& DatabaseLoader::AddDatabase(DatabaseWorkerPool<T>& Pool, std::string const& Name)
{
    auto Path = sConfigMgr->GetStringDefault(Name + "DatabaseInfo", "");
    int Readers = sConfigMgr->GetIntDefault(Name + "Database.SynchThreads", 1);
    if (Path.empty() || Readers < 1 || Readers > 32)
        throw std::runtime_error("Invalid SQLite configuration for " + Name);

    _Schemas.push_back(std::make_unique<T>(SQLiteConnectionInfo(Path)));
    _Open.emplace_back([this, &Pool, Path, Readers]
    {
        // One FIFO worker serializes asynchronous writes to each SQLite file.
        Pool.SetConnectionInfo(Path, 1, uint8(Readers));
        if (Pool.Open() || !Pool.PrepareStatements())
        {
            Pool.Close();
            return false;
        }
        _Close.emplace_back([&Pool] { Pool.Close(); });
        return true;
    });
    return *this;
}

bool DatabaseLoader::Load(Mode Startup)
{
    // Keep pending transactions open until every schema passes validation.
    // Destroying a connection rolls back any uncommitted changes.
    for (auto& Schema : _Schemas)
        if (!Schema->PrepareSchema(Startup == Mode::Check))
            return false;
    for (auto& Schema : _Schemas)
        if (!Schema->CommitSchema())
            return false;
    _Schemas.clear();

    if (Startup != Mode::Run)
        return true;

    for (auto& Open : _Open)
        if (!Open())
        {
            for (auto Close = _Close.rbegin(); Close != _Close.rend(); ++Close)
                (*Close)();
            return false;
        }
    return true;
}

template TC_DATABASE_API
DatabaseLoader& DatabaseLoader::AddDatabase<LoginDatabaseConnection>(DatabaseWorkerPool<LoginDatabaseConnection>&, std::string const&);
template TC_DATABASE_API
DatabaseLoader& DatabaseLoader::AddDatabase<CharacterDatabaseConnection>(DatabaseWorkerPool<CharacterDatabaseConnection>&, std::string const&);
template TC_DATABASE_API
DatabaseLoader& DatabaseLoader::AddDatabase<WorldDatabaseConnection>(DatabaseWorkerPool<WorldDatabaseConnection>&, std::string const&);
