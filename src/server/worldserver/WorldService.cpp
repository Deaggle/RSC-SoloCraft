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

#include "Common.h"
#include "BattlegroundMgr.h"
#include "Configuration/Config.h"
#include "DatabaseEnv.h"
#include "DeadlineTimer.h"
#include "GitRevision.h"
#include "InstanceSaveMgr.h"
#include "IoContext.h"
#include "MapManager.h"
#include "Metric.h"
#include "ObjectAccessor.h"
#include "OutdoorPvP/OutdoorPvPMgr.h"
#include "Realm.h"
#include "ScriptLoader.h"
#include "ScriptMgr.h"
#include "ScriptReloadMgr.h"
#include "SharedDefines.h"
#include "World.h"
#include "WorldSocket.h"
#include "WorldSocketMgr.h"
#include "AccountMgr.h"
#include "../runtime/Services.h"
#include <algorithm>

namespace
{
bool PrepareLocalRealm(uint16 Port)
{
    auto Realms = LoginDatabase.Query("SELECT COUNT(*), MIN(id) FROM realmlist");
    auto Accounts = LoginDatabase.Query("SELECT COUNT(*), MIN(id) FROM account");
    // Soft-deleted characters retain their owner in deleteInfos_Account.
    auto Characters = CharacterDatabase.Query("SELECT COUNT(*), MIN(owner), MAX(owner) FROM "
        "(SELECT CASE WHEN deleteDate IS NULL THEN account WHEN account = 0 THEN COALESCE(deleteInfos_Account, 0) "
        "ELSE 0 END AS owner FROM characters)");
    if (!Realms || !Accounts || !Characters)
        return false;

    int RealmId = sConfigMgr->GetIntDefault("RealmID", 1);
    uint32 RealmCount = (*Realms)[0].GetUInt32();
    uint32 AccountCount = (*Accounts)[0].GetUInt32();
    uint64 AccountId = (*Accounts)[1].GetUInt64();
    if (RealmId <= 0 || RealmId > 255 || RealmCount > 1 || (RealmCount && (*Realms)[1].GetInt64() != RealmId)
        || AccountCount > 1 || (AccountCount && (!AccountId || AccountId > UINT32_MAX))
        || ((*Characters)[0].GetUInt32() && (!AccountId || (*Characters)[1].GetUInt64() != AccountId || (*Characters)[2].GetUInt64() != AccountId)))
    {
        TC_LOG_ERROR("server.worldserver", "Ambiguous local realm, account or character ownership. The save was not reassigned.");
        return false;
    }

    if (!RealmCount)
        LoginDatabase.DirectPExecute("INSERT INTO realmlist(id, name, port, timezone) VALUES({}, 'RSC-SoloCraft', {}, 1)", RealmId, Port);

    auto Local = LoginDatabase.PQuery("UPDATE realmlist SET flag = flag | {}, port = {} "
        "WHERE id = {} AND address = '127.0.0.1' AND localAddress = '127.0.0.1' AND gamebuild = 12340 "
        "RETURNING name, gamebuild, flag, allowedSecurityLevel", REALM_FLAG_OFFLINE, Port, RealmId);
    if (!Local)
    {
        TC_LOG_ERROR("server.worldserver", "The realm must use 127.0.0.1 and build 12340");
        return false;
    }

    realm.Id.Realm = RealmId;
    realm.Port = Port;
    realm.Name = (*Local)[0].GetString();
    realm.Build = (*Local)[1].GetUInt32();
    realm.Flags = RealmFlags((*Local)[2].GetUInt8());
    realm.AllowedSecurityLevel = AccountTypes(std::min<uint32>((*Local)[3].GetUInt32(), SEC_ADMINISTRATOR));

    if (!AccountCount && sAccountMgr->CreateAccount("dev", "dev") != AccountOpResult::AOR_OK)
    {
        TC_LOG_ERROR("server.worldserver", "Could not initialize the local account");
        return false;
    }
    return true;
}

void ClearOnlineAccounts();
}

