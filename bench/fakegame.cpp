// TEST BENCH ONLY. Pretends to be battlezone2.exe, so the real launcher and recorder can run without the game.
#include "ScriptUtils.h" // a copy with dllimport replaced by dllexport
#include <Windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

struct Bench { MisnExport* misn; MisnExport2* misn2; void (*handler)(unsigned long); void* build_callback; int minor, patch; };
extern "C" __declspec(dllexport) Bench bench{};

struct Obj { int team; const char* cls; const char* odf; float x; };
static std::vector<Obj> objs;
static long turn = 0;
static bool throw_next = false;
static const char* player1 = "J\xF6rg [VSR]"; // not valid UTF-8

static const Obj* get(Handle h) { return h > 0 && h <= (int)objs.size() ? &objs[h - 1] : nullptr; }

bool DLLAPI GetAllGameObjectHandles(size_t& n, Handle* p)
{
    if (throw_next) { n = ~size_t(0) / 2; return true; }
    if (p) for (size_t i = 0; i < n && i < objs.size(); i++) p[i] = (int)i + 1;
    n = objs.size();
    return true;
}
unsigned long DLLAPI CalcCRC(ConstName n) { unsigned long h = 5381; while (*n) h = h * 33 + (unsigned char)*n++; return h; }
long DLLAPI GetCurAmmo(Handle h) { return 500 + h; }
long DLLAPI GetCurHealth(Handle h) { return 1000 + h + turn % 10; }
int DLLAPI GetCurWorld(void) { return 0; }
long DLLAPI GetLockstepTurn(void) { return turn; }
const char* DLLAPI GetMissionFilename(void) { return "benchmap.bzn"; }
int DLLAPI GetODFFloat(const char* f, const char*, const char* n, float* v, float) { if (strcmp(n, "scrapDelay") || !strstr(f, "upg")) return 0; if (v) *v = 0.5f; return 1; }
int DLLAPI GetODFString(const char*, const char*, const char*, size_t, char*, const char*) { return 0; }
bool DLLAPI OpenODF(const char*) { return true; }
bool DLLAPI CloseODF(const char*) { return true; }
bool DLLAPI GetObjInfo(Handle h, ObjectInfoType t, char b[64]) { b[0] = 0; auto* o = get(h); if (!o) return false; strcpy_s(b, 64, t == Get_ODF ? o->odf : o->cls); return true; }
Handle DLLAPI GetPlayerHandle(void) { return 1; }
Handle DLLAPI GetPlayerHandle(int t) { return t == 1 ? 1 : t == 6 ? 2 : 0; }
const char* DLLAPI GetPlayerName(Handle h) { return h == 1 ? player1 : h == 2 ? "Nomad" : ""; }
void DLLAPI GetPosition(Handle h, Vector& p) { auto* o = get(h); p = Vector(o ? o->x + turn % 100 : 0, 1, 2); }
void DLLAPI GetPosition(Handle h, Matrix& m) { Vector p; GetPosition(h, p); m = Matrix(Vector(1, 0, 0), Vector(0, 1, 0), Vector(0, 0, 1), p); }
char DLLAPI GetRaceOfTeam(int t) { return t == 1 ? 'i' : 'f'; }
TeamNum DLLAPI GetTeamNum(Handle h) { auto* o = get(h); return o ? o->team : 0; }
float DLLAPI GetTerrainMaxX(void) { return 1000; } float DLLAPI GetTerrainMaxY(void) { return 50; } float DLLAPI GetTerrainMaxZ(void) { return 1000; }
float DLLAPI GetTerrainMinX(void) { return 0; } float DLLAPI GetTerrainMinY(void) { return 0; } float DLLAPI GetTerrainMinZ(void) { return 0; }
Handle DLLAPI GetUserTarget(int t) { return t == 1 && turn % 2 ? 2 : 0; }
Vector DLLAPI GetVelocity(Handle) { return Vector(3, 0, 4); }
void DLLAPI IFace_CreateString(ConstName, ConstName) {}
bool DLLAPI IsAround(Handle h) { return get(h) != nullptr; }
bool DLLAPI IsPlayer(Handle h) { return h == 1 || h == 2; }
int DLLAPI SecondsToTurns(float s) { return (int)(s * 20); }
void DLLAPI PrintConsoleMessage(const char* m) { printf("[console] %s\n", m); }
void DLLAPI WantBotKillMessages(void) {}
bool DLLAPI GetOutputPath(size_t& n, wchar_t* p)
{
    wchar_t path[1024]{};
    GetEnvironmentVariableW(L"BENCH_DOCS", path, 1024);
    if (p) wcscpy_s(p, n, path);
    n = wcslen(path) + 1;
    return true;
}

