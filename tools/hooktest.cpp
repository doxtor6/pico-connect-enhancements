// Live load test: loads desktop-module.dll as ps_pico_connect_external_sdk.dll
// next to the real SDK (copied as *.codex-base.dll), calls Create, and lets the
// proxy write %LOCALAPPDATA%\PicoHandControl\desktop-status-<pid>.ini.
// Build: g++ -O2 -static -o hooktest.exe hooktest.cpp
// Usage: hooktest.exe <dir containing proxy + codex-base> <real PICO install dir>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
struct Callback { void** vtable; };
static void* noop(void*, ...) { return nullptr; }
int wmain(int argc, wchar_t** argv) {
    if (argc != 3) { std::fprintf(stderr, "usage: hooktest <proxy dir> <pico dir>\n"); return 2; }
    static void* table[64]; for (auto& e : table) e = reinterpret_cast<void*>(&noop);
    static Callback callback{table};
    SetDllDirectoryW(argv[2]);
    std::wstring proxy = std::wstring(argv[1]) + L"\\ps_pico_connect_external_sdk.dll";
    HMODULE dll = LoadLibraryExW(proxy.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) { std::fprintf(stderr, "load failed %lu\n", GetLastError()); return 1; }
    auto address = GetProcAddress(dll, "?Create@PICOConnectExternalInterface@ps_pico_connect@@SA?AV?$shared_ptr@VPICOConnectExternalInterface@ps_pico_connect@@@std@@PEAVPICOConnectExternalCallback@2@@Z");
    if (!address) { std::fprintf(stderr, "no Create export\n"); return 1; }
    using CreateFn = void* (*)(void*, void*);
    CreateFn create; static_assert(sizeof(create) == sizeof(address)); std::memcpy(&create, &address, sizeof(address));
    alignas(16) static unsigned char storage[16]{};
    create(storage, &callback);
    std::printf("%lu\n", GetCurrentProcessId()); std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0); // SDK threads need not shut down cleanly
    return 0;
}