bool RSC::WorldService::Start(Trinity::Asio::IoContext& Context, uint16 Port)
{
    if (!PrepareLocalRealm(Port))
        return false;

    ClearOnlineAccounts();
    WorldDatabase.PExecute("UPDATE version SET core_version = '{}', core_revision = '{}'", GitRevision::GetFullVersion(), GitRevision::GetHash());
    sWorld->LoadDBVersion();
    TC_LOG_INFO("server.worldserver", "Using World DB: {}", sWorld->GetDBVersion());

    sMetric->Initialize(realm.Name, Context, []()
    {
        TC_METRIC_VALUE("online_players", sWorld->GetPlayerCount());
        TC_METRIC_VALUE("db_queue_login", uint64(LoginDatabase.QueueSize()));
        TC_METRIC_VALUE("db_queue_character", uint64(CharacterDatabase.QueueSize()));
        TC_METRIC_VALUE("db_queue_world", uint64(WorldDatabase.QueueSize()));
    });
    sScriptMgr->SetScriptLoader(AddScripts);
    _ScriptsLoaded = true;
    sWorld->SetInitialWorldSettings();
    _MapsLoaded = true;

    int NetworkThreads = sConfigMgr->GetIntDefault("Network.Threads", 1);
    if (NetworkThreads <= 0 || !sWorldSocketMgr.StartWorldNetwork(Context, "127.0.0.1", Port, NetworkThreads))
        return false;

    _Listening = true;
    auto Online = LoginDatabase.PQuery("UPDATE realmlist SET flag = flag & ~{}, population = 0, icon = {}, timezone = {} "
        "WHERE id = {} RETURNING flag", REALM_FLAG_OFFLINE, realm.Type, realm.Timezone, realm.Id.Realm);
    if (!Online)
        return false;
    realm.Flags = RealmFlags((*Online)[0].GetUInt8());
    return true;
}

RSC::WorldService::~WorldService()
{
    if (_Running)
        sScriptMgr->OnShutdown();
    if (_Listening)
    {
        LoginDatabase.DirectPExecute("UPDATE realmlist SET flag = flag | {} WHERE id = {}", REALM_FLAG_OFFLINE, realm.Id.Realm);
        sWorld->KickAll();
        sWorld->UpdateSessions(1);
        sWorldSocketMgr.StopNetwork();
        ClearOnlineAccounts();
    }
    if (_MapsLoaded)
    {
        sBattlegroundMgr->DeleteAllBattlegrounds();
        sInstanceSaveMgr->Unload();
        sOutdoorPvPMgr->Die();
        sMapMgr->UnloadAll();
    }
    if (_ScriptsLoaded)
    {
        sScriptMgr->Unload();
        sScriptReloadMgr->Unload();
        sMetric->Unload();
    }
}

namespace
{
class FreezeDetector
{
public:
    FreezeDetector(Trinity::Asio::IoContext& ioContext, uint32 maxCoreStuckTime)
        : _timer(ioContext), _worldLoopCounter(0), _lastChangeMsTime(getMSTime()), _maxCoreStuckTimeInMs(maxCoreStuckTime) { }

    static void Start(std::shared_ptr<FreezeDetector> const& freezeDetector)
    {
        freezeDetector->_timer.expires_after(5s);
        freezeDetector->_timer.async_wait([freezeDetectorRef = std::weak_ptr(freezeDetector)](boost::system::error_code const& error) mutable
        {
            Handler(std::move(freezeDetectorRef), error);
        });
    }