static int updates = 0, kills = 0, postruns = 0, adds = 0, queues = 0;
static MisnImport import_;
static MisnExport misn;
static MisnExport2 misn2;
static ScrapValue DLLAPI get_scrap(TeamNum t) { return (turn / 20 * (t == 1 ? 7 : 3)) % 90; }
static ScrapValue DLLAPI get_max_scrap(TeamNum) { return 90; }
static void DLLAPI my_update() { updates++; }
static void DLLAPI my_add(Handle) { adds++; }
static void DLLAPI my_postrun() { postruns++; }
static EjectKillRetCodes DLLAPI my_killed(Handle, Handle) { kills++; return DoEjectPilot; }
static PreBuildReturnCodes DLLAPI my_queue(const int, ProducerType, Handle, int, const char*, Handle) { queues++; return PREBUILD_ALLOW; }

static void pump(DWORD ms)
{
    const ULONGLONG end = GetTickCount64() + ms;
    do {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (ms) Sleep(1);
    } while (GetTickCount64() < end);
}

static void start_mission()
{
    objs = { {1,"CLASS_TANK","ivtank.odf",10}, {6,"CLASS_TANK","fvtank.odf",500}, {1,"CLASS_EXTRACTOR","ibscav.odf",20}, {1,"CLASS_EXTRACTOR","ibscup_upg.odf",30},
             {6,"CLASS_EXTRACTOR","fbscav.odf",400}, {0,"CLASS_POWERUP","",50}, {6,"CLASS_RECYCLER","fbrecy.odf",450}, {3,"CLASS_TANK","ivscout.odf",60},
             {2,"CLASS_EXTRACTOR","ibscav.odf",21}, {7,"CLASS_TANK","fvsent.odf",61}, {1,"CLASS_FACTORY","ibfact.odf",62} };
    turn = 0;
    memset(&misn, 0, sizeof misn);
    memset(&import_, 0, sizeof import_);
    import_.GetScrap = get_scrap; import_.GetMaxScrap = get_max_scrap;
    misn.misnImport = &import_; misn.Update = my_update; misn.AddObject = my_add; misn.PostRun = my_postrun; misn.ObjectKilled = my_killed;
    misn2 = MisnExport2();
    misn2.m_pPreBuildQueueCallback = my_queue;
    if (bench.minor < 210) memset(&misn2.m_pPreBuildQueueCallback, 0xCC, 12); // memory after the older, shorter struct
    bench.misn2 = &misn2; bench.misn = &misn;
}

using BuildCb = void(*)(int, int, Handle, int, int, const char*, Handle);

static void build(int step, ProducerType p, int exu_producer, const char* game_odf, const char* exu_odf, Handle made)
{
    if (bench.minor < 210)
    {
        if (bench.build_callback) ((BuildCb)bench.build_callback)(0, exu_producer, 7, 6, step == 0 ? 0 : step == 1 ? 1 : 2, exu_odf, made);
        return;
    }
    if (step == 0 && misn2.m_pPreBuildQueueCallback) misn2.m_pPreBuildQueueCallback(0, p, 7, 6, game_odf, 0);
    if (step == 1 && misn2.m_pPostBuildCancelCallback) misn2.m_pPostBuildCancelCallback(0, p, 7, 6, game_odf, 0);
    if (step == 2 && misn2.m_pPostBuildFinishCallback) misn2.m_pPostBuildFinishCallback(0, p, 7, 6, game_odf, made, 0);
}

static void tick()
{
    turn++;
    misn.Update();
    if (turn % 3 == 0 && misn2.m_pPostBulletInitCallback) misn2.m_pPostBulletInitCallback(1, Matrix(), Vector(), 1, 1, "gchain");
    if (turn % 6 == 0 && misn2.m_pPreOrdnanceHitCallback) misn2.m_pPreOrdnanceHitCallback(1, 2, 1, "gchain");
    if (turn % 4 == 0 && misn2.m_pPreDamageCallback)
    {
        DAMAGE d; d.owner = 1; d.source = 1; d.value = (float)(turn % 50);
        d.damageType = turn % 8 ? DAMAGE_TYPE_ORDNANCE : DAMAGE_TYPE_COLLISION;
        misn2.m_pPreDamageCallback(0, 2, turn % 12 ? "gchain" : nullptr, d);
        misn2.m_pPreDamageCallback(1, 2, "gchain", d);
    }
    if (turn % 50 == 0) misn.ObjectKilled(6, 0);      // a pickup, recorded as a blank kill before
    if (turn % 100 == 0) misn.ObjectKilled(10, 1);    // a real kill
    if (turn % 90 == 0 && misn2.m_pPostPickupPowerupCallback) misn2.m_pPostPickupPowerupCallback(0, 1, 6);
    if (turn % 400 == 0 && misn2.m_pPreSnipeCallback) misn2.m_pPreSnipeCallback(0, 2, 8, 6, "gsnipe");
    if (turn == 120) { objs.push_back({ 6,"CLASS_EXTRACTOR","fbscup_upg.odf",410 }); misn.AddObject((int)objs.size()); }
    if (bench.minor >= 207 && turn > 200 && turn < 230 && misn2.m_pPreMagnetPushCallback) { Vector v(1, 0, 0); misn2.m_pPreMagnetPushCallback(0, 8, 2, 1, 1, "gsonic", v); }
    if (turn % 200 == 10) build(0, PRODUCER_FACTORY, 0, "fvtank:1", "fvtank.odf", 0);
    if (turn % 200 == 60) build(2, PRODUCER_FACTORY, 0, "fvtank:1", "fvtank.odf", 2);
    if (turn % 400 == 30) build(0, PRODUCER_CONSTRUCTIONRIG, 1, "fbkiln_vsr", "fbkiln_vsr.odf", 0);
    if (turn % 400 == 90) build(1, PRODUCER_CONSTRUCTIONRIG, 1, "fbkiln_vsr", "fbkiln_vsr.odf", 0);
}

