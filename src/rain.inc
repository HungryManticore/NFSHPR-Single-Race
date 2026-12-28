// v59: rain everywhere (merged from the test plugin NFSHPR_RainEverywhere.asi, claude/rain-visibility.md).
//
// Falling rain is not global in Hot Pursuit Remastered: the world units (SEACREST\TRK_UNIT*_GR.BNDL) place
// AmbFX_Volume_RainDrops_* objects that spawn the rain BearEffect 487437 / 487454, and only 58 of the 216 units have
// one (the southern loop). Elsewhere a rainy event has wet roads but no drops.
//  * While a Single Race event (id 2100000-2299999 or 2400000-2499999, read from the ChallengeViewModel) runs with
//    Weather Rain or Storm + Rain, one instance of the heavy-rain effect 487437 is kept on the gameplay camera,
//    through the game's own ambient-effect pool. Weather Storm = thunder without rain: no instance.
//  * Paused while the game has a rain or snow effect of its own in the pool (vanilla rain areas are not doubled;
//    the snowy mountains keep their snow), and while the camera is under a roof: a worker thread loads the map
//    collision around the camera (as the safe cop respawn) and looks straight up; any surface 0.3-40 m above the
//    camera = covered (tunnels, overpasses, low bridges). Covered at once, open again after 0.3 s.
//  * ini [Conditions] RainEverywhere=1 (default); 0 = only the game's own rain areas. Re-read every second.
//  * Tick: the call to the UI update 0x369160 at 0x2B06C6 (game thread; nothing else of the helper uses it) goes
//    to a stub that runs RainTick() and then jumps to the original (argument registers kept).
//  * Pool: G = [base+0x1288A70], pool = G+0x20: 128 u32 handles (low 12 bits = slot, 0xFFF = free), 128 entries
//    of 0xC0 at pool+0x200: +0x00 transform, +0x40 velocity, +0x50 intensity, +0xA0 resource {record, offset},
//    +0xB0 flags (bit 0 live, bit 1 emitting). Add 0x517F00, Remove 0x517EC0 (thunks), IsValid 0x517E80. Writers
//    set bit 3 of the byte at [G] around changes, as the game does.
//  * Effect record: 0x60-byte resource records, +0x00 u64 id | 1<<56, +0x28 data; found once by a memory search.
//  * Camera: C = [[base+0x129C4E8]+8], cam = [C+0x3308+8*[C+0x3380]], pos = cam+0x40.
//  * If NFSHPR_RainEverywhere.asi is loaded as well, the helper leaves the rain to it.
namespace rain {

// Log lines of this part start with "rain: ".
void Log(const char* fmt, ...) {
    char buf[900];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    ::Log("rain: %s", buf);
}

// ---------------------------------------------------------------- addresses
const uintptr_t kRvaUiUpdateCall = 0x2B06C6, kRvaUiUpdate = 0x369160;

const uintptr_t kRvaAmbFxGlobal = 0x1288A70, kRvaAmbFxAdd = 0x517F00, kRvaAmbFxRemove = 0x517EC0,
                kRvaAmbFxIsValid = 0x517E80;
const uint8_t kAmbFxIsValidBytes[16] = {0x44, 0x8B, 0x02, 0x41, 0x8B, 0xC0, 0x25, 0xFF,
                                        0x0F, 0x00, 0x00, 0x3D, 0xFF, 0x0F, 0x00, 0x00};
const uintptr_t kAmbFxGlobalUseAt = 0x1E3C28;  // mov rbp,[rip+...] -> 0x1288A70
const uint8_t kAmbFxGlobalUse[7] = {0x48, 0x8B, 0x2D, 0x41, 0x4E, 0x0A, 0x01};
const uintptr_t kAmbFxRainCheckAt = 0x51D142;  // cmp eax,7700Dh / je / cmp eax,7701Eh
const uint8_t kAmbFxRainCheck[12] = {0x3D, 0x0D, 0x70, 0x07, 0x00, 0x74, 0x07, 0x3D, 0x1E, 0x70, 0x07, 0x00};
const uintptr_t kAmbFxAddTarget = 0x3152480, kAmbFxRemoveTarget = 0x314FB40;
const uint8_t kAmbFxAddTargetBytes[10] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x7C, 0x24, 0x10};
const uint8_t kAmbFxRemoveTargetBytes[9] = {0x8B, 0x02, 0x31, 0xD2, 0x25, 0xFF, 0x0F, 0x00, 0x00};
const uintptr_t kRvaCameraGlobal = 0x129C4E8, kCameraCodeAt = 0x29C217;
const uint8_t kCameraCode[7] = {0x48, 0x8B, 0x05, 0xCA, 0x02, 0x00, 0x01};
const uintptr_t kCameraCode2At = 0x29C228;
const uint8_t kCameraCode2[15] = {0x48, 0x63, 0x82, 0x80, 0x33, 0x00, 0x00, 0x48, 0x8B, 0x94, 0xC2, 0x08, 0x33, 0x00, 0x00};
const uint32_t kOffCamIndex = 0x3380, kOffCamArray = 0x3308, kOffCamPos = 0x40;