    static void Handler(std::weak_ptr<FreezeDetector> freezeDetectorRef, boost::system::error_code const& error);

private:
    Trinity::Asio::DeadlineTimer _timer;
    uint32 _worldLoopCounter;
    uint32 _lastChangeMsTime;
    uint32 _maxCoreStuckTimeInMs;
};

void FreezeDetector::Handler(std::weak_ptr<FreezeDetector> freezeDetectorRef, boost::system::error_code const& error)
{
    if (!error)
    {
        if (std::shared_ptr<FreezeDetector> freezeDetector = freezeDetectorRef.lock())
        {
            uint32 curtime = getMSTime();

            uint32 worldLoopCounter = World::m_worldLoopCounter;
            if (freezeDetector->_worldLoopCounter != worldLoopCounter)
            {
                freezeDetector->_lastChangeMsTime = curtime;
                freezeDetector->_worldLoopCounter = worldLoopCounter;
            }
            // possible freeze
            else
            {
                uint32 msTimeDiff = getMSTimeDiff(freezeDetector->_lastChangeMsTime, curtime);
                if (msTimeDiff > freezeDetector->_maxCoreStuckTimeInMs)
                {
                    TC_LOG_ERROR("server.worldserver", "World Thread hangs for {} ms, forcing a crash!", msTimeDiff);
                    ABORT_MSG("World Thread hangs for %u ms, forcing a crash!", msTimeDiff);
                }
            }

            freezeDetector->_timer.expires_after(1s);
            freezeDetector->_timer.async_wait([freezeDetectorRef = std::move(freezeDetectorRef)](boost::system::error_code const& error) mutable
            {
                Handler(std::move(freezeDetectorRef), error);
            });
        }
    }
}

void ClearOnlineAccounts()
{
    LoginDatabase.DirectExecute("UPDATE account SET online = 0 WHERE online <> 0");

    // Reset online status for all characters
    CharacterDatabase.DirectExecute("UPDATE characters SET online = 0 WHERE online <> 0");

    // Battleground instance ids reset at server restart
    CharacterDatabase.DirectExecute("UPDATE character_battleground_data SET instanceId = 0");
}
}

int RSC::WorldService::Run(Trinity::Asio::IoContext& Context, std::atomic_bool const& StopRequested)
{
    sScriptMgr->OnStartup();
    _Running = true;
    std::shared_ptr<FreezeDetector> Detector;
    if (int Timeout = sConfigMgr->GetIntDefault("MaxCoreStuckTime", 60); Timeout > 0)
    {
        Detector = std::make_shared<FreezeDetector>(Context, Timeout * 1000);
        FreezeDetector::Start(Detector);
    }

    uint32 minUpdateDiff = uint32(sConfigMgr->GetIntDefault("MinWorldUpdateTime", 1));
    uint32 realCurrTime = 0;
    uint32 realPrevTime = getMSTime();

    uint32 maxCoreStuckTime = uint32(sConfigMgr->GetIntDefault("MaxCoreStuckTime", 60)) * 1000;
    uint32 halfMaxCoreStuckTime = maxCoreStuckTime / 2;
    if (!halfMaxCoreStuckTime)
        halfMaxCoreStuckTime = std::numeric_limits<uint32>::max();

    LoginDatabase.WarnAboutSyncQueries(true);
    CharacterDatabase.WarnAboutSyncQueries(true);
    WorldDatabase.WarnAboutSyncQueries(true);

    ///- While we have not World::m_stopEvent, update the world
    while (!World::IsStopped() && !StopRequested)
    {
        ++World::m_worldLoopCounter;
        realCurrTime = getMSTime();

        uint32 diff = getMSTimeDiff(realPrevTime, realCurrTime);
        if (diff < minUpdateDiff)
        {
            uint32 sleepTime = minUpdateDiff - diff;
            if (sleepTime >= halfMaxCoreStuckTime)
                TC_LOG_ERROR("server.worldserver", "WorldUpdateLoop() waiting for {} ms with MaxCoreStuckTime set to {} ms", sleepTime, maxCoreStuckTime);
            // sleep until enough time passes that we can update all timers
            std::this_thread::sleep_for(Milliseconds(sleepTime));
            continue;
        }

        sWorld->Update(diff);
        realPrevTime = realCurrTime;
    }

    LoginDatabase.WarnAboutSyncQueries(false);
    CharacterDatabase.WarnAboutSyncQueries(false);
    WorldDatabase.WarnAboutSyncQueries(false);
    if (!World::IsStopped())
        World::StopNow(SHUTDOWN_EXIT_CODE);
    return World::GetExitCode();
}