static void noise(int kind)
{
    // The game has many threads that allocate, load files and print
    std::vector<void*> blocks(64);
    for (unsigned i = 0;; i++)
    {
        auto& b = blocks[i % 64];
        free(b);
        b = malloc(64 + (i * 37) % 5000);
        if (kind == 1 && i % 5000 == 0) FreeLibrary(LoadLibraryW(L"cabinet.dll"));
        if (kind == 2 && i % 5000 == 0) { wchar_t t[MAX_PATH]; GetTempPathW(MAX_PATH, t); GetFileAttributesW(t); }
        if (i % 20000 == 0) Sleep(1);
    }
}

int wmain(int argc, wchar_t** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    bench.minor = BENCH_MINOR; bench.patch = BENCH_PATCH;
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"BZCC Main Window";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    HWND w = CreateWindowW(wc.lpszClassName, L"Fake Battlezone", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 800, 600, 0, 0, wc.hInstance, 0);
    if (GetEnvironmentVariableW(L"BENCH_NOISE", nullptr, 0)) for (int i = 0; i < 4; i++) std::thread(noise, i).detach();

    for (int a = 1; a < argc; a++)
    {
        std::wstring arg = argv[a], op = arg.substr(0, arg.find(L':'));
        std::wstring rest = arg.find(L':') == std::wstring::npos ? L"" : arg.substr(arg.find(L':') + 1);
        printf("[game] %ls\n", arg.c_str());
        if (op == L"wait") { ULONGLONG end = GetTickCount64() + _wtoi(rest.c_str()) * 1000; while (!bench.handler && GetTickCount64() < end) pump(20); printf("[game] recorder %s\n", bench.handler ? "seen" : "NOT SEEN"); pump(300); }
        else if (op == L"pump") pump(_wtoi(rest.c_str()));
        else if (op == L"mission") // mission[:nohook]
        {
            start_mission();
            ULONGLONG end = GetTickCount64() + 15000;
            while (rest.empty() && misn.Update == my_update && GetTickCount64() < end) pump(5);
            pump(200);
            printf("[game] hooked %d\n", misn.Update != my_update);
        }
        else if (op == L"run") // run:ticks[:ms per tick]
        {
            int n = _wtoi(rest.c_str()); auto c = rest.find(L':'); int ms = c == std::wstring::npos ? 0 : _wtoi(rest.c_str() + c + 1);
            LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f); double worst = 0, total = 0;
            for (int i = 0; i < n; i++)
            {
                QueryPerformanceCounter(&t0); tick(); QueryPerformanceCounter(&t1);
                double d = (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart; total += d; if (d > worst) worst = d;
                if (ms || i % 50 == 0) pump(ms);
            }
            printf("[game] ticks: average %.4f ms, worst %.2f ms\n", total / n, worst);
        }
        else if (op == L"end")
        {
            misn.PostRun();
            if (bench.minor < 210) { unsigned char* c = (unsigned char*)&misn2.m_pPreBuildQueueCallback; bool ok = true; for (int i = 0; i < 12; i++) ok &= c[i] == 0xCC; printf("[game] memory after old struct untouched %d\n", ok); }
            bench.misn = nullptr; bench.misn2 = nullptr; pump(300);
        }
        else if (op == L"restored") printf("[game] callbacks restored %d build callback cleared %d handler cleared %d\n", misn.Update == my_update && misn2.m_pPreDamageCallback == nullptr, bench.build_callback == nullptr, bench.handler == nullptr);
        else if (op == L"cmd") { std::string n(rest.begin(), rest.end()); if (bench.handler) bench.handler(CalcCRC(n.c_str())); else printf("[game] no handler\n"); }
        else if (op == L"throw") { throw_next = true; tick(); }
        else if (op == L"kill") { printf("[game] killed\n"); TerminateProcess(GetCurrentProcess(), 99); }
        else if (op == L"modules") printf("[game] recorder loaded %d\n", GetModuleHandleW(L"statsgate.dll") != nullptr);
    }
    printf("[game] own callbacks: updates %d kills %d postruns %d adds %d queues %d\n", updates, kills, postruns, adds, queues);
    printf("[game] done\n");
    DestroyWindow(w);
    TerminateProcess(GetCurrentProcess(), 0);
}