const uintptr_t kRvaGameManager = 0x1279218;
const uint32_t kOffVm = 0x4D938, kOffVmGm = 0x788, kOffVmRes = 0x50, kOffVmResOffset = 0x58;
const uintptr_t kRvaNullChallenge = 0x126DEA0;
const uint32_t kHashChallengeInstance = 0x885312E1;
const uint32_t kOffOnlineState = 0x239C8, kOffInOnlineEvent = 0xF5DA;
const uint32_t kOffPlayer = 0x6C04, kOffComp = 0x1170, kCompSize = 0xB50, kOffInUse = 0x9A1;

const uint32_t kRainEffectId = 487437;  // AmbFX_Volume_RainDrops_Heavy's BearEffect
const uint32_t kOwnRainIds[] = {487437, 487454};
const uint32_t kSnowIds[] = {410169, 410233, 659254};  // AmbFX_Volume_SnowFlakes, AmbFX_Snow_Blowing_M / L

typedef uint32_t* (*Fn_AmbFxAdd)(uintptr_t pool, uint32_t* out, const float* transform, const float* velocity,
                                 const void* resource, const void* actor);
typedef void (*Fn_AmbFxRemove)(uintptr_t pool, const uint32_t* handle);
typedef bool (*Fn_AmbFxIsValid)(uintptr_t pool, const uint32_t* handle);

// ---------------------------------------------------------------- shared state
volatile LONG g_cfgEnabled = 1;  // ini [Conditions] RainEverywhere (worker, re-read every second)
volatile LONG g_active;                            // the tick wants rain now (game thread -> worker)
volatile LONG g_covered;                           // a roof above the camera (worker -> game thread)
volatile float g_roofGap;                          // metres from the camera to the roof (log only)
CRITICAL_SECTION g_camLock;
float g_cam[3];
LONG g_camSeq;

bool g_rainCodeOk, g_rainChecked;
volatile uintptr_t g_rainRes;
volatile LONG g_rainResSearch;  // 1 searching, 2 searched / not found
uint32_t g_rainHandle = 0xFFF;  // game thread only
bool g_rainEmitting;
int g_rainState = -1;
uint32_t g_lastEvent;
DWORD g_tickThread;
ULONGLONG g_ticks, g_tickT0;
bool g_tickRateLogged;

// ---------------------------------------------------------------- checks
bool RainCodeChecks() {
    uint8_t op[5];
    int32_t rel;
    if (!CheckBytes(kRvaAmbFxIsValid, kAmbFxIsValidBytes, 16) || !CheckBytes(kAmbFxGlobalUseAt, kAmbFxGlobalUse, 7) ||
        !CheckBytes(kAmbFxRainCheckAt, kAmbFxRainCheck, 12) || !CheckBytes(kCameraCodeAt, kCameraCode, 7) ||
        !CheckBytes(kCameraCode2At, kCameraCode2, 15))
        return false;
    if (!SafeRead(g_base + kRvaAmbFxAdd, op, 5) || op[0] != 0xE9) return false;
    memcpy(&rel, op + 1, 4);
    if (kRvaAmbFxAdd + 5 + (intptr_t)rel != kAmbFxAddTarget || !CheckBytes(kAmbFxAddTarget, kAmbFxAddTargetBytes, 10))
        return false;
    if (!SafeRead(g_base + kRvaAmbFxRemove, op, 5) || op[0] != 0xE9) return false;
    memcpy(&rel, op + 1, 4);
    return kRvaAmbFxRemove + 5 + (intptr_t)rel == kAmbFxRemoveTarget &&
           CheckBytes(kAmbFxRemoveTarget, kAmbFxRemoveTargetBytes, 9);
}

