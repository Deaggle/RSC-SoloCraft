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
#include "RealmList.h"
#include "Resolver.h"
#include "ScriptLoader.h"
#include "ScriptMgr.h"
#include "ScriptReloadMgr.h"
#include "SharedDefines.h"
#include "World.h"
#include "WorldSocket.h"
#include "WorldSocketMgr.h"
#include "AccountMgr.h"
#include "../runtime/Services.h"

namespace
{
bool PrepareLocalRealm(uint16 Port)
{
    auto Realms = LoginDatabase.Query("SELECT COUNT(*), MIN(id) FROM realmlist");
    auto Accounts = LoginDatabase.Query("SELECT COUNT(*), MIN(id) FROM account");
    auto Characters = CharacterDatabase.Query("SELECT COUNT(*), MIN(account), MAX(account) FROM characters");
    if (!Realms || !Accounts || !Characters)
        return false;

    int RealmId = sConfigMgr->GetIntDefault("RealmID", 1);
    uint32 RealmCount = (*Realms)[0].GetUInt32();
    uint32 AccountCount = (*Accounts)[0].GetUInt32();
    uint32 AccountId = (*Accounts)[1].GetUInt32();
    if (RealmId <= 0 || RealmCount > 1 || (RealmCount && (*Realms)[1].GetUInt32() != uint32(RealmId))
        || AccountCount > 1 || (AccountCount && !AccountId)
        || ((*Characters)[0].GetUInt32() && (!AccountId || (*Characters)[1].GetUInt32() != AccountId || (*Characters)[2].GetUInt32() != AccountId)))
    {
        TC_LOG_ERROR("server.worldserver", "Ambiguous local realm, account or character ownership. The save was not reassigned.");
        return false;
    }

    auto Links = LoginDatabase.PQuery("SELECT COUNT(*) FROM realmcharacters WHERE realmid <> {} OR acctid <> {}", RealmId, AccountId);
    if (!Links || (*Links)[0].GetUInt32())
    {
        TC_LOG_ERROR("server.worldserver", "Character counts refer to a different account or realm");
        return false;
    }

    if (!RealmCount)
        LoginDatabase.DirectPExecute("INSERT INTO realmlist(id, name, port, timezone) VALUES({}, 'RSC-SoloCraft', {}, 1)", RealmId, Port);

    realm.Id.Realm = RealmId;
    auto Local = LoginDatabase.PQuery("SELECT 1 FROM realmlist WHERE id = {} AND address = '127.0.0.1' "
        "AND localAddress = '127.0.0.1' AND gamebuild = 12340", RealmId);
    if (!Local)
    {
        TC_LOG_ERROR("server.worldserver", "The realm must use 127.0.0.1 and build 12340");
        return false;
    }

    if (!AccountCount)
    {
        if (sAccountMgr->CreateAccount("dev", "dev") != AccountOpResult::AOR_OK || !AccountMgr::GetId("DEV"))
        {
            TC_LOG_ERROR("server.worldserver", "Could not initialize the local account");
            return false;
        }
    }

    LoginDatabase.DirectPExecute("UPDATE realmlist SET flag = flag | {}, port = {} WHERE id = {}", REALM_FLAG_OFFLINE, Port, RealmId);
    return true;
}

void ClearOnlineAccounts();
bool LoadRealmInfo(Trinity::Asio::IoContext& ioContext);
}

bool RSC::WorldService::Start(Trinity::Asio::IoContext& Context, uint16 Port)
{
    if (!PrepareLocalRealm(Port) || !LoadRealmInfo(Context) || realm.Port != Port)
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
    LoginDatabase.DirectPExecute("UPDATE realmlist SET flag = flag & ~{}, population = 0 WHERE id = {}", REALM_FLAG_OFFLINE, realm.Id.Realm);
    realm.PopulationLevel = 0.0f;
    realm.Flags = RealmFlags(realm.Flags & ~uint32(REALM_FLAG_OFFLINE));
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

bool LoadRealmInfo(Trinity::Asio::IoContext& ioContext)
{
    QueryResult result = LoginDatabase.PQuery("SELECT id, name, address, localAddress, localSubnetMask, port, icon, flag, timezone, allowedSecurityLevel, population, gamebuild FROM realmlist WHERE id = {}", realm.Id.Realm);
    if (!result)
        return false;

    Trinity::Asio::Resolver resolver(ioContext);

    Field* fields = result->Fetch();
    realm.Name = fields[1].GetString();
    Optional<boost::asio::ip::tcp::endpoint> externalAddress = resolver.Resolve(boost::asio::ip::tcp::v4(), fields[2].GetString(), "");
    if (!externalAddress)
    {
        TC_LOG_ERROR("server.worldserver", "Could not resolve address {}", fields[2].GetString());
        return false;
    }

    realm.ExternalAddress = std::make_unique<boost::asio::ip::address>(externalAddress->address());

    Optional<boost::asio::ip::tcp::endpoint> localAddress = resolver.Resolve(boost::asio::ip::tcp::v4(), fields[3].GetString(), "");
    if (!localAddress)
    {
        TC_LOG_ERROR("server.worldserver", "Could not resolve address {}", fields[3].GetString());
        return false;
    }

    realm.LocalAddress = std::make_unique<boost::asio::ip::address>(localAddress->address());

    Optional<boost::asio::ip::tcp::endpoint> localSubmask = resolver.Resolve(boost::asio::ip::tcp::v4(), fields[4].GetString(), "");
    if (!localSubmask)
    {
        TC_LOG_ERROR("server.worldserver", "Could not resolve address {}", fields[4].GetString());
        return false;
    }

    realm.LocalSubnetMask = std::make_unique<boost::asio::ip::address>(localSubmask->address());

    realm.Port = fields[5].GetUInt16();
    realm.Type = fields[6].GetUInt8();
    realm.Flags = RealmFlags(fields[7].GetUInt8());
    realm.Timezone = fields[8].GetUInt8();
    realm.AllowedSecurityLevel = AccountTypes(fields[9].GetUInt8());
    realm.PopulationLevel = fields[10].GetFloat();
    realm.Build = fields[11].GetUInt32();
    return true;
}

void ClearOnlineAccounts()
{
    // Reset online status for all accounts with characters on the current realm
    LoginDatabase.DirectPExecute("UPDATE account SET online = 0 WHERE online > 0 AND id IN (SELECT acctid FROM realmcharacters WHERE realmid = {})", realm.Id.Realm);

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
