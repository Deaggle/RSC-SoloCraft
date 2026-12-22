#include <windows.h>
#include <strsafe.h>
#include <wxl/PluginApi.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

static_assert(sizeof(void*) == 4 && WXL_CLIENT_BUILD == 12340 && WXL_API_VERSION == 1);

namespace
{
constexpr WXL_PluginInfo Info{ sizeof(WXL_PluginInfo), WXL_API_VERSION, "RSCClient", 1, WXL_CLIENT_BUILD };

bool LocalRealm(char const* Path, bool Required)
{
    FILE* File = fopen(Path, "r");
    if (!File)
        return !Required && errno == ENOENT;

    bool Found = false;
    bool Valid = true;
    char Line[1024];
    while (fgets(Line, sizeof(Line), File))
    {
        if (!strchr(Line, '\n') && !feof(File))
        {
            Valid = false;
            break;
        }
        char Command[16], Key[64], Value[256] = {};
        if (sscanf(Line, "%15s %63s %255s", Command, Key, Value) < 2 || _stricmp(Command, "set"))
            continue;

        size_t Length = strlen(Value);
        char* Text = Value;
        if (Length >= 2 && Value[0] == '"' && Value[Length - 1] == '"')
        {
            Value[Length - 1] = '\0';
            ++Text;
        }
        if (!_stricmp(Key, "locale") && _stricmp(Text, "enUS"))
            Valid = false;
        if (!_stricmp(Key, "realmlist"))
        {
            Found = true;
            if (strcmp(Text, "127.0.0.1") && strcmp(Text, "127.0.0.1:3724"))
                Valid = false;
        }
    }
    Valid = Valid && !ferror(File) && (Found || !Required);
    fclose(File);
    return Valid;
}

bool StartRuntime(WXL_Api const& Api)
{
    // Wine and macOS have different PID namespaces. The Mac wrapper owns the native PID.
    wchar_t Path[1024];
    DWORD Size = GetEnvironmentVariableW(L"RSC_MAC_SESSION", Path, ARRAYSIZE(Path));
    if (Size)
    {
        if (Size >= ARRAYSIZE(Path) || FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\start")))
            return false;
        HANDLE Request = CreateFileW(Path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (Request == INVALID_HANDLE_VALUE)
            return false;
        CloseHandle(Request);
        Api.Log(WXL_LOG_INFO, Info.name, "Requested the native macOS runtime");
        return true;
    }

    wchar_t Home[1024];
    Size = GetEnvironmentVariableW(L"RSC_RUNTIME_HOME", Home, ARRAYSIZE(Home));
    if (Size < 3 || Size >= ARRAYSIZE(Home) || Home[1] != L':' || Home[2] != L'\\')
    {
        Api.Log(WXL_LOG_ERROR, Info.name, "Set RSC_RUNTIME_HOME to the absolute local runtime directory");
        return false;
    }

    wchar_t Command[1100];
    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\RSC.Runtime.exe", Home)) ||
        FAILED(StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%ls\" --client-pid %lu", Path, GetCurrentProcessId())))
        return false;

    STARTUPINFOW Startup{};
    Startup.cb = sizeof(Startup);
    PROCESS_INFORMATION Process{};
    if (!CreateProcessW(Path, Command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, Home, &Startup, &Process))
    {
        Api.Log(WXL_LOG_ERROR, Info.name, "Cannot start RSC.Runtime (Windows error %lu)", GetLastError());
        return false;
    }

    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    Api.Log(WXL_LOG_INFO, Info.name, "Started RSC.Runtime (PID %lu)", Process.dwProcessId);
    return true;
}
}

extern "C" const WXL_PluginInfo* __cdecl WXL_Query()
{
    return &Info;
}

extern "C" int __cdecl WXL_Load(WXL_Api const* Api)
{
    if (!Api || Api->structSize < offsetof(WXL_Api, Log) + sizeof(Api->Log) || Api->apiVersion != WXL_API_VERSION || !Api->Log)
        return 0;

    static bool Started = false;
    if (Started)
        return 1;
    if (!LocalRealm("Data/enUS/realmlist.wtf", true) || !LocalRealm("WTF/Config.wtf", false))
    {
        Api->Log(WXL_LOG_ERROR, Info.name, "Expected an enUS client configured for 127.0.0.1:3724");
        return 0;
    }

    Started = StartRuntime(*Api);
    return Started;
}
