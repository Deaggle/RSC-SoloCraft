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

#include "DatabaseEnvFwd.h"
#include "Field.h"

class TC_DATABASE_API ResultSet
{
public:
    bool Read(sqlite3_stmt* Statement);
    bool NextRow();
    uint64 GetRowCount() const { return _Columns ? _Fields.size() / _Columns : 0; }
    uint32 GetFieldCount() const { return _Columns; }
    Field* Fetch() const { return _Current; }
    Field const& operator[](size_t Index) const;

private:
    std::vector<Field> _Fields;
    uint32 _Columns = 0;
    Field* _Current = nullptr;
};

class TC_DATABASE_API PreparedResultSet final : public ResultSet { };
