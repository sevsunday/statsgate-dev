// TEST BENCH ONLY. Pretends to be ExtraUtilities2.dll.
#define EXU_EXPORTS
#include <ExtraUtils.h>
#include <exu_version.h>

struct Bench { MisnExport* misn; MisnExport2* misn2; void (*handler)(unsigned long); void* build_callback; int minor, patch; };
static Bench& bench() { static auto* b = reinterpret_cast<Bench*>(GetProcAddress(GetModuleHandleW(nullptr), "bench")); return *b; }

MisnImport misnImport;

namespace exu2
{
    int DLLAPI GetGameMinorVersion() { return bench().minor; }
    int DLLAPI GetGamePatchVersion() { return bench().patch; }
    const char* DLLAPI GetDLLVersion() { return BENCH_EXU_VERSION; }
    const MisnExport* const DLLAPI GetMissionExport() { return bench().misn; }
    const MisnExport2* const DLLAPI GetMissionExport2() { return bench().misn2; }
    void DLLAPI SetBuildEventCallback(BuildEventCallback_t c) { bench().build_callback = reinterpret_cast<void*>(c); }
    const char* const DLLAPI GetActiveConfigMod() { return "1325933293.cfg"; }
    uint64_t DLLAPI GetSteam64() { return 76561198000000001ull; }
    uint64_t DLLAPI GetSteam64(int team) { return team == 1 ? 76561198000000001ull : team == 6 ? 76561198000000006ull : 0; }
    void DLLAPI VarSys_CreateCmd(ConstName) {}
    bool DLLAPI IFace_DeleteItem(ConstName) { bench().handler = nullptr; return true; }
    void DLLAPI VarSys_RegisterHandler(ConstName, VarSysHandler h, unsigned long) { bench().handler = h; }
    bool DLLAPI VarSys_SetVarFlag(ConstName, VarFlag, bool) { return true; }
}
