#include "Services.h"
#include "Util.h"
#include "AppenderDB.h"
#include "Common.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DatabaseLoader.h"
#include "GitRevision.h"
#include "IoContext.h"
#include "Locales.h"
#include "Log.h"
#include "OpenSSLCrypto.h"
#include "SecretMgr.h"
#include "SharedDefines.h"
#include <boost/asio/signal_set.hpp>
#include <boost/dll/runtime_symbol_info.hpp>
#include <boost/interprocess/sync/file_lock.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/program_options.hpp>
#include <boost/scope/scope_exit.hpp>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <unistd.h>
#endif

namespace
{
class ClientProcess
{
public:
    explicit ClientProcess(int Pid)
#ifdef _WIN32
        : _Handle(OpenProcess(SYNCHRONIZE, FALSE, Pid))
#else
        : _Pid(Pid)
#endif
    {
        if (!IsRunning())
            throw std::runtime_error("The specified client process is not running");
    }

    ~ClientProcess()
    {
#ifdef _WIN32
        if (_Handle)
            CloseHandle(_Handle);
#endif
    }

    ClientProcess(ClientProcess const&) = delete;
    ClientProcess& operator=(ClientProcess const&) = delete;

    bool IsRunning() const
    {
#ifdef _WIN32
        return _Handle && WaitForSingleObject(_Handle, 0) == WAIT_TIMEOUT;
#else
        return kill(_Pid, 0) == 0 || errno == EPERM;
#endif
    }

private:
#ifdef _WIN32
    HANDLE _Handle;
#else
    pid_t _Pid;
#endif
};

int Run(int Argc, char** Argv)
{
    namespace Options = boost::program_options;
    std::string Config;
    int ClientPid = 0;
    Options::options_description Arguments("RSC.Runtime");
    Arguments.add_options()
        ("help,h", "show usage")
        ("version,v", "show build information")
        ("config,c", Options::value(&Config)->default_value("RSC.Runtime.conf"), "runtime configuration")
        ("check-databases,u", "validate all SQLite databases and exit")
        ("migrate-databases", "apply SQLite updates, validate databases and exit")
        ("client-pid", Options::value(&ClientPid), "stop when this client process exits");

    Options::variables_map Values;
    Options::store(Options::parse_command_line(Argc, Argv, Arguments,
        Options::command_line_style::default_style & ~Options::command_line_style::allow_guessing), Values);
    Options::notify(Values);
    if (Values.count("help"))
    {
        std::cout << Arguments << '\n';
        return 0;
    }
    if (Values.count("version"))
    {
        std::cout << GitRevision::GetFullVersion() << '\n';
        return 0;
    }

    std::optional<ClientProcess> Client;
    if (Values.count("client-pid"))
    {
        if (ClientPid <= 0)
            throw std::runtime_error("Expected a positive client PID");
        Client.emplace(ClientPid);
    }

    if (Values["config"].defaulted() && !std::filesystem::exists(Config))
    {
        auto Distributed = boost::dll::program_location().parent_path() / "RSC.Runtime.conf.dist";
        Config = boost::filesystem::exists(Distributed) ? Distributed.string() : "src/server/runtime/RSC.Runtime.conf.dist";
    }

    std::string Error;
    if (!sConfigMgr->LoadInitial(Config, std::vector<std::string>(Argv, Argv + Argc), Error))
        throw std::runtime_error(Error);
    sConfigMgr->OverrideWithEnvVariablesIfAny();

    bool CheckOnly = Values.count("check-databases") != 0;
    bool MigrateOnly = Values.count("migrate-databases") != 0;
    if (CheckOnly && MigrateOnly)
        throw std::runtime_error("--check-databases and --migrate-databases cannot be combined");
    auto Startup = DatabaseLoader::Mode::Run;
    if (CheckOnly)
        Startup = DatabaseLoader::Mode::Check;
    else if (MigrateOnly)
        Startup = DatabaseLoader::Mode::Migrate;

    int AuthPort = sConfigMgr->GetIntDefault("RealmServerPort", 3724);
    int WorldPort = sConfigMgr->GetIntDefault("WorldServerPort", 8085);
    if (AuthPort <= 0 || WorldPort <= 0 || AuthPort > 65535 || WorldPort > 65535 || AuthPort == WorldPort)
        throw std::runtime_error("Expected two distinct local ports in the range 1-65535");

    std::optional<boost::interprocess::file_lock> Lock;
    if (!CheckOnly)
    {
        // Use a separate lock file so closing a SQLite connection cannot release the lock.
        auto Path = std::filesystem::canonical(sConfigMgr->GetStringDefault("CharacterDatabaseInfo", ""));
        Path += ".runtime.lock";
        if (!std::ofstream(Path, std::ios::app))
            throw std::runtime_error("Cannot create the save lock file");
        Lock.emplace(Path.string().c_str());
        if (!Lock->try_lock())
            throw std::runtime_error("Another RSC.Runtime is already using this save");
    }

    Trinity::Asio::IoContext Context;
    sLog->RegisterAppender<AppenderDB>();
    sLog->Initialize(nullptr);
    OpenSSLCrypto::threadsSetup(boost::dll::program_location().remove_filename());
    boost::scope::scope_exit CleanupCrypto([] { OpenSSLCrypto::threadsCleanup(); });

    DatabaseLoader Loader;
    Loader.AddDatabase(LoginDatabase, "Login")
          .AddDatabase(CharacterDatabase, "Character")
          .AddDatabase(WorldDatabase, "World");
    if (!Loader.Load(Startup))
        return 1;
    if (Startup != DatabaseLoader::Mode::Run)
        return 0;

    boost::scope::scope_exit CloseDatabases([]
    {
        CharacterDatabase.Close();
        WorldDatabase.Close();
        LoginDatabase.Close();
    });

    // Authentication owns the TOTP configuration, now shared by both services.
    Trinity::Impl::CurrentServerProcessHolder::_type = SERVER_PROCESS_AUTHSERVER;
    sSecretMgr->Initialize();

    std::atomic_bool StopRequested = false;
    boost::asio::signal_set Signals(Context, SIGINT, SIGTERM);
#ifdef _WIN32
    Signals.add(SIGBREAK);
#endif
    Signals.async_wait([&](boost::system::error_code const& ErrorCode, int)
    {
        if (!ErrorCode)
            StopRequested = true;
    });

    RSC::WorldService World;
    RSC::AuthService Auth;
    std::jthread Network([&] { Context.run(); });
    // Stop accept callbacks before destroying either service, including partial startup.
    boost::scope::scope_exit StopNetwork([&] { Context.stop(); });
    std::jthread Watcher;
    if (Client)
        Watcher = std::jthread([&](std::stop_token Token)
        {
            while (!Token.stop_requested() && Client->IsRunning())
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            StopRequested = true;
        });

    if (!World.Start(Context, uint16(WorldPort)))
        throw std::runtime_error("World initialization failed");
    if (StopRequested)
        return 0;
    if (!Auth.Start(Context, uint16(AuthPort)))
        throw std::runtime_error("Authentication initialization failed");

    std::cout << "RSC.Runtime ready on 127.0.0.1 (auth " << AuthPort << ", world " << WorldPort << ")" << std::endl;
    return World.Run(Context, StopRequested);
}
}

int main(int Argc, char** Argv)
{
    try
    {
        Trinity::VerifyOsVersion();
        Trinity::Locale::Init();
        return Run(Argc, Argv);
    }
    catch (std::exception const& Error)
    {
        std::cerr << "RSC.Runtime: " << Error.what() << '\n';
        return 1;
    }
}