// ---------------------------------------------------------------- the rain effect's resource record
bool RainResourceOk(uintptr_t rec) {
    uint64_t id = 0;
    uintptr_t data = 0;
    uint8_t head[0x26];
    if (!rec || (rec & 0xF) || !SafeRead(rec, &id, 8) || id != ((1ull << 56) | kRainEffectId)) return false;
    if (!SafeRead(rec + 0x28, &data, 8) || !data || !SafeRead(data, head, sizeof(head))) return false;
    return head[0] == 0x0A && head[1] == 0 && head[2] == 0x44 && head[3] == 0 && memcmp(head + 0x1C, "Transform", 9) == 0;
}

uintptr_t ScanForRainResource() {
    const size_t kChunk = 1 << 20;
    const uint64_t want = (1ull << 56) | kRainEffectId;
    uint8_t* buf = (uint8_t*)VirtualAlloc(nullptr, kChunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uintptr_t found = 0;
    MEMORY_BASIC_INFORMATION mbi;
    for (uintptr_t a = 0x10000; buf && !found && VirtualQuery((void*)a, &mbi, sizeof(mbi)) == sizeof(mbi);
         a = (uintptr_t)mbi.BaseAddress + mbi.RegionSize) {
        if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS | PAGE_NOCACHE | PAGE_WRITECOMBINE)) ||
            mbi.Type == MEM_IMAGE || !(mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)))
            continue;
        uintptr_t base = (uintptr_t)mbi.BaseAddress, end = base + mbi.RegionSize;
        for (uintptr_t c = base; c < end && !found; c += kChunk) {
            size_t len = end - c < kChunk ? end - c : kChunk;
            SIZE_T got = 0;
            if (!ReadProcessMemory(GetCurrentProcess(), (void*)c, buf, len, &got) || got < 16) continue;
            for (size_t i = 0; i + 8 <= got; i += 16)
                if (*(uint64_t*)(buf + i) == want && RainResourceOk(c + i)) { found = c + i; break; }
        }
    }
    if (buf) VirtualFree(buf, 0, MEM_RELEASE);
    return found;
}

DWORD WINAPI RainResourceThread(LPVOID) {
    ULONGLONG t0 = GetTickCount64();
    uintptr_t r = ScanForRainResource();
    g_rainRes = r;
    Log("effect record %u %s (%llu ms)", kRainEffectId, r ? "found" : "not found",
        (unsigned long long)(GetTickCount64() - t0));
    InterlockedExchange(&g_rainResSearch, r ? 0 : 2);
    return 0;
}

