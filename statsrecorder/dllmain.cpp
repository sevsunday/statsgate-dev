// dllmain.cpp : Defines the entry point for the DLL application.

#include "statsgate.h"

#include <ExtraUtils.h>
#include <google/protobuf/stubs/common.h>
#include <windows.h>

#include <filesystem>

HANDLE singleton_mutex = NULL;  

bool statsgate::check_singleton()
{
	HANDLE m = CreateMutexW(NULL, false, L"statsgate-client-mutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        MessageBoxW(NULL, L"Only one instance of the stat client is allowed", L"statsgate", MB_ICONERROR);
        if (m)
			CloseHandle(m);
        return false;
    }
    singleton_mutex = m;
    return true;
}

// The workshop folder is always on the same drive as the game, which isn't always the drive that Steam is on
static std::filesystem::path find_extra_utilities()
{
    std::wstring game(MAX_PATH * 4, L'\0');
    game.resize(GetModuleFileNameW(NULL, game.data(), static_cast<DWORD>(game.size())));

    // steamapps/common/BZ2R/battlezone2.exe -> steamapps/workshop
    const auto steamapps = std::filesystem::path(game).parent_path().parent_path().parent_path();
    const auto folder = steamapps / "workshop" / "content" / "624970" / "3515140097" / "Bin";

    std::error_code error;
    if (std::filesystem::exists(folder / "ExtraUtilities2.dll", error))
        return folder;

    return exu2::GetWorkshopPath() / "3515140097" / "Bin";
}

BOOL APIENTRY DllMain( HMODULE hModule,
                       DWORD  ul_reason_for_call,
                       [[maybe_unused]] LPVOID lpReserved
                     )
{
    switch (ul_reason_for_call)
    {
    case DLL_PROCESS_ATTACH:
    {
        DisableThreadLibraryCalls(hModule);
		GOOGLE_PROTOBUF_VERIFY_VERSION;
        exu2::ProcessAttach(find_extra_utilities());
        // exu2::ProcessAttach(R"(C:\Users\vtrider\Dev\ExtraUtilities2\Release)");
		break;
    }
    case DLL_PROCESS_DETACH:
        exu2::ProcessDetach();
        if (singleton_mutex)
            CloseHandle(singleton_mutex);
        break;
    }
    return TRUE;
}
