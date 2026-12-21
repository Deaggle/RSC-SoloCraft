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

#include "QueryResult.h"
#include "Errors.h"
#include <sqlite3.h>

bool ResultSet::Read(sqlite3_stmt* Statement)
{
    _Columns = sqlite3_column_count(Statement);
    int Status;
    while ((Status = sqlite3_step(Statement)) == SQLITE_ROW)
        for (uint32 Column = 0; Column < _Columns; ++Column)
            _Fields.emplace_back(Statement, Column);

    return Status == SQLITE_DONE;
}

bool ResultSet::NextRow()
{
    if (_Fields.empty())
        return false;
    Field* End = _Fields.data() + _Fields.size();
    if (_Current == End)
        return false;
    _Current = _Current ? _Current + _Columns : _Fields.data();
    return _Current != End;
}

Field const& ResultSet::operator[](size_t Index) const
{
    ASSERT(_Current && Index < _Columns);
    return _Current[Index];
}
