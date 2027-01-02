#include "statsgate.h"
#include "crash_log.h"
#include "stat_client.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <thread>

using namespace statsgate;

std::atomic_flag running_freestanding;

extern "C" __declspec(dllexport) DWORD WINAPI run_freestanding(LPVOID hModule)
{
    // FreeLibraryAndExitThread never returns, so this stays active for the whole thread
    crash_log log;

    if (!check_singleton())
    {
		FreeLibraryAndExitThread(static_cast<HMODULE>(hModule), 0);
        std::unreachable();
    }
    
    running_freestanding.test_and_set(std::memory_order::relaxed);

    // This loads Extra Utilities 2 and reads files, so the game has to keep running here. The client
    // suspends the game by itself for the short parts that change game data.
    auto client = std::make_unique<stat_client>(stat_client::type::freestanding, &running_freestanding);

    while (running_freestanding.test(std::memory_order::acquire) == true)
    {
        client->poll_mission_change();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    client.reset();

    FreeLibraryAndExitThread(static_cast<HMODULE>(hModule), 0);

    return 0;
}