void StartRainResourceSearch() {
    if (g_rainRes && RainResourceOk(g_rainRes)) return;
    g_rainRes = 0;
    if (InterlockedCompareExchange(&g_rainResSearch, 1, 0) != 0) return;
    HANDLE t = CreateThread(nullptr, 0, RainResourceThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    else InterlockedExchange(&g_rainResSearch, 0);
}

// ---------------------------------------------------------------- game state
uintptr_t GameManager() {
    uintptr_t gm = 0;
    return SafeRead(g_base + kRvaGameManager, &gm, 8) ? gm : 0;
}

uint32_t CurrentEventId(uintptr_t gm) {
    uintptr_t vm = gm + kOffVm, back = 0, res = 0, nullRes = 0, base = 0;
    uint32_t off = 0, hi[2] = {};
    if (!SafeRead(vm + kOffVmGm, &back, 8) || back != gm) return 0;  // not the view model we know
    if (!SafeRead(vm + kOffVmRes, &res, 8) || !res) return 0;
    if (SafeRead(g_base + kRvaNullChallenge, &nullRes, 8) && res == nullRes) return 0;
    if (!SafeRead(vm + kOffVmResOffset, &off, 4) || !SafeRead(res + 0x28, &base, 8) || !base) return 0;
    if (!SafeRead(base + off + 0x18, hi, 8) || hi[0] != kHashChallengeInstance) return 0;
    return hi[1];
}

bool SingleRaceEvent(uint32_t id) {
    return (id >= 2100000 && id < 2300000) || (id >= 2400000 && id < 2500000);
}

bool InOnlineEvent(uintptr_t gm) {
    uintptr_t online = 0;
    uint8_t flag = 0;
    if (!SafeRead(gm + kOffOnlineState, &online, 8) || !online) return false;
    return SafeRead(online + kOffInOnlineEvent, &flag, 1) && flag;
}

bool PlayerInRace(uintptr_t gm) {
    int idx = -1;
    uint8_t inUse = 0;
    if (!SafeRead(gm + kOffPlayer, &idx, 4) || idx < 0 || idx > 7) return false;
    return SafeRead(gm + kOffComp + (uintptr_t)idx * kCompSize + kOffInUse, &inUse, 1) && inUse;
}

bool CameraPosition(float* pos) {
    uintptr_t q = 0, c = 0, cam = 0;
    int idx = -1;
    if (!SafeRead(g_base + kRvaCameraGlobal, &q, 8) || !q || !SafeRead(q + 8, &c, 8) || !c) return false;
    if (!SafeRead(c + kOffCamIndex, &idx, 4) || idx < 0 || idx > 63) return false;
    if (!SafeRead(c + kOffCamArray + 8 * (uintptr_t)idx, &cam, 8) || !cam || !SafeRead(cam + kOffCamPos, pos, 12))
        return false;
    for (int k = 0; k < 3; ++k)
        if (!(pos[k] > -100000.0f && pos[k] < 100000.0f)) return false;
    return pos[0] != 0.0f || pos[1] != 0.0f || pos[2] != 0.0f;
}

// ---------------------------------------------------------------- the pool
uintptr_t AmbFxPool() {
    uintptr_t g = 0;
    return SafeRead(g_base + kRvaAmbFxGlobal, &g, 8) && g ? g + 0x20 : 0;
}

// 1 = another rain effect is live in the pool, 2 = a snow effect, 0 = neither.
int VanillaWeatherEffect(uintptr_t pool) {
    uint32_t handles[128];
    if (!SafeRead(pool, handles, sizeof(handles))) return 0;
    int found = 0;
    for (int i = 0; i < 128; ++i) {
        uint32_t h = handles[i];
        if ((h & 0xFFF) == 0xFFF || (h & 0xFFF) != (uint32_t)i) continue;
        if ((g_rainHandle & 0xFFF) != 0xFFF && h == g_rainHandle) continue;
        uintptr_t e = pool + 0x200 + (uintptr_t)i * 0xC0, rec = 0;
        uint8_t flags = 0;
        uint32_t id = 0;
        if (!SafeRead(e + 0xB0, &flags, 1) || !(flags & 1) || !SafeRead(e + 0xA0, &rec, 8) || !rec ||
            !SafeRead(rec, &id, 4))
            continue;
        for (uint32_t s : kSnowIds)
            if (id == s) return 2;
        for (uint32_t r : kOwnRainIds)
            if (id == r) found = 1;
    }
    return found;
}

enum { kStopped, kFalling, kPausedVanilla, kPausedSnow, kPausedRoof, kWaitRecord, kAddFailed };
void LogState(int s, const float* p) {
    if (s == g_rainState) return;
    g_rainState = s;
    static const char* const kText[] = {"stopped", "falling around the camera", "paused (the game's own rain is here)",
                                        "paused (snow area)", "paused (under a roof)", "waiting for the effect record",
                                        "could not add the effect"};
    if (p && s == kPausedRoof) Log("%s at (%.0f, %.0f, %.0f), roof %.1f m above the camera", kText[s], p[0], p[1], p[2], g_roofGap);
    else if (p) Log("%s at (%.0f, %.0f, %.0f)", kText[s], p[0], p[1], p[2]);
    else Log("%s", kText[s]);
}

void RainRelease(uintptr_t pool) {
    if ((g_rainHandle & 0xFFF) == 0xFFF) return;
    uintptr_t g = pool - 0x20;
    if (((Fn_AmbFxIsValid)(g_base + kRvaAmbFxIsValid))(pool, &g_rainHandle)) {
        *(volatile uint8_t*)g |= 8;
        ((Fn_AmbFxRemove)(g_base + kRvaAmbFxRemove))(pool, &g_rainHandle);
        *(volatile uint8_t*)g &= (uint8_t)~8;
    }
    g_rainHandle = 0xFFF;
    g_rainEmitting = false;
    LogState(kStopped, nullptr);
}

// Every frame, on the game thread, before the UI update.
void RainTick() {
    uintptr_t pool = AmbFxPool();
    uintptr_t gm = GameManager();
    if (!pool || !gm) return;
    if (!g_tickThread) {
        g_tickThread = GetCurrentThreadId();
        Log("tick running on thread %lu", (unsigned long)g_tickThread);
    }
    if (GetCurrentThreadId() != g_tickThread) return;
    uint32_t ev = CurrentEventId(gm);
    bool sr = SingleRaceEvent(ev);
    int weather = EventWeather();  // the overlay's choice, or what Random rolled (plain ints: read without the lock)
    bool rainy = weather == kRain || weather == kStormRain;
    bool want = g_cfgEnabled && rainy && sr && !InOnlineEvent(gm) && PlayerInRace(gm);
    if (ev != g_lastEvent) {
        g_lastEvent = ev;
        if (sr) Log("Single Race event %u: weather %s, rain everywhere %s", ev, kWeatherLabels[weather],
                    !g_cfgEnabled ? "off in the ini" : rainy ? "on" : "not needed");
    }
    if (want && !g_rainChecked) {
        g_rainChecked = true;
        g_rainCodeOk = RainCodeChecks();
        Log(g_rainCodeOk ? "code checks passed" : "game code differs from the analysed build - not enabled");
    }
    if (!want || !g_rainCodeOk) {
        InterlockedExchange(&g_active, 0);
        if (g_rainCodeOk) RainRelease(pool);
        return;
    }
    ULONGLONG now = GetTickCount64();
    if (!g_tickT0) g_tickT0 = now;
    ++g_ticks;
    if (!g_tickRateLogged && now - g_tickT0 >= 5000) {
        g_tickRateLogged = true;
        Log("%llu updates in %.1f s", (unsigned long long)g_ticks, (now - g_tickT0) / 1000.0);
    }
    float p[3];
    if (!CameraPosition(p)) return;
    EnterCriticalSection(&g_camLock);
    memcpy(g_cam, p, sizeof(p));
    ++g_camSeq;
    LeaveCriticalSection(&g_camLock);
    InterlockedExchange(&g_active, 1);

    uintptr_t res = g_rainRes;
    if (!res || !RainResourceOk(res)) {
        if (g_rainResSearch == 0) StartRainResourceSearch();
        LogState(kWaitRecord, nullptr);
        return;
    }
    int vanilla = VanillaWeatherEffect(pool);
    bool covered = g_covered != 0;
    bool emit = vanilla == 0 && !covered;
    int state = vanilla == 2 ? kPausedSnow : vanilla == 1 ? kPausedVanilla : covered ? kPausedRoof : kFalling;
    uintptr_t g = pool - 0x20;
    Fn_AmbFxIsValid isValid = (Fn_AmbFxIsValid)(g_base + kRvaAmbFxIsValid);
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, p[0], p[1], p[2], 1};
    if ((g_rainHandle & 0xFFF) == 0xFFF || !isValid(pool, &g_rainHandle)) {
        g_rainHandle = 0xFFF;
        if (!emit) {
            LogState(state, p);
            return;
        }
        float vel[4] = {0, 0, 0, 0};
        struct { uintptr_t rec; uint32_t offset, pad; } r = {res, 0, 0};
        uint32_t h = 0xFFF;
        *(volatile uint8_t*)g |= 8;
        ((Fn_AmbFxAdd)(g_base + kRvaAmbFxAdd))(pool, &h, m, vel, &r, nullptr);
        *(volatile uint8_t*)g &= (uint8_t)~8;
        if ((h & 0xFFF) == 0xFFF) {
            LogState(kAddFailed, p);
            return;
        }
        g_rainHandle = h;
        g_rainEmitting = true;
        Log("effect instance added (pool slot %u)", h & 0xFFF);
        LogState(kFalling, p);
        return;
    }
    uint8_t* e = (uint8_t*)(pool + 0x200 + (uintptr_t)(g_rainHandle & 0xFFF) * 0xC0);
    *(volatile uint8_t*)g |= 8;
    memcpy(e, m, sizeof(m));
    memset(e + 0x40, 0, 16);
    *(float*)(e + 0x50) = emit ? 1.0f : 0.0f;  // under a roof: no new drops at once, not only no new emission
    if (emit != g_rainEmitting) {
        if (emit) e[0xB0] |= 2;
        else e[0xB0] &= (uint8_t)~2;
        g_rainEmitting = emit;
    }
    *(volatile uint8_t*)g &= (uint8_t)~8;
    LogState(state, p);
}

