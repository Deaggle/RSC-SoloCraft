// Standalone Win32 host for the public extension ABI. No game installation is needed.
#include <windows.h>
#include <wxl/PluginApi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void __cdecl Log(int, char const* Tag, char const* Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    printf("%s: ", Tag);
    vprintf(Format, Args);
    puts("");
    fflush(stdout);
    va_end(Args);
}

int main(int Argc, char** Argv)
{
    // A copy of the test host stands in for the Windows server.
    if (Argc == 3 && !strcmp(Argv[1], "--client-pid"))
    {
        FILE* Output = fopen("child.pid", "wx");
        if (!Output)
            return 2;
        fprintf(Output, "%s", Argv[2]);
        return fclose(Output);
    }

    HMODULE Module = LoadLibraryW(L".\\Extensions\\RSCClient\\RSCClient.dll");
    if (!Module)
    {
        printf("Cannot load test DLL: %lu\n", GetLastError());
        return 3;
    }
    auto Query = reinterpret_cast<WXL_QueryFn>(GetProcAddress(Module, "WXL_Query"));
    auto Load = reinterpret_cast<WXL_LoadFn>(GetProcAddress(Module, "WXL_Load"));
    if (!Query || !Load)
        return 4;
    auto Info = Query();
    if (!Info || Info->structSize != sizeof(*Info) || Info->apiVersion != WXL_API_VERSION ||
        Info->clientBuild != 12340 || strcmp(Info->name, "RSCClient"))
        return 5;

    WXL_Api Api{};
    Api.structSize = sizeof(Api);
    Api.Log = Log;
    if (Load(&Api))
        return 6;
    Api.apiVersion = WXL_API_VERSION;
    if (!Load(&Api) || !Load(&Api))
        return 7;
    printf("RSCClientTest ready %lu\n", GetCurrentProcessId());
    fflush(stdout);
    if (GetEnvironmentVariableW(L"RSC_MAC_SESSION", nullptr, 0))
    {
        for (int Attempt = 0; Attempt < 1200; ++Attempt)
        {
            if (GetFileAttributesW(L"finish") != INVALID_FILE_ATTRIBUTES)
                return 0;
            Sleep(100);
        }
        return 8;
    }

    for (int Attempt = 0; Attempt < 100; ++Attempt)
    {
        FILE* Input = fopen("child.pid", "r");
        if (Input)
        {
            unsigned long Pid = 0;
            int Count = fscanf(Input, "%lu", &Pid);
            fclose(Input);
            if (Count == 1)
                return Pid == GetCurrentProcessId() ? 0 : 9;
        }
        Sleep(100);
    }
    return 10;
}
