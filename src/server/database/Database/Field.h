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

#include "Define.h"
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3_stmt;

class TC_DATABASE_API Field
{
public:
    Field(sqlite3_stmt* Statement, int Column);
    bool IsNull() const { return !_Value; }
    bool GetBool() const { return GetUInt8() == 1; }
    uint8 GetUInt8() const { return uint8(GetUInt64()); }
    uint16 GetUInt16() const { return uint16(GetUInt64()); }
    uint32 GetUInt32() const { return uint32(GetUInt64()); }
    uint64 GetUInt64() const;
    int8 GetInt8() const { return int8(GetInt64()); }
    int16 GetInt16() const { return int16(GetInt64()); }
    int32 GetInt32() const { return int32(GetInt64()); }
    int64 GetInt64() const;
    float GetFloat() const { return float(GetDouble()); }
    double GetDouble() const;
    char const* GetCString() const { return _Value ? _Value->c_str() : nullptr; }
    std::string GetString() const { return _Value.value_or(""); }
    std::string_view GetStringView() const { return _Value ? std::string_view(*_Value) : std::string_view(); }
    std::vector<uint8> GetBinary() const;
    template<size_t Size> std::array<uint8, Size> GetBinary() const
    {
        std::array<uint8, Size> Buffer;
        GetBinarySizeChecked(Buffer.data(), Size);
        return Buffer;
    }

private:
    void GetBinarySizeChecked(uint8* Buffer, size_t Size) const;
    std::optional<std::string> _Value;
};
