#include <Windows.h>

#include <array>
#include <cwchar>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "version.lib")

// Only show message boxes, not an empty console window behind them
#pragma comment(linker, "/SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup")

constexpr DWORD READY_TIMEOUT_MS = 30000;

// For things that aren't errors, like the recorder already running
struct Notice : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// Keep in sync with the versions in Extra Utilities 2, it closes the game on any other version
constexpr std::array<std::pair<int, int>, 6> SUPPORTED_GAME_VERSIONS {{
    { 205, 3 }, { 206, 9 }, { 206, 10 }, { 207, 0 }, { 208, 0 }, { 210, 2 }
}};

void CheckGameVersion(HANDLE process)
{
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &length))
        throw std::runtime_error("Couldn't find the path of battlezone2.exe");
    path.resize(length);

    DWORD size = GetFileVersionInfoSizeW(path.c_str(), nullptr);
    std::vector<BYTE> data(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoSize = 0;
    if (!size || !GetFileVersionInfoW(path.c_str(), 0, size, data.data())
        || !VerQueryValueW(data.data(), L"\\", reinterpret_cast<LPVOID*>(&info), &infoSize))
        throw std::runtime_error("Couldn't read the version of battlezone2.exe");

    const int minor = HIWORD(info->dwFileVersionLS);
    const int patch = LOWORD(info->dwFileVersionLS);
    for (const auto& [supportedMinor, supportedPatch] : SUPPORTED_GAME_VERSIONS)
    {
        if (minor == supportedMinor && patch == supportedPatch)
            return;
    }

    throw std::runtime_error(std::format("Statsgate does not support game version 2.0.{}.{} yet. "
        "The recorder was not started, and your game is not affected.\n\n"
        "Check for a newer version of Statsgate and try again.", minor, patch));
}

std::filesystem::path GetLauncherFolder()
{
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(NULL, path.data(), static_cast<DWORD>(path.size())));
    return std::filesystem::path(path).parent_path();
}

// Waits for the recorder inside the game to report back. It sets one of these events once it has started.
void WaitUntilReady(HANDLE ready, HANDLE disabled, HANDLE recorderThread, HANDLE game)
{
    const HANDLE handles[] = { ready, disabled, recorderThread, game };
    switch (WaitForMultipleObjects(ARRAYSIZE(handles), handles, FALSE, READY_TIMEOUT_MS))
    {
    case WAIT_OBJECT_0:
        return;
    case WAIT_OBJECT_0 + 1:
        throw Notice("Statsgate is loaded, but recording is turned off.\n\n"
            "To turn it on, set enable_recorder to true in statsgate.toml, then restart Battlezone and run this again.");
    case WAIT_OBJECT_0 + 2:
        throw std::runtime_error("The recorder stopped right after it started, so matches won't be recorded.\n\n"
            "Restart Battlezone and try again.");
    case WAIT_OBJECT_0 + 3:
        throw std::runtime_error("Battlezone closed while the recorder was starting.\n\n"
            "If this keeps happening, check crash.txt in the statsgate folder in your Battlezone documents folder.");
    default:
        throw std::runtime_error("The recorder is taking a long time to start. Look for a message from Extra Utilities 2 or statsgate "
            "behind the game.\n\nYou can type stats.client.recording in the console during a match to see if it is recording.");
    }
}

