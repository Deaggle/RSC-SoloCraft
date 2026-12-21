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

#include "../runtime/Services.h"
#include "AuthSocketMgr.h"
#include "ClientBuildInfo.h"
#include "DatabaseEnv.h"
#include "IoContext.h"
#include "Log.h"
#include "RealmList.h"

bool RSC::AuthService::Start(Trinity::Asio::IoContext& Context, uint16 Port)
{
    // The local realm is published once, after its world listener is ready.
    _RealmsLoaded = true;
    sRealmList->Initialize(Context, 0);
    if (sRealmList->GetRealms().size() != 1 || (sRealmList->GetRealms().begin()->second.Flags & REALM_FLAG_OFFLINE)
        || !ClientBuild::GetBuildInfo(12340))
    {
        TC_LOG_ERROR("server.authserver", "Expected one online local realm and client build 12340");
        return false;
    }

    LoginDatabase.Execute(LoginDatabase.GetPreparedStatement(LOGIN_DEL_EXPIRED_IP_BANS));
    LoginDatabase.Execute(LoginDatabase.GetPreparedStatement(LOGIN_UPD_EXPIRED_ACCOUNT_BANS));
    _Listening = sAuthSocketMgr.StartNetwork(Context, "127.0.0.1", Port);
    return _Listening;
}

RSC::AuthService::~AuthService()
{
    if (_Listening)
        sAuthSocketMgr.StopNetwork();
    if (_RealmsLoaded)
        sRealmList->Close();
}
