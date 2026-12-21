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

#include "Field.h"
#include "Errors.h"
#include "StringConvert.h"
#include <cstring>
#include <sqlite3.h>

Field::Field(sqlite3_stmt* Statement, int Column)
{
    int Type = sqlite3_column_type(Statement, Column);
    if (Type == SQLITE_NULL)
        return;

    // SQLite owns its column buffer only until the next step or reset.
    void const* Data = Type == SQLITE_BLOB ? sqlite3_column_blob(Statement, Column)
                                         : sqlite3_column_text(Statement, Column);
    _Value.emplace(Data ? static_cast<char const*>(Data) : "", sqlite3_column_bytes(Statement, Column));
}

int64 Field::GetInt64() const
{
    return _Value ? Trinity::StringTo<int64>(*_Value).value_or(0) : 0;
}

uint64 Field::GetUInt64() const
{
    if (!_Value)
        return 0;
    if (_Value->starts_with('-'))
        return static_cast<uint64>(GetInt64());
    return Trinity::StringTo<uint64>(*_Value).value_or(0);
}

double Field::GetDouble() const
{
    return _Value ? Trinity::StringTo<double>(*_Value).value_or(0) : 0;
}

std::vector<uint8> Field::GetBinary() const
{
    if (!_Value)
        return {};
    return { _Value->begin(), _Value->end() };
}

void Field::GetBinarySizeChecked(uint8* Buffer, size_t Size) const
{
    ASSERT(_Value && _Value->size() == Size, "Expected %zu-byte binary blob", Size);
    std::memcpy(Buffer, _Value->data(), Size);
}