// ---------------------------------------------------------------- map collision (as the helper's cops_safe.inc)
struct UnitInfo { wchar_t path[MAX_PATH]; float mn[2], mx[2]; };
UnitInfo* g_units;
int g_unitCount;
bool g_indexTried;
struct CachedUnit { int unit; uint8_t* psl; size_t n; DWORD used; };
const int kCacheMax = 12;
CachedUnit g_cache[kCacheMax];
coll::World g_world;
bool g_worldOk;
int g_worldUnits[64], g_worldUnitCount;

using saferesp::ReadPsl;  // the safe cop respawn's PolygonSoupList reader (cops_safe.inc)

void BuildIndex() {
    if (g_indexTried) return;
    g_indexTried = true;
    DWORD t0 = GetTickCount();
    wchar_t game[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, game, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    if (wchar_t* s = wcsrchr(game, L'\\')) s[1] = 0;
    wchar_t pat[MAX_PATH];
    _snwprintf(pat, MAX_PATH, L"%lsSEACREST\\TRK_UNIT*_GR.BNDL", game);
    pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        Log("tunnel check: no SEACREST\\TRK_UNIT*_GR.BNDL found - rain falls under roofs too");
        return;
    }
    int cap = 0, bad = 0;
    do {
        if (g_unitCount == cap) {
            cap = cap ? cap * 2 : 256;
            UnitInfo* u = (UnitInfo*)realloc(g_units, sizeof(UnitInfo) * cap);
            if (!u) break;
            g_units = u;
        }
        UnitInfo& u = g_units[g_unitCount];
        wchar_t upd[MAX_PATH];
        _snwprintf(upd, MAX_PATH, L"%lsupdate\\SEACREST\\%ls", game, fd.cFileName);
        upd[MAX_PATH - 1] = 0;
        if (GetFileAttributesW(upd) != INVALID_FILE_ATTRIBUTES) wcscpy(u.path, upd);
        else {
            _snwprintf(u.path, MAX_PATH, L"%lsSEACREST\\%ls", game, fd.cFileName);
            u.path[MAX_PATH - 1] = 0;
        }
        uint8_t* hdr = nullptr;
        size_t hn = 0;
        if (!ReadPsl(u.path, true, &hdr, &hn) || hn < 0x20) { ++bad; free(hdr); continue; }
        float mn[4], mx[4];
        memcpy(mn, hdr, 16);
        memcpy(mx, hdr + 0x10, 16);
        free(hdr);
        u.mn[0] = mn[0]; u.mn[1] = mn[2]; u.mx[0] = mx[0]; u.mx[1] = mx[2];
        ++g_unitCount;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    Log("tunnel check: collision index of %d map units (%d unreadable) built in %lu ms", g_unitCount, bad,
        (unsigned long)(GetTickCount() - t0));
}

// Makes g_world hold every unit overlapping the rectangle; false if there is none.
bool WorldFor(float x0, float z0, float x1, float z1) {
    int need[64], nn = 0;
    for (int i = 0; i < g_unitCount && nn < 64; ++i) {
        const UnitInfo& u = g_units[i];
        if (u.mx[0] >= x0 && u.mn[0] <= x1 && u.mx[1] >= z0 && u.mn[1] <= z1) need[nn++] = i;
    }
    if (!nn) return false;
    if (g_worldOk && nn == g_worldUnitCount && !memcmp(need, g_worldUnits, sizeof(int) * nn)) return true;
    DWORD t0 = GetTickCount();
    int loaded = 0;
    g_world.reset();
    g_worldOk = false;
    for (int k = 0; k < nn; ++k) {
        int i = need[k];
        CachedUnit* c = nullptr;
        for (auto& e : g_cache) if (e.psl && e.unit == i) c = &e;
        if (!c) {
            uint8_t* p = nullptr;
            size_t n = 0;
            if (!ReadPsl(g_units[i].path, false, &p, &n)) {
                Log("tunnel check: cannot read %ls", g_units[i].path);
                continue;
            }
            CachedUnit* slot = nullptr;
            for (auto& e : g_cache) if (!e.psl) { slot = &e; break; }
            if (!slot) {
                for (auto& e : g_cache) {
                    bool inUse = false;
                    for (int q = 0; q < nn; ++q) if (need[q] == e.unit) inUse = true;
                    if (!inUse && (!slot || e.used < slot->used)) slot = &e;
                }
                if (!slot) { free(p); continue; }
                free(slot->psl);
            }
            slot->unit = i;
            slot->psl = p;
            slot->n = n;
            c = slot;
            ++loaded;
        }
        c->used = GetTickCount();
        if (!g_world.addPsl(c->psl, c->n)) Log("tunnel check: collision of %ls not understood", g_units[i].path);
    }
    if (!g_world.buildGrid()) return false;
    memcpy(g_worldUnits, need, sizeof(int) * nn);
    g_worldUnitCount = nn;
    g_worldOk = true;
    DWORD ms = GetTickCount() - t0;
    if (ms > 50) Log("tunnel check: collision for %d map unit(s) (%d read) ready in %lu ms", nn, loaded, (unsigned long)ms);
    return true;
}

// Is there a surface 0.3-40 m straight above (x, y, z)? gap = distance to the lowest one.
const float kRoofMin = 0.3f, kRoofMax = 40.0f;  // a bridge higher than 40 m lets the rain through
bool RoofAbove(float x, float y, float z, float& gap) {
    if (!WorldFor(x - 4, z - 4, x + 4, z + 4)) return false;
    coll::Hit hits[32];
    int n = g_world.groundHits(x, z, hits, 32);
    bool found = false;
    for (int i = 0; i < n; ++i) {
        float d = hits[i].y - y;
        if (d >= kRoofMin && d <= kRoofMax && (!found || d < gap)) { gap = d; found = true; }
    }
    return found;
}

// ---------------------------------------------------------------- worker: ini + tunnel test
void ReadConfig(bool log) {
    LONG en = GetPrivateProfileIntW(L"Conditions", L"RainEverywhere", 1, g_iniPath) != 0;
    if (InterlockedExchange(&g_cfgEnabled, en) != en || log) Log("ini: RainEverywhere=%ld", en);
}

DWORD WINAPI CollisionWorker(LPVOID) {
    ReadConfig(true);
    DWORD lastIni = GetTickCount();
    LONG seen = -1;
    int clearRuns = 0;
    for (;;) {
        Sleep(100);
        if (GetTickCount() - lastIni >= 1000) {
            lastIni = GetTickCount();
            ReadConfig(false);
        }
        if (!g_active) {
            if (g_covered) InterlockedExchange(&g_covered, 0);
            clearRuns = 0;
            continue;
        }
        float p[3];
        LONG seq;
        EnterCriticalSection(&g_camLock);
        memcpy(p, g_cam, sizeof(p));
        seq = g_camSeq;
        LeaveCriticalSection(&g_camLock);
        if (seq == seen) continue;
        seen = seq;
        BuildIndex();
        float gap = 0;
        if (RoofAbove(p[0], p[1], p[2], gap)) {
            g_roofGap = gap;
            clearRuns = 0;
            InterlockedExchange(&g_covered, 1);
        } else if (g_covered && ++clearRuns >= 3) {  // 0.3 s in the open before the rain comes back
            InterlockedExchange(&g_covered, 0);
            clearRuns = 0;
        }
    }
}

// ---------------------------------------------------------------- install
uint8_t* AllocNear(uintptr_t target) {
    MEMORY_BASIC_INFORMATION mbi;
    for (uintptr_t a = (target & ~(uintptr_t)0xFFFF) - 0x10000; a > 0x10000 && target - a < 0x70000000; a -= 0x10000) {
        if (VirtualQuery((void*)a, &mbi, sizeof(mbi)) != sizeof(mbi) || mbi.State != MEM_FREE) continue;
        void* p = VirtualAlloc((void*)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return (uint8_t*)p;
    }
    return nullptr;
}

// The call at 0x2B06C6 goes to a stub: save the argument registers (rcx, rdx, r8, r9, xmm0-3), call RainTick,
// restore them and jump to whatever the call went to before (the game's UI update, or another plugin's hook).
bool InstallTick() {
    uint8_t call[5];
    int32_t rel;
    if (!SafeRead(g_base + kRvaUiUpdateCall, call, 5) || call[0] != 0xE8) return false;
    memcpy(&rel, call + 1, 4);
    uintptr_t at = g_base + kRvaUiUpdateCall, orig = at + 5 + (intptr_t)rel;
    if (orig != g_base + kRvaUiUpdate) return false;
    uint8_t* s = AllocNear(at);
    if (!s) {
        Log("no memory near the game code for the tick stub - not enabled");
        return false;
    }
    static const uint8_t pre[] = {
        0x51, 0x52, 0x41, 0x50, 0x41, 0x51,                    // push rcx, rdx, r8, r9
        0x48, 0x83, 0xEC, 0x68,                                // sub rsp,68h (aligned: entry 8 + 4*8 + 68h)
        0xF3, 0x0F, 0x7F, 0x44, 0x24, 0x20,                    // movdqu [rsp+20h],xmm0
        0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x30,                    // movdqu [rsp+30h],xmm1
        0xF3, 0x0F, 0x7F, 0x54, 0x24, 0x40,                    // movdqu [rsp+40h],xmm2
        0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x50,                    // movdqu [rsp+50h],xmm3
        0x48, 0xB8};                                           // mov rax, imm64
    static const uint8_t post[] = {
        0xFF, 0xD0,                                            // call rax
        0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20,                    // movdqu xmm0,[rsp+20h]
        0xF3, 0x0F, 0x6F, 0x4C, 0x24, 0x30,
        0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x40,
        0xF3, 0x0F, 0x6F, 0x5C, 0x24, 0x50,
        0x48, 0x83, 0xC4, 0x68,                                // add rsp,68h
        0x41, 0x59, 0x41, 0x58, 0x5A, 0x59,                    // pop r9, r8, rdx, rcx
        0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};                   // jmp [rip+0]
    size_t o = 0;
    memcpy(s + o, pre, sizeof pre); o += sizeof pre;
    uintptr_t fn = (uintptr_t)&RainTick;
    memcpy(s + o, &fn, 8); o += 8;
    memcpy(s + o, post, sizeof post); o += sizeof post;
    memcpy(s + o, &orig, 8); o += 8;
    FlushInstructionCache(GetCurrentProcess(), s, o);
    int32_t nrel = (int32_t)((intptr_t)s - (intptr_t)(at + 5));
    DWORD old;
    if (!VirtualProtect((void*)(at + 1), 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)(at + 1), &nrel, 4);
    VirtualProtect((void*)(at + 1), 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, 5);
    Log("tick hooked: call at rva %X -> stub -> rva %X", (unsigned)kRvaUiUpdateCall, (unsigned)kRvaUiUpdate);
    return true;
}

DWORD WINAPI Init(LPVOID) {
    if (GetModuleHandleW(L"NFSHPR_RainEverywhere.asi")) {
        Log("NFSHPR_RainEverywhere.asi is loaded too - the helper leaves the rain to it (delete that asi)");
        return 0;
    }
    // the protector decrypts the code after start-up: wait for the call we hook
    int i = 0;
    uint8_t call[5];
    int32_t rel;
    for (; i < 1200; ++i, Sleep(250)) {
        if (!SafeRead(g_base + kRvaUiUpdateCall, call, 5) || call[0] != 0xE8) continue;
        memcpy(&rel, call + 1, 4);
        if (kRvaUiUpdateCall + 5 + (intptr_t)rel == kRvaUiUpdate) break;
    }
    if (i >= 1200 || !InstallTick()) {
        Log("the UI update call at rva %X is not as analysed - rain everywhere disabled", (unsigned)kRvaUiUpdateCall);
        return 0;
    }
    HANDLE t = CreateThread(nullptr, 0, CollisionWorker, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    Log("ready");
    return 0;
}


void Start() {
    InitializeCriticalSection(&g_camLock);
    HANDLE t = CreateThread(nullptr, 0, Init, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}

}  // namespace rain
