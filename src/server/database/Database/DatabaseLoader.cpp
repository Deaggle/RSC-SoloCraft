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
#include "Log.h"

template<class T>
DatabaseLoader& DatabaseLoader::AddDatabase(DatabaseWorkerPool<T>& Pool, std::string const& Name)
{
    _Open.emplace_back([this, &Pool, Name]
    {
        auto Path = sConfigMgr->GetStringDefault(Name + "DatabaseInfo", "");
        int Readers = sConfigMgr->GetIntDefault(Name + "Database.SynchThreads", 1);
        if (Path.empty() || Readers < 1 || Readers > 32)
        {
            TC_LOG_ERROR(_Logger, "Invalid SQLite configuration for {}.", Name);
            return false;
        }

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

bool DatabaseLoader::Load()
{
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
