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

#pragma once

#include "SQLiteConnection.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

template<class T> class DatabaseWorkerPool;

class TC_DATABASE_API DatabaseLoader
{
public:
    enum class Mode { Run, Check, Migrate };

    template<class T>
    DatabaseLoader& AddDatabase(DatabaseWorkerPool<T>& Pool, std::string const& Name);
    bool Load(Mode Startup);

private:
    std::vector<std::unique_ptr<SQLiteConnection>> _Schemas;
    std::vector<std::function<bool()>> _Open;
    std::vector<std::function<void()>> _Close;
};
