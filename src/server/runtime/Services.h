#pragma once

#include "Define.h"
#include <atomic>

namespace Trinity::Asio { class IoContext; }

#ifdef RSC_AUTH_EXPORTS
#  define RSC_AUTH_API TC_API_EXPORT
#else
#  define RSC_AUTH_API TC_API_IMPORT
#endif
#ifdef RSC_WORLD_EXPORTS
#  define RSC_WORLD_API TC_API_EXPORT
#else
#  define RSC_WORLD_API TC_API_IMPORT
#endif

namespace RSC
{
class RSC_AUTH_API AuthService
{
public:
    AuthService() = default;
    AuthService(AuthService const&) = delete;
    AuthService& operator=(AuthService const&) = delete;
    ~AuthService();
    bool Start(Trinity::Asio::IoContext& Context, uint16 Port);

private:
    bool _RealmsLoaded = false;
    bool _Listening = false;
};

class RSC_WORLD_API WorldService
{
public:
    WorldService() = default;
    WorldService(WorldService const&) = delete;
    WorldService& operator=(WorldService const&) = delete;
    ~WorldService();
    bool Start(Trinity::Asio::IoContext& Context, uint16 Port);
    int Run(Trinity::Asio::IoContext& Context, std::atomic_bool const& StopRequested);

private:
    bool _ScriptsLoaded = false;
    bool _MapsLoaded = false;
    bool _Listening = false;
    bool _Running = false;
};
}