// Use --quiet to only show a message when something is wrong
int wmain(int argc, wchar_t** argv)
{
    const bool quiet = argc > 1 && std::wcscmp(argv[1], L"--quiet") == 0;
    try
    {
        const std::wstring dll = (GetLauncherFolder() / L"statsgate.dll").wstring();
        if (!std::filesystem::exists(dll))
            throw std::runtime_error("statsgate.dll is missing. It has to be in the same folder as this launcher.\n\n"
                "Extract the whole zip file first. If you already did, your antivirus may have removed it.");

        HMODULE k32 = GetModuleHandleA("kernel32.dll");
        if (!k32)
            throw std::runtime_error("Couldn't find kernel32.dll");

        auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(k32, "LoadLibraryW"));
        if (!loadLibrary)
            throw std::runtime_error("Couldn't resolve LoadLibraryW");

        DWORD processID = 0;
        HWND hWnd = FindWindowW(L"BZCC Main Window", NULL);
        if (!hWnd)
            throw std::runtime_error("Battlezone isn't open.\n\nOpen Battlezone first, wait for the main menu, then run this again.");

        // The recorder holds this for as long as it is loaded
        if (HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, L"statsgate-client-mutex"))
        {
            CloseHandle(running);
            throw Notice("Statsgate is already running.\n\nThere is nothing else to do, your matches are being recorded.");
        }

        GetWindowThreadProcessId(hWnd, &processID);
        if (!processID)
            throw std::runtime_error("Couldn't find BZCC process id");

        HANDLE targetHandle = OpenProcess(PROCESS_ALL_ACCESS, FALSE, processID);
        if (!targetHandle)
            throw std::runtime_error("Couldn't connect to Battlezone.\n\n"
                "If Battlezone runs as administrator, run this launcher as administrator too.");

        CheckGameVersion(targetHandle);

        const size_t dllBytes = (dll.size() + 1) * sizeof(wchar_t); // include null terminator
        void* remoteBuffer = VirtualAllocEx(targetHandle, nullptr, dllBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!remoteBuffer)
            throw std::runtime_error("VirtualAllocEx failed");

        if (!WriteProcessMemory(targetHandle, remoteBuffer, dll.c_str(), dllBytes, nullptr))
            throw std::runtime_error("WriteProcessMemory failed");

        HANDLE injectionHandle = CreateRemoteThread(targetHandle, nullptr, 0, loadLibrary, remoteBuffer, 0, nullptr);
        if (!injectionHandle)
            throw std::runtime_error("Failed to spawn LoadLibrary thread");

        // The thread returns what LoadLibrary returned, which fits because the game is a 32-bit program too.
        // Looking it up in a list of the game's modules fails when the game loads another dll at the same time.
        DWORD remoteModule = 0;
        WaitForSingleObject(injectionHandle, INFINITE);
        GetExitCodeThread(injectionHandle, &remoteModule);
        CloseHandle(injectionHandle);
        if (!remoteModule)
            throw std::runtime_error("Battlezone couldn't load statsgate.dll.\n\n"
                "Download Statsgate again, and check that your antivirus isn't blocking it.");

        HMODULE localModule = LoadLibraryExW(dll.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
        if (!localModule)
            throw std::runtime_error("LoadLibraryExW(DONT_RESOLVE_DLL_REFERENCES) failed");

        FARPROC localRun = GetProcAddress(localModule, "_run_freestanding@4"); // stdcall functions are decorated even with extern "C"
        if (!localRun)
        {
            FreeLibrary(localModule);
            throw std::runtime_error("Export run_freestanding not found");
        }

        const uintptr_t rva = reinterpret_cast<uintptr_t>(localRun) - reinterpret_cast<uintptr_t>(localModule);
        FreeLibrary(localModule);

        auto remoteRun = reinterpret_cast<LPTHREAD_START_ROUTINE>(remoteModule + rva);

        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, L"statsgate-ready");
        HANDLE disabled = CreateEventW(nullptr, TRUE, FALSE, L"statsgate-disabled");
        if (!ready || !disabled)
            throw std::runtime_error("CreateEvent failed");

        HANDLE runHandle = CreateRemoteThread(targetHandle, nullptr, 0, remoteRun, reinterpret_cast<void*>(remoteModule), 0, nullptr);
        if (!runHandle)
            throw std::runtime_error("Failed to spawn run_freestanding thread");

        VirtualFreeEx(targetHandle, remoteBuffer, 0, MEM_RELEASE);

        WaitUntilReady(ready, disabled, runHandle, targetHandle);
        CloseHandle(ready);
        CloseHandle(disabled);
        CloseHandle(runHandle);
        CloseHandle(targetHandle);

        if (!quiet)
            MessageBoxA(NULL, "The recorder is ready.\n\nEvery match you play is recorded until you close Battlezone. "
                "You can close this message.", "statsgate", MB_ICONINFORMATION);
    }
    catch (const Notice& e)
    {
        MessageBoxA(NULL, e.what(), "statsgate", MB_ICONINFORMATION);
    }
    catch (const std::exception& e)
    {
        MessageBoxA(NULL, e.what(), "statsgate", MB_ICONERROR);
        return 1;
    }

    return 0;
}
