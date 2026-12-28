// ===================================================================== parked cops + route knowledge (v56)
// Port of the HP2010 helper's 16.12-16.18 (claude/hp2010-stationary-cops-plan.md). Single Race racer Hot Pursuit.
//
// How the game does it (LUA.BNDL Primitives_AI.lua P30 UpdateDeployAI, same script as HP2010):
//   - a cop whose OpponentData has a spawn trigger (+0x08, GetMidRaceJoinTrigger) and no percentage (+0x04) is not
//     placed at the start; its deploy task asks GetTriggerDistanceFromPlayer(trigger) and, below DeployDistance (350 in
//     the racer HP script), spawns it standing at GetTriggerPosition / GetTriggerDirection of
//     GetFirstTriggerIndex(trigger), then OnCopAddedToHotPursuit unless DoIntroCutScene (+0x19) is set ("new unit").
//   - between checks the task waits 15 s (it returns 0, 15).
// The helper:
//   - at launch (ApplyAICount, after the cop count is written) counts the route's spots from the start line
//     (LaunchSpotCount, 16.18) and gives the last min(ParkedCops, spots) cop entries placeholder triggers 911000000 + j
//     (+0x04 = 0, +0x18 HasToActivateOnPlayer = 1, +0x19 DoIntroCutScene = 1); every other cop entry keeps the event's
//     own values (the original bytes are kept and put back at every launch: the records stay in memory);
//   - the four trigger natives (jmp thunks, trampoline slots 60-63) answer for the placeholders (fake trigger indices
//     30000 + j) and pass anything else on;
//   - at the first deploy poll the spots are chosen on the race line (learned route<n>.csv if it covers 90 %, else
//     route<n>_est.csv scaled to the race distance) from the route's own points, scripts\routes\route<n>_cops.csv (Cop
//     Spawn Map): within 30 m sideways / 8 m in height of the line, facing the race (cos >= 0.7), 200 m after the start,
//     200 m before the finish and 50 m ahead of the player; points closer than 50 m along the route count as one spot;
//     N spots spread evenly (16.17: a player up to 500 m behind the start line counts as 0 m);
//   - the deploy poll is 1 s instead of 15 s in Single Race Hot Pursuit (the constant in the loaded UpdateDeployAI
//     prototype, found by its instructions LOADK 4 0.0 / LOADK 5 15.0 / RETURN 4 3);
//   - a placeholder answers its distance ahead of the player along the route, and 0 (deploy now) once the player is
//     within 350 m + his speed x poll interval x 1.2 (max 1500 m); a passed spot moves to the next free one 250 m ahead.
// Race state (world W = [base+0x1279218], read the way the natives do): player [W+0x6C04]; distance to finish of
// competitor c float [W+0x15EE18+4c] (GetDistanceToFinish 0x299BB0; FLT_MAX = unknown); race distance float
// [W+0x15EC1C+20n], n = [W+0x15ECC0] (0x2B5290); active byte [W+0x23688+c] (IsCompetitorActive 0x29A590 -> 0x22FE40);
// cop wrecked [[[W+0x239F0]+0xB90+8c]+0xF0] (IsCopWrecked 0x2A0E40 -> 0x25C7F0).
// Route knowledge: the positions of the player and the AI racers are binned every 20 m of route distance, on the game
// thread (cop updates, competitor info updates, deploy polls; 4 times a second), and kept in scripts\routes\route<n>.csv
// (saved by a small thread every 20 s). Race, Hot Pursuit and Cop Hot Pursuit of a route share the files. The HP2010
// files carry over unchanged (same map, same world coordinates, same route numbers n).



namespace parked {

const uint32_t kIdBase = 911000000;
const int kIdxBase = 30000, kMax = 6;
const int kSlotDist = 60, kSlotFirst = 61, kSlotPos = 62, kSlotDir = 63;

int Hook_Dist(lua_State* L);
int Hook_First(lua_State* L);
int Hook_Pos(lua_State* L);
int Hook_Dir(lua_State* L);
Binding g_bDist = {"GetTriggerDistanceFromPlayer", 0x2979B0, 0x295378, Hook_Dist, nullptr};
Binding g_bFirst = {"GetFirstTriggerIndex", 0x297AD0, 0x29538E, Hook_First, nullptr};
Binding g_bPos = {"GetTriggerPosition", 0x297C20, 0x2953BA, Hook_Pos, nullptr};
Binding g_bDir = {"GetTriggerDirection", 0x297E40, 0x2953D0, Hook_Dir, nullptr};
const Binding kMidRaceJoinTrigger = {"GetMidRaceJoinTrigger", 0x28EF90, 0x28DA70, nullptr, nullptr};  // called

// Lua API used here only (checked at start-up; the image is sorted by name, so they sit next to the others)
const ApiSig kCreateTable = {0xC68AA0, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C}};
const ApiSig kSetTable = {0xC69BF0, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B}};
const ApiSig kGetField = {0xC68E00, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83}};
typedef void (*Fn_createtable)(lua_State*, int, int);
typedef void (*Fn_settable)(lua_State*, int);
typedef void (*Fn_getfield)(lua_State*, int, const char*);
Fn_createtable lua_createtable_;
Fn_settable lua_settable_;
Fn_getfield lua_getfield_;

// race state
const uintptr_t kRvaWorld = 0x1279218;
const uint32_t kOffDtf = 0x15EE18, kOffRaceDistBase = 0x15EC1C, kOffRaceDistIdx = 0x15ECC0, kOffActive = 0x23688;
const uint32_t kOffCopObjects = 0x239F0, kOffCopObjArray = 0xB90, kOffCopWrecked = 0xF0;
const uintptr_t kRvaDtfAt = 0x299BDD;  // GetDistanceToFinish: mov rdx,[world]; ...; movss xmm0,[rdx+r8*4+15EE18h]
const uint8_t kDtf[] = {0x48, 0x8B, 0x15, 0x34, 0xF6, 0xFD, 0x00, 0x48, 0x8B, 0xCF, 0x4C, 0x63, 0xC3, 0xF3, 0x42,
                        0x0F, 0x10, 0x84, 0x82, 0x18, 0xEE, 0x15, 0x00};
const uintptr_t kRvaRaceDistAt = 0x2B52C7;  // mov eax,[rbx+15ECC0h]; dec eax; lea rcx,[rax+rax*4]; movss xmm0,[rbx+rcx*4+15EC30h]
const uint8_t kRaceDist[] = {0x8B, 0x83, 0xC0, 0xEC, 0x15, 0x00, 0xFF, 0xC8, 0x48, 0x8D, 0x0C, 0x80, 0xF3, 0x0F, 0x10,
                             0x84, 0x8B, 0x30, 0xEC, 0x15, 0x00};
const uintptr_t kRvaActiveAt = 0x29A5AB;  // IsCompetitorActive: mov rcx,[world]; ...; add rcx,1F1B0h
const uint8_t kActive[] = {0x48, 0x8B, 0x0D, 0x66, 0xEC, 0xFD, 0x00, 0xF2, 0x0F, 0x2C, 0xD0, 0x48, 0x81, 0xC1, 0xB0, 0xF1, 0x01, 0x00};
const uintptr_t kRvaActiveGetAt = 0x22FE40;  // movsxd rax,edx; movzx eax,byte [rax+rcx+44D8h]; ret
const uint8_t kActiveGet[] = {0x48, 0x63, 0xC2, 0x0F, 0xB6, 0x84, 0x08, 0xD8, 0x44, 0x00, 0x00, 0xC3};
const uintptr_t kRvaCopObjAt = 0x25C7F0;  // movsxd rax,edx; mov rax,[rcx+rax*8+0B90h]; ret
const uint8_t kCopObj[] = {0x48, 0x63, 0xC2, 0x48, 0x8B, 0x84, 0xC1, 0x90, 0x0B, 0x00, 0x00, 0xC3};
const uintptr_t kRvaWreckedAt = 0x2A0E5F;  // IsCopWrecked: mov rax,[world]; ...; mov rcx,[rax+239F0h]; call; movzx ebx,[rax+0F0h]
const uint8_t kWrecked[] = {0x48, 0x8B, 0x05, 0xB2, 0x83, 0xFD, 0x00, 0xF2, 0x0F, 0x2C, 0xD0, 0x48, 0x8B, 0x88, 0xF0, 0x39,
                            0x02, 0x00, 0xE8, 0x7A, 0xB9, 0xFB, 0xFF, 0x33, 0xD2, 0x48, 0x8B, 0xCF, 0x0F, 0xB6, 0x98, 0xF0};

bool g_stateOk;   // the race state reads above match the code
bool g_hooked;    // all four trigger natives hooked
bool g_pollFast;  // the deploy check interval is 1 s (DeployPollPatch)
DWORD g_gameThread;

uintptr_t World() {
    uintptr_t w = 0;
    return SafeRead(g_base + kRvaWorld, &w, 8) ? w : 0;
}
int PlayerIndex(uintptr_t W) {
    int p = -1;
    return W && SafeRead(W + 0x6C04, &p, 4) && p >= 0 && p < 8 ? p : -1;
}
float RaceDistance(uintptr_t W) {
    int32_t n = 0;
    float rd = 0;
    if (!g_stateOk || !W || !SafeRead(W + kOffRaceDistIdx, &n, 4) || n < 1 || n > 64 ||
        !SafeRead(W + kOffRaceDistBase + 20 * (uintptr_t)n, &rd, 4))
        return 0;
    return rd > 50.f && rd < 200000.f ? rd : 0;
}
// distance to finish of competitor c, -1 = unknown
float Dtf(uintptr_t W, int c) {
    float v = -1;
    if (!g_stateOk || !W || c < 0 || c > 7 || !SafeRead(W + kOffDtf + 4 * (uintptr_t)c, &v, 4)) return -1;
    return v >= 0 && v < 1e9f ? v : -1;
}
bool CompActive(uintptr_t W, int c) {
    uint8_t a = 0;
    return W && c >= 0 && c < 8 && SafeRead(W + kOffActive + c, &a, 1) && a;
}
// a cop that is wrecked or waiting to respawn
bool CopDown(uintptr_t W, int c) {
    uintptr_t mgr = 0, obj = 0, flags = 0;
    uint8_t wr = 0, pend = 0;
    if (W && SafeRead(W + kOffCopObjects, &mgr, 8) && mgr && SafeRead(mgr + kOffCopObjArray + 8 * (uintptr_t)c, &obj, 8) && obj &&
        SafeRead(obj + kOffCopWrecked, &wr, 1) && wr)
        return true;
    if (W && SafeRead(W + saferesp::kOffRespawnFlags, &flags, 8) && flags &&
        SafeRead(flags + saferesp::kOffPendingFlags + c, &pend, 1) && (pend & 4))
        return true;
    return false;
}
// the player's route distance from the start (race distance - distance to finish); -1e9 = unknown
float PlayerS(uintptr_t W, int player, float rd) {
    float d = Dtf(W, player);
    if (d < 0 || rd <= 0) return -1e9f;
    return rd - d;
}

// ---------------------------------------------------------------- route files
const float kBin = 20.f;
struct Bin { float x, y, z; uint8_t have; };
struct EstPt { float s, x, y, z; };
Bin* g_bins;
int g_binN, g_binCap;
EstPt* g_est;
int g_estN, g_estCap;
float g_estTotal;  // its own length (its route distances are scaled to the race distance when used)
float g_estGame;   // the game's route length from its header ("game length G"; 0 = not given)
CRITICAL_SECTION g_routeLock;
LONG g_routeKey = -1;
bool g_routeDirty;
DWORD g_routeSaved;
int g_recFilled;
float g_recX[8], g_recZ[8];
DWORD g_recT[8];
LONG g_samplesEvent = -1, g_samples;
struct RouteLock { RouteLock() { EnterCriticalSection(&g_routeLock); } ~RouteLock() { LeaveCriticalSection(&g_routeLock); } };

LONG RouteKey(LONG ev) { return ev >= 2100000 && ev < 2500000 ? ev % 100000 : -1; }
// scripts\routes\route<n><suffix>.csv
void RoutePath(LONG key, const wchar_t* suffix, wchar_t* out, size_t cap) {
    wchar_t dir[MAX_PATH];
    wcsncpy(dir, g_iniPath, MAX_PATH - 1);
    dir[MAX_PATH - 1] = 0;
    if (wchar_t* sl = wcsrchr(dir, L'\\')) sl[1] = 0;
    wcscat(dir, L"routes");
    CreateDirectoryW(dir, nullptr);
    _snwprintf(out, cap, L"%ls\\route%ld%ls.csv", dir, (long)key, suffix);
    out[cap - 1] = 0;
}
// v66: the length of an event's route in metres from the header of route<n>_est.csv, 0 = unknown (time progression)
float Metres(LONG ev) {
    LONG key = RouteKey(ev);
    if (key < 0) return 0;
    wchar_t p[MAX_PATH];
    char line[256];
    RoutePath(key, L"_est", p, MAX_PATH);
    float total = 0, game = 0;
    if (FILE* f = _wfopen(p, L"r")) {
        while (fgets(line, sizeof line, f) && line[0] == '#') {
            if (const char* t = strstr(line, "total=")) total = (float)atof(t + 6);
            if (const char* t = strstr(line, "game length ")) game = (float)atof(t + 12);
        }
        fclose(f);
    }
    return game > 0 ? game : total;
}
bool BinsGrow(int n) {
    if (n <= g_binN) return true;
    if (n > 12000) return false;
    if (n > g_binCap) {
        int cap = g_binCap ? g_binCap : 1024;
        while (cap < n) cap *= 2;
        Bin* b = (Bin*)realloc(g_bins, sizeof(Bin) * cap);
        if (!b) return false;
        g_bins = b;
        g_binCap = cap;
    }
    memset(g_bins + g_binN, 0, sizeof(Bin) * (n - g_binN));
    g_binN = n;
    return true;
}
void EstPush(const EstPt& e) {
    if (g_estN == g_estCap) {
        int cap = g_estCap ? g_estCap * 2 : 1024;
        EstPt* p = (EstPt*)realloc(g_est, sizeof(EstPt) * cap);
        if (!p) return;
        g_est = p;
        g_estCap = cap;
    }
    g_est[g_estN++] = e;
}
// (lock held)
void RouteLoad(LONG key) {
    g_binN = 0;
    g_routeKey = key;
    g_routeDirty = false;
    g_recFilled = 0;
    memset(g_recT, 0, sizeof g_recT);
    wchar_t p[MAX_PATH];
    char line[256];
    RoutePath(key, L"", p, MAX_PATH);
    if (FILE* f = _wfopen(p, L"r")) {
        while (fgets(line, sizeof line, f)) {
            float sv, x, y, z;
            if (line[0] == '#' || sscanf(line, "%f,%f,%f,%f", &sv, &x, &y, &z) != 4 || !(sv >= 0 && sv < 200000.f)) continue;
            int b = (int)(sv / kBin);
            if (!BinsGrow(b + 1)) continue;
            g_bins[b].x = x; g_bins[b].y = y; g_bins[b].z = z; g_bins[b].have = 1;
            ++g_recFilled;
        }
        fclose(f);
    }
    g_estN = 0;
    g_estTotal = g_estGame = 0;
    RoutePath(key, L"_est", p, MAX_PATH);
    if (FILE* f = _wfopen(p, L"r")) {
        while (fgets(line, sizeof line, f)) {
            if (line[0] == '#') {
                if (const char* t = strstr(line, "total=")) g_estTotal = (float)atof(t + 6);
                if (const char* t = strstr(line, "game length ")) g_estGame = (float)atof(t + 12);
                continue;
            }
            EstPt e;
            if (sscanf(line, "%f,%f,%f,%f", &e.s, &e.x, &e.y, &e.z) == 4) EstPush(e);
        }
        fclose(f);
        if (!(g_estTotal > 100.f)) g_estN = 0;
    }
}
void RouteSave() {  // (lock held)
    if (g_routeKey < 0 || !g_routeDirty) return;
    wchar_t p[MAX_PATH];
    RoutePath(g_routeKey, L"", p, MAX_PATH);
    if (FILE* f = _wfopen(p, L"w")) {
        fprintf(f, "# NFSHPR Single Race helper: learned race line of Single Race route %ld (route distance m, x, y, z; every %.0f m)\n",
                (long)g_routeKey, kBin);
        for (int b = 0; b < g_binN; ++b)
            if (g_bins[b].have) fprintf(f, "%.0f,%.2f,%.2f,%.2f\n", (b + 0.5f) * kBin, g_bins[b].x, g_bins[b].y, g_bins[b].z);
        fclose(f);
    }
    g_routeDirty = false;
    g_routeSaved = GetTickCount();
}
void RouteUse(LONG key) {  // (lock held)
    if (key != g_routeKey) { RouteSave(); RouteLoad(key); }
}
bool RoutePut(float sv, float x, float y, float z) {  // (lock held)
    if (!(sv >= 0 && sv < 200000.f)) return false;
    int b = (int)(sv / kBin);
    if (!BinsGrow(b + 1) || g_bins[b].have) return false;
    g_bins[b].x = x; g_bins[b].y = y; g_bins[b].z = z; g_bins[b].have = 1;
    g_routeDirty = true;
    ++g_recFilled;
    return true;
}
// A point on the race line at route distance sv and the race direction there: the learned line where it has the point
// and its neighbours, else the estimated one (scaled to the race distance rd). Takes the lock.
// v58: the learned line has seams where a bin's neighbours were recorded by competitors with a different lag (the line
// jumps back 100-330 m between two bins); the tangent across a seam points backwards. A learned point is used only when
// both steps to its neighbours are under 45 m and its direction agrees with the estimated line (cos >= 0.5).
bool RouteAt(float sv, float rd, float p[3], float t[2]) {
    RouteLock lk;
    LONG key = RouteKey(g_launchedEvent);
    if (key < 0) return false;
    RouteUse(key);
    float ep[3] = {0, 0, 0}, et[2] = {0, 0};
    bool estOk = false;
    if (g_estN >= 3 && rd > 0 && g_estTotal > 100.f) {
        float se = sv * g_estTotal / rd;
        int i = 1;
        while (i + 1 < g_estN && g_est[i].s < se) ++i;
        if (i + 1 < g_estN) {
            float tx = g_est[i + 1].x - g_est[i - 1].x, tz = g_est[i + 1].z - g_est[i - 1].z, tl = coll::Sqrtf(tx * tx + tz * tz);
            if (tl > 5.f) {
                ep[0] = g_est[i].x; ep[1] = g_est[i].y; ep[2] = g_est[i].z;
                et[0] = tx / tl; et[1] = tz / tl;
                estOk = true;
            }
        }
    }
    int b = (int)(sv / kBin);
    if (sv >= 0 && b >= 1 && b + 1 < g_binN && g_bins[b].have && g_bins[b - 1].have && g_bins[b + 1].have) {
        const Bin &a = g_bins[b - 1], &m = g_bins[b], &n = g_bins[b + 1];
        float s1x = m.x - a.x, s1z = m.z - a.z, s2x = n.x - m.x, s2z = n.z - m.z;
        float tx = n.x - a.x, tz = n.z - a.z, tl = coll::Sqrtf(tx * tx + tz * tz);
        bool ok = tl > 5.f && s1x * s1x + s1z * s1z < 45.f * 45.f && s2x * s2x + s2z * s2z < 45.f * 45.f;
        if (ok && estOk && (tx * et[0] + tz * et[1]) / tl < 0.5f) ok = false;
        if (ok) {
            p[0] = m.x; p[1] = m.y; p[2] = m.z;
            t[0] = tx / tl; t[1] = tz / tl;
            return true;
        }
    }
    if (!estOk) return false;
    p[0] = ep[0]; p[1] = ep[1]; p[2] = ep[2];
    t[0] = et[0]; t[1] = et[1];
    return true;
}

// v58 (cop tracker): where a point lies on the estimated race line: route distance (scaled to the race distance rd) and
// the race direction there. Only points within 40 m sideways / 10 m in height count; with hint >= 0 (a route distance
// close to the answer) the candidate nearest the hint along the route wins, so roads the route uses twice are told
// apart. Takes the lock.
bool LineLocate(float x, float y, float z, float rd, float hint, float& s, float& tx, float& tz) {
    RouteLock lk;
    LONG key = RouteKey(g_launchedEvent);
    if (key < 0) return false;
    RouteUse(key);
    if (g_estN < 3 || rd <= 0 || !(g_estTotal > 100.f)) return false;
    float k = rd / g_estTotal;
    int best = -1;
    float bestScore = 1e30f;
    for (int i = 0; i < g_estN; ++i) {
        float dx = g_est[i].x - x, dz = g_est[i].z - z, d2 = dx * dx + dz * dz;
        if (d2 > 40.f * 40.f || coll::Absf(g_est[i].y - y) > 10.f) continue;
        float sc = hint >= 0 ? coll::Absf(g_est[i].s * k - hint) : d2;
        if (sc < bestScore) { bestScore = sc; best = i; }
    }
    if (best < 0) return false;
    int i0 = best > 0 ? best - 1 : best, i1 = best + 1 < g_estN ? best + 1 : best;
    float ax = g_est[i0].x, az = g_est[i0].z, ex = g_est[i1].x - ax, ez = g_est[i1].z - az, el = ex * ex + ez * ez;
    if (!(el > 1.f)) return false;
    float u = ((x - ax) * ex + (z - az) * ez) / el;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    s = (g_est[i0].s + (g_est[i1].s - g_est[i0].s) * u) * k;
    float el1 = coll::Sqrtf(el);
    tx = ex / el1;
    tz = ez / el1;
    return true;
}

// Learning, on the game thread (VehiclePos calls the game's transform getter): 4 times a second.
void RouteTick() {
    static DWORD last;
    if (!g_stateOk || !saferesp::g_vehOk || GetCurrentThreadId() != g_gameThread) return;
    DWORD now = GetTickCount();
    if (now - last < 250) return;
    last = now;
    LONG ev = g_launchedEvent, key = RouteKey(ev);
    if (key < 0 || !SingleRaceEvent() || SR_PickerVisible()) return;
    uintptr_t W = World();
    float rd = RaceDistance(W);
    if (rd <= 0) return;
    RouteLock lk;
    RouteUse(key);
    if (g_samplesEvent != E.number) { g_samplesEvent = E.number; g_samples = 0; }
    for (int c = 0; c < 8; ++c) {
        saferesp::Comp k;
        float d = Dtf(W, c);
        if (!saferesp::ReadComp(W, c, k) || k.cop || !CompActive(W, c) || d < 0 || d >= rd) { g_recT[c] = 0; continue; }
        bool ok = true;
        if (g_recT[c] && now - g_recT[c] < 1000) {  // skip jumps (resets, teleports)
            float dx = k.x - g_recX[c], dz = k.z - g_recZ[c];
            if (dx * dx + dz * dz > 60.f * 60.f) ok = false;
        }
        g_recX[c] = k.x; g_recZ[c] = k.z; g_recT[c] = now;
        if (ok && RoutePut(rd - d, k.x, k.y, k.z)) ++g_samples;
    }
}
DWORD WINAPI RouteSaveThread(LPVOID) {
    for (;;) {
        Sleep(1000);
        RouteLock lk;
        if (g_routeDirty && (GetTickCount() - g_routeSaved > 20000 || SR_PickerVisible() || !SingleRaceEvent())) RouteSave();
    }
}

// ---------------------------------------------------------------- spots
struct Cand { float x, y, z, dx, dz; uint32_t id; };
struct Spot { float x, y, z, dx, dz, s, lat; int cand; };
struct Smp { float x, y, z, s; };
const int kCandMax = 256;
Cand g_cands[kCandMax];
int g_candN;
Spot g_spots[kCandMax];
char g_used[kCandMax];
int g_spotN;
wchar_t g_candPath[MAX_PATH];

void LoadCandidates(LONG key) {
    g_candN = 0;
    RoutePath(key, L"_cops", g_candPath, MAX_PATH);
    FILE* f = _wfopen(g_candPath, L"r");
    if (!f) {
        Log("parked cops: no cop spawn points for route %ld (scripts\\routes\\route%ld_cops.csv)", (long)key, (long)key);
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, f) && g_candN < kCandMax) {
        if (line[0] == '#') continue;
        unsigned id;
        float x, y, z, dx, dy, dz;
        if (sscanf(line, "%u,%f,%f,%f,%f,%f,%f", &id, &x, &y, &z, &dx, &dy, &dz) != 7) continue;
        float L = coll::Sqrtf(dx * dx + dz * dz);
        if (!(L > 1e-3f)) continue;
        g_cands[g_candN++] = Cand{x, y, z, dx / L, dz / L, id};
    }
    fclose(f);
}

// The route's points that fit the race line rs: within 30 m sideways and 8 m in height, facing the race, route distance
// in [sMin, sMax]; one spot per 50 m (the one nearest the line). Returns the spot count (out: up to kCandMax).
int MatchSpots(const Smp* rs, int rn, float sMin, float sMax, Spot* out, int& nNear, int& nDir, int& nRange) {
    Spot tmp[kCandMax];
    int tn = 0;
    for (int ci = 0; ci < g_candN; ++ci) {
        const Cand& c = g_cands[ci];
        int best = -1;
        float bd = 1e9f;
        for (int i = 0; i < rn; ++i) {
            float dx = rs[i].x - c.x, dz = rs[i].z - c.z, d2 = dx * dx + dz * dz;
            if (d2 < bd && coll::Absf(rs[i].y - c.y) < 8.f) { bd = d2; best = i; }
        }
        if (best < 0) continue;
        float lat2 = bd;  // distance to the line itself (the segments to the neighbouring points)
        for (int nb = best - 1; nb <= best; ++nb) {
            if (nb < 0 || nb + 1 >= rn || rs[nb + 1].s - rs[nb].s > 70.f) continue;
            float ax = rs[nb].x, az = rs[nb].z, ex = rs[nb + 1].x - ax, ez = rs[nb + 1].z - az, el = ex * ex + ez * ez;
            if (el < 1e-3f) continue;
            float t = ((c.x - ax) * ex + (c.z - az) * ez) / el;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            float qx = ax + ex * t - c.x, qz = az + ez * t - c.z, q2 = qx * qx + qz * qz;
            if (q2 < lat2) lat2 = q2;
        }
        bd = lat2;
        if (bd > 30.f * 30.f) continue;
        ++nNear;
        int a = best > 0 && rs[best].s - rs[best - 1].s < 70.f ? best - 1 : best;
        int b = best + 1 < rn && rs[best + 1].s - rs[best].s < 70.f ? best + 1 : best;
        float tx = rs[b].x - rs[a].x, tz = rs[b].z - rs[a].z, tl = coll::Sqrtf(tx * tx + tz * tz);
        if (!(tl > 1.f)) continue;
        tx /= tl; tz /= tl;
        if (c.dx * tx + c.dz * tz < 0.7f) continue;
        ++nDir;
        float s = rs[best].s;
        if (s < sMin || s > sMax) continue;
        ++nRange;
        tmp[tn++] = Spot{c.x, c.y, c.z, c.dx, c.dz, s, coll::Sqrtf(bd), ci};
    }
    for (int i = 1; i < tn; ++i)  // by route distance
        for (int j = i; j > 0 && tmp[j].s < tmp[j - 1].s; --j) { Spot t = tmp[j]; tmp[j] = tmp[j - 1]; tmp[j - 1] = t; }
    int n = 0;
    for (int i = 0; i < tn; ++i) {
        if (n && tmp[i].s - out[n - 1].s < 50.f) {
            if (tmp[i].lat < out[n - 1].lat) out[n - 1] = tmp[i];
            continue;
        }
        out[n++] = tmp[i];
    }
    return n;
}

// The race line as samples: learned bins, or the estimate scaled to length G. (lock held) Caller frees.
Smp* LineSamples(float G, bool learned, int* n) {
    *n = 0;
    Smp* rs = (Smp*)malloc(sizeof(Smp) * (size_t)(learned ? g_binN : g_estN) + 16);
    if (!rs) return nullptr;
    if (learned) {
        for (int b = 0; b < g_binN; ++b)
            if (g_bins[b].have) rs[(*n)++] = Smp{g_bins[b].x, g_bins[b].y, g_bins[b].z, (b + 0.5f) * kBin};
    } else {
        for (int i = 0; i < g_estN; ++i) rs[(*n)++] = Smp{g_est[i].x, g_est[i].y, g_est[i].z, g_est[i].s * G / g_estTotal};
    }
    return rs;
}
float Coverage(float len) {  // (lock held) % of the route's 20 m bins learned
    int nb = (int)(len / kBin), known = 0;
    for (int b = 0; b < nb && b < g_binN; ++b) known += g_bins[b].have;
    return nb ? 100.f * known / nb : 0;
}

// 16.18: how many spots the route offers from the start line (the line known before the race: learned, else the estimate
// at the game's length). -1 = no line or no points.
int LaunchSpotCount(LONG key, float* raceLen) {
    RouteLock lk;
    RouteUse(key);
    float G = g_estGame > 0 ? g_estGame : g_estTotal;
    *raceLen = G;
    if (!(G > 400.f)) return -1;
    bool learned = Coverage(G) >= 90.f;
    if (!learned && g_estN <= 10) return -1;
    int rn;
    Smp* rs = LineSamples(G, learned, &rn);
    if (!rs) return -1;
    LoadCandidates(key);
    int a = 0, b = 0, c = 0;
    Spot tmp[kCandMax];
    int k = g_candN ? MatchSpots(rs, rn, 200.f, G - 200.f, tmp, a, b, c) : -1;
    free(rs);
    return k;
}

// ---------------------------------------------------------------- slots
struct Slot {
    bool bound, fallback, deployed;
    Spot sp;
    DWORD lastPoll;
    float pollS;      // seconds between the deploy task's polls (measured)
    int comp;
    uintptr_t od;     // the cop's OpponentData (flags +0x18 / +0x19)
};
int g_n, g_racers, g_cops;
Slot g_slot[kMax];
bool g_bindDone;
float g_raceDist;
DWORD g_vT;
float g_vS = -1e9f, g_v = 40.f;  // player speed along the route (m/s), measured between polls
int g_bindEvent = -1;

// OpponentData bytes the helper changes (+0x04 percentage, +0x08 trigger, +0x18 / +0x19 flags), as the bundle has them
struct OdBackup { uintptr_t od; float pct; uint32_t trig; uint8_t act, intro; };
OdBackup g_odBackup[64];
int g_odBackupN;
OdBackup* Backup(uintptr_t od) {
    for (int i = 0; i < g_odBackupN; ++i)
        if (g_odBackup[i].od == od) return &g_odBackup[i];
    if (g_odBackupN == 64) return nullptr;
    OdBackup& b = g_odBackup[g_odBackupN];
    if (!SafeRead(od + 4, &b.pct, 4) || !SafeRead(od + 8, &b.trig, 4) || !SafeRead(od + 0x18, &b.act, 1) || !SafeRead(od + 0x19, &b.intro, 1))
        return nullptr;
    b.od = od;
    ++g_odBackupN;
    return &b;
}
void SetFlags(uintptr_t od, uint8_t v) {
    if (od) { WriteMem((void*)(od + 0x18), &v, 1); WriteMem((void*)(od + 0x19), &v, 1); }
}

int SlotOf(double v, double base) {
    double j = v - base;
    if (j < 0 || j >= g_n || j != (double)(int)j) return -1;
    return (int)j;
}

// Calls a vector-returning native with numeric arguments; reads the returned table's x, y, z. Clears the stack.
bool CallVec(lua_State* L, lua_CFunction f, int comp, float out[3]) {
    lua_settop_(L, 0);
    lua_pushnumber_(L, (double)comp);
    int n = f(L);
    int top = lua_gettop_(L), idx = top - n + 1;
    bool ok = n >= 1 && idx >= 1 && lua_type_(L, idx) == 5 /* LUA_TTABLE */;
    static const char* const kXyz[3] = {"x", "y", "z"};
    for (int k = 0; ok && k < 3; ++k) {
        lua_getfield_(L, idx, kXyz[k]);
        out[k] = (float)lua_tonumber_(L, -1);
        lua_settop_(L, -2);
    }
    lua_settop_(L, 0);
    return ok;
}
// pushes a {x, y, z} table the way the game's vector natives do (lua_createtable, then settable "x" / "y" / "z")
int PushVec(lua_State* L, float x, float y, float z) {
    lua_settop_(L, 0);
    lua_createtable_(L, 0, 0);
    int t = lua_gettop_(L);
    const float v[3] = {x, y, z};
    static const char* const kXyz[3] = {"x", "y", "z"};
    for (int k = 0; k < 3; ++k) {
        lua_pushstring_(L, kXyz[k]);
        lua_pushnumber_(L, (double)v[k]);
        lua_settable_(L, t);
    }
    return 1;
}

void Bind(lua_State* L, uintptr_t W, int player) {
    g_bindDone = true;
    DWORD t0 = GetTickCount();
    g_raceDist = RaceDistance(W);
    float s0 = PlayerS(W, player, g_raceDist);
    // 16.17: the first poll can come while the player is still behind the start line (e.g. -24 m): that is the start
    if (s0 < 0 && s0 > -500.f) s0 = 0;
    // which competitor holds which placeholder (the competitor order is not the cop list order)
    lua_CFunction midRace = (lua_CFunction)(g_base + kMidRaceJoinTrigger.fnRva);
    for (int c = 0; c < 8; ++c) {
        lua_settop_(L, 0);
        lua_pushnumber_(L, (double)c);
        int n = midRace(L);
        double t = n >= 1 && lua_type_(L, -1) == LUA_TNUMBER ? lua_tonumber_(L, -1) : 0;
        lua_settop_(L, 0);
        int j = SlotOf(t, kIdBase);
        if (j >= 0) g_slot[j].comp = c;
    }
    if (g_raceDist <= 0 || s0 < 0) {
        Log("parked cops: race distance / player position unknown (%.0f / %.0f) - every parked cop starts behind the racers",
            g_raceDist, s0 < -1e8f ? -1.f : s0);
        for (int j = 0; j < g_n; ++j) { g_slot[j].fallback = true; SetFlags(g_slot[j].od, 0); }
        return;
    }
    LONG key = RouteKey(g_launchedEvent);
    RouteLock lk;
    RouteUse(key);
    float coverage = Coverage(g_raceDist);
    bool learned = coverage >= 90.f;
    int rn = 0;
    Smp* rs = (learned || g_estN > 10) ? LineSamples(g_raceDist, learned, &rn) : nullptr;
    LoadCandidates(key);
    int nNear = 0, nDir = 0, nRange = 0;
    float sMin = s0 + 50.f > 200.f ? s0 + 50.f : 200.f, sMax = g_raceDist - 200.f;
    g_spotN = rs ? MatchSpots(rs, rn, sMin, sMax, g_spots, nNear, nDir, nRange) : 0;
    free(rs);
    memset(g_used, 0, sizeof g_used);
    // even spread: target route distances, the nearest free spot to each
    int K = g_spotN, N = g_n, pick[kMax], pn = 0;
    if (K <= N) {
        for (int i = 0; i < K; ++i) pick[pn++] = i;
    } else {
        for (int i = 0; i < N; ++i) {
            float t = sMin + (i + 0.5f) * (sMax - sMin) / N;
            int bi = -1;
            float bdist = 1e9f;
            for (int k = 0; k < K; ++k) {
                if (g_used[k]) continue;
                float dd = coll::Absf(g_spots[k].s - t);
                if (dd < bdist) { bdist = dd; bi = k; }
            }
            if (bi >= 0) { g_used[bi] = 1; pick[pn++] = bi; }
        }
        for (int i = 1; i < pn; ++i)
            for (int j = i; j > 0 && pick[j] < pick[j - 1]; --j) { int t = pick[j]; pick[j] = pick[j - 1]; pick[j - 1] = t; }
        memset(g_used, 0, sizeof g_used);
    }
    for (int i = 0; i < pn; ++i) g_used[pick[i]] = 1;
    for (int j = 0; j < g_n; ++j) {
        Slot& sl = g_slot[j];
        sl.pollS = g_pollFast ? 1.f : 15.f;
        if (j < pn) {
            sl.bound = true;
            sl.sp = g_spots[pick[j]];
        } else {
            sl.fallback = true;
        }
        // a cop with DoIntroCutScene is only added to the pursuit by the intro when the player reaches it: one that
        // starts behind the racers must join silently, or it stays idle
        if (sl.fallback) SetFlags(sl.od, 0);
    }
    Log("parked cops: race line %s; route %ld: race distance %.0f m (the estimate's game length %.0f m), learned for %.0f %% "
        "(%d points; %ld learned in this event so far); player at %.0f m; %d points in route%ld_cops.csv: %d near the line, "
        "%d facing the race, %d in range (%.0f-%.0f m) -> %d spots (%lu ms)",
        learned ? "learned (route<n>.csv)" : g_estN > 10 ? "estimated (route<n>_est.csv)" : "NOT KNOWN (no route<n>_est.csv)",
        (long)key, g_raceDist, g_estGame, coverage, g_recFilled, (long)g_samples, s0, g_candN, (long)key, nNear, nDir, nRange,
        sMin, sMax, K, (unsigned long)(GetTickCount() - t0));
    for (int j = 0; j < g_n; ++j) {
        const Slot& sl = g_slot[j];
        if (sl.bound) {
            const Cand& c = g_cands[sl.sp.cand];
            Log("parked cops: cop %d -> point #%u at (%.1f, %.1f, %.1f), %.0f m into the route (%.0f m from the line)", sl.comp,
                c.id, c.x, c.y, c.z, sl.sp.s, sl.sp.lat);
        } else {
            Log("parked cops: cop %d -> no spot left - starts behind the racers", sl.comp);
        }
    }
}

bool Active() { return g_hooked && g_n > 0 && g_mode == kHotPursuit && E.singleRace && !InOnlineEvent(); }

int Hook_Dist(lua_State* L) {
    g_gameThread = GetCurrentThreadId();
    RouteTick();
    if (!Active() || lua_gettop_(L) < 1 || lua_type_(L, 1) != LUA_TNUMBER) return g_bDist.original(L);
    int j = SlotOf(lua_tonumber_(L, 1), kIdBase);
    if (j < 0) return g_bDist.original(L);
    uintptr_t W = World();
    int player = PlayerIndex(W);
    double result = 1e6;
    if (W && player >= 0) {
        if (g_bindDone && g_bindEvent != E.number) {  // restarted: choose again
            for (int k = 0; k < g_n; ++k) {
                Slot& t = g_slot[k];
                t.bound = t.fallback = t.deployed = false;
                t.lastPoll = 0;
            }
            g_bindDone = false;
            g_vS = -1e9f; g_vT = 0; g_v = 40.f;
        }
        if (!g_bindDone) { g_bindEvent = E.number; Bind(L, W, player); }
        Slot& sl = g_slot[j];
        DWORD now = GetTickCount();
        float sp = PlayerS(W, player, g_raceDist);
        if (sl.lastPoll) {
            float iv = (now - sl.lastPoll) / 1000.f;
            if (iv > 0.05f && iv < 60.f) sl.pollS = iv;
        }
        sl.lastPoll = now;
        if (sp > -1e8f) {  // player speed along the route
            if (g_vS > -1e8f && now - g_vT > 200) {
                float v = (sp - g_vS) / ((now - g_vT) / 1000.f);
                if (v >= 0 && v < 120.f) g_v = v;
            }
            if (now - g_vT > 200) { g_vS = sp; g_vT = now; }
        }
        if (sl.fallback || sl.deployed) {
            result = 0;
        } else if (sl.bound && sp > -1e8f) {
            float ahead = sl.sp.s - sp;
            if (ahead < 60.f) {  // passed (or nearly) before the cop was placed: the next free spot at least 250 m ahead
                int nk = -1;
                for (int k = 0; k < g_spotN; ++k)
                    if (!g_used[k] && g_spots[k].s - sp >= 250.f) { nk = k; break; }
                Log("parked cops: cop %d's spot (%.0f m into the route) was passed before the cop was placed (player at %.0f m, "
                    "polls %.1f s apart) - %s", sl.comp, sl.sp.s, sp, sl.pollS, nk >= 0 ? "moved to the next free spot" : "no free spot left, starts behind");
                if (nk >= 0) { g_used[nk] = 1; sl.sp = g_spots[nk]; ahead = sl.sp.s - sp; }
                else { sl.bound = false; sl.fallback = true; ahead = 0; SetFlags(sl.od, 0); }
            }
            float window = 350.f + g_v * sl.pollS * 1.2f;
            if (window > 1500.f) window = 1500.f;
            if (sl.fallback || ahead <= window) {
                result = 0;
                if (!sl.fallback)
                    Log("parked cops: %6.1f s  cop %d placed at its spot (%.0f m ahead of the player along the route, player %.0f km/h, "
                        "deploy polls %.1f s apart)", saferesp::Secs(), sl.comp, ahead, g_v * 3.6f, sl.pollS);
            } else {
                result = ahead;
            }
        }
        if (result == 0 && sl.fallback && !sl.deployed) Log("parked cops: %6.1f s  cop %d deployed behind the racers (no spot)", saferesp::Secs(), sl.comp);
        if (result == 0) sl.deployed = true;
    }
    lua_settop_(L, 0);
    lua_pushnumber_(L, result);
    return 1;
}

int Hook_First(lua_State* L) {
    if (!Active() || lua_gettop_(L) < 1 || lua_type_(L, 1) != LUA_TNUMBER) return g_bFirst.original(L);
    int j = SlotOf(lua_tonumber_(L, 1), kIdBase);
    if (j < 0) return g_bFirst.original(L);
    lua_settop_(L, 0);
    lua_pushnumber_(L, (double)(kIdxBase + j));
    return 1;
}

bool NearOrigin(const float v[3]) { return coll::Absf(v[0]) < 1.f && coll::Absf(v[2]) < 1.f; }

// A cop with no spot: its start slot behind the racers (the remapped one, as at the start; else its own), else 60 m
// behind the player on the race line.
bool FallbackVec(lua_State* L, const Slot& sl, bool dir, float out[3]) {
    if (CallVec(L, dir ? Hook_CutsceneDir : Hook_CutscenePos, sl.comp, out) && !(!dir && NearOrigin(out))) return true;
    lua_CFunction own = g_bindings[dir ? kCutsceneDir : kCutscenePos].original;
    if (CallVec(L, own, sl.comp, out) && !(!dir && NearOrigin(out))) return true;
    uintptr_t W = World();
    int player = PlayerIndex(W);
    float sp = PlayerS(W, player, g_raceDist), p[3], t[2];
    saferesp::Comp P;
    if (player < 0 || sp < -1e8f || !saferesp::ReadComp(W, player, P) || !RouteAt(sp > 0 ? sp : 0, g_raceDist, p, t)) return false;
    if (dir) { out[0] = t[0]; out[1] = 0; out[2] = t[1]; }
    else { out[0] = P.x - t[0] * 60.f; out[1] = P.y + 0.5f; out[2] = P.z - t[1] * 60.f; }
    return true;
}

int VecHook(lua_State* L, bool dir, lua_CFunction orig) {
    if (!Active() || lua_gettop_(L) < 1 || lua_type_(L, 1) != LUA_TNUMBER) return orig(L);
    int j = SlotOf(lua_tonumber_(L, 1), kIdxBase);
    if (j < 0) return orig(L);
    const Slot& sl = g_slot[j];
    float v[3] = {0, 0, 0};
    bool ok = true;
    if (sl.bound) {
        if (dir) { v[0] = sl.sp.dx; v[2] = sl.sp.dz; }
        else { v[0] = sl.sp.x; v[1] = sl.sp.y; v[2] = sl.sp.z; }
    } else {
        ok = FallbackVec(L, sl, dir, v);
    }
    if (!ok) {
        Log("parked cops: no %s for cop %d - (0, 0, 0)", dir ? "direction" : "position", sl.comp);
        v[0] = v[1] = v[2] = 0;
        if (dir) v[2] = 1;
    }
    if (!dir) Log("parked cops: %6.1f s  cop %d spawns at (%.1f, %.1f, %.1f)", saferesp::Secs(), sl.comp, v[0], v[1], v[2]);
    if (!dir) saferesp::NoteSrc(sl.comp, "parked spawn", v[0], v[2]);
    return PushVec(L, v[0], v[1], v[2]);
}
int Hook_Pos(lua_State* L) { return VecHook(L, false, g_bPos.original); }
int Hook_Dir(lua_State* L) { return VecHook(L, true, g_bDir.original); }

}  // namespace parked

// At launch (ApplyAICount, the cop count written): the event's own values back on every cop entry, then the last
// `parked` entries get placeholder spawn triggers (16.18: no more than the route's spots from the start line).
void ParkedCopsAtLaunch(uint32_t eventId, uintptr_t copListField, int cops, int racers, int parked) {
    using namespace parked;
    memset(g_slot, 0, sizeof g_slot);
    g_n = 0;
    g_parkedAtLaunch = 0;
    g_bindDone = false;
    g_vS = -1e9f; g_vT = 0; g_v = 40.f;
    g_racers = racers;
    g_cops = cops;
    uintptr_t arr = 0;
    uint32_t cnt = 0, es = 0;
    if (!SafeRead(copListField, &arr, 8) || !SafeRead(copListField + 8, &cnt, 4) || !SafeRead(copListField + 12, &es, 4) || !arr || es != 8)
        return;
    uintptr_t od[kHpCopsMax] = {};
    int n = cops < kHpCopsMax ? cops : kHpCopsMax;
    for (int k = 0; k < n; ++k) {
        uintptr_t p = 0;
        if (!SafeRead(arr + 8 * (uintptr_t)k, &p, 8) || !Instance(p, kHashOpponentData, nullptr)) { n = k; break; }
        od[k] = p + 0x30;
        if (OdBackup* b = Backup(od[k])) {  // the event's own values (percentage joins etc.)
            WriteMem((void*)(od[k] + 4), &b->pct, 4);
            WriteMem((void*)(od[k] + 8), &b->trig, 4);
            WriteMem((void*)(od[k] + 0x18), &b->act, 1);
            WriteMem((void*)(od[k] + 0x19), &b->intro, 1);
        }
    }
    if (parked <= 0) return;
    if (!g_hooked) {
        Log("parked cops: %d asked, but the trigger natives are not hooked - none parked", parked);
        return;
    }
    if (parked > kMax) parked = kMax;
    if (parked > n) parked = n;
    float len = 0;
    LONG key = RouteKey((LONG)eventId);
    int k = key >= 0 ? LaunchSpotCount(key, &len) : -1;
    if (k < parked) {
        char spots[32];
        _snprintf(spots, sizeof spots, "%d spot(s)", k);
        spots[sizeof spots - 1] = 0;
        Log("parked cops: %d parked asked, route %ld has %s from the start line - %d parked, %d start behind the racers", parked,
            (long)key, k < 0 ? "no race line / no points" : spots, k < 0 ? 0 : k, cops - (k < 0 ? 0 : k));
        parked = k < 0 ? 0 : k;
    }
    int done = 0;
    for (int i = 0; i < n; ++i) {
        int j = i - (n - parked);
        if (j < 0) continue;
        float zero = 0.f;
        uint32_t trig = kIdBase + (uint32_t)j;
        WriteMem((void*)(od[i] + 4), &zero, 4);
        WriteMem((void*)(od[i] + 8), &trig, 4);
        SetFlags(od[i], 1);  // HasToActivateOnPlayer, DoIntroCutScene: the "new unit" intro, as most career trigger cops
        g_slot[j].od = od[i];
        g_slot[j].comp = 1 + racers + i;  // corrected at the first poll (GetMidRaceJoinTrigger)
        g_slot[j].pollS = g_pollFast ? 1.f : 15.f;
        ++done;
    }
    g_n = done;
    g_parkedAtLaunch = done;
    if (done)
        Log("parked cops: %d of %d cops wait along route %ld (the last %d cop entries); spots are chosen when the race starts",
            done, cops, (long)key, done);
}

// Event start (StopTraffic): parked cops get their intro flags back (a fallback in the last run cleared them).
void ParkedCopsEventStart() {
    using namespace parked;
    g_gameThread = GetCurrentThreadId();
    for (int j = 0; j < g_n; ++j) SetFlags(g_slot[j].od, 1);
}

// The deploy task (Primitive_AI.UpdateDeployAI) waits 15 s between its checks: at racing speed a player covers a
// kilometre in that time. In Single Race Hot Pursuit the constant is set to 1 s in the loaded prototype; every other event
// gets 15 s back. 64-bit Lua 5.1: TValue 16 bytes (value, tt +8); LClosure isC +0x0A, p +0x20; Proto k +0x10, code +0x18,
// sizek +0x4C, sizecode +0x50 (checked against luaU_dump 0xC7A690 and lua_dump 0xC68B10).
void DeployPollPatch(lua_State* L, bool fast) {
    static int lastState = -1;
    static uintptr_t lastK;
    if (!parked::lua_getfield_ || !parked::g_hooked) return;
    int top = lua_gettop_(L);
    parked::lua_getfield_(L, -10002 /* LUA_GLOBALSINDEX */, "Primitive_AI");
    const char* why = nullptr;
    uintptr_t kv = 0;
    if (lua_type_(L, -1) != 5) why = "no Primitive_AI table";
    else {
        parked::lua_getfield_(L, -1, "UpdateDeployAI");
        uintptr_t cl = 0, pr = 0, k = 0, code = 0;
        int32_t tt = 0, sizek = 0, sizecode = 0;
        uint8_t isC = 1;
        uint8_t* tv = Top(L) - 16;
        if (!SafeRead((uintptr_t)tv + 8, &tt, 4) || tt != 6 || !SafeRead((uintptr_t)tv, &cl, 8) || !cl || !SafeRead(cl + 0x0A, &isC, 1) || isC)
            why = "UpdateDeployAI is not a Lua function";
        else if (!SafeRead(cl + 0x20, &pr, 8) || !pr || !SafeRead(pr + 0x10, &k, 8) || !SafeRead(pr + 0x18, &code, 8) ||
                 !SafeRead(pr + 0x4C, &sizek, 4) || !SafeRead(pr + 0x50, &sizecode, 4) || !k || !code || sizek < 1 || sizek > 512 ||
                 sizecode < 3 || sizecode > 4096)
            why = "no prototype";
        else {
            uint32_t* ins = (uint32_t*)malloc(4 * (size_t)sizecode);
            int found = 0, kidx = -1;
            if (ins && SafeRead(code, ins, 4 * (size_t)sizecode)) {
                for (int i = 0; i + 2 < sizecode; ++i) {
                    uint32_t a = ins[i], b = ins[i + 1], c = ins[i + 2];
                    // LOADK 4 Kx (0.0); LOADK 5 Ky (15.0 / 1.0); RETURN 4 3
                    if ((a & 0x3F) != 1 || ((a >> 6) & 0xFF) != 4 || (b & 0x3F) != 1 || ((b >> 6) & 0xFF) != 5 || (c & 0x3F) != 30 ||
                        ((c >> 6) & 0xFF) != 4 || ((c >> 23) & 0x1FF) != 3)
                        continue;
                    int k0 = (int)(a >> 14), k1 = (int)(b >> 14);
                    double v0 = -1, v1 = -1;
                    int32_t t0 = 0, t1 = 0;
                    if (k0 >= sizek || k1 >= sizek || !SafeRead(k + 16 * (uintptr_t)k0, &v0, 8) || !SafeRead(k + 16 * (uintptr_t)k0 + 8, &t0, 4) ||
                        !SafeRead(k + 16 * (uintptr_t)k1, &v1, 8) || !SafeRead(k + 16 * (uintptr_t)k1 + 8, &t1, 4))
                        continue;
                    if (t0 != LUA_TNUMBER || v0 != 0.0 || t1 != LUA_TNUMBER) continue;
                    if (v1 != 15.0 && !(v1 == 1.0 && k + 16 * (uintptr_t)k1 == lastK)) continue;
                    ++found;
                    kidx = k1;
                }
            }
            free(ins);
            if (found != 1) why = found ? "the wait is found more than once" : "the 15 s wait was not found";
            else kv = k + 16 * (uintptr_t)kidx;
        }
    }
    lua_settop_(L, top);
    if (!kv) {
        if (lastState != (int)fast) Log("parked cops: deploy check interval not changed (%s)", why);
        lastState = (int)fast;
        parked::g_pollFast = false;
        return;
    }
    double want = fast ? 1.0 : 15.0, have = 0;
    SafeRead(kv, &have, 8);
    if (have != want) WriteMem((void*)kv, &want, 8);
    lastK = kv;
    parked::g_pollFast = fast;
    if (lastState != (int)fast) Log("parked cops: deploy check interval %s", fast ? "1 s (Single Race Hot Pursuit)" : "15 s (the game's own)");
    lastState = (int)fast;
}

void InstallParkedCops() {
    using namespace parked;
    InitializeCriticalSection(&g_routeLock);
    // ini key (added when missing)
    wchar_t t[16];
    if (!GetPrivateProfileStringW(L"HotPursuit", L"CopRespawnPosition", L"", t, 16, g_iniPath))
        WritePrivateProfileStringW(L"HotPursuit", L"CopRespawnPosition", L"Behind", g_iniPath);
    g_stateOk = CheckBytes(kRvaDtfAt, kDtf, sizeof kDtf) && CheckBytes(kRvaRaceDistAt, kRaceDist, sizeof kRaceDist) &&
                CheckBytes(kRvaActiveAt, kActive, sizeof kActive) && CheckBytes(kRvaActiveGetAt, kActiveGet, sizeof kActiveGet) &&
                CheckBytes(kRvaCopObjAt, kCopObj, sizeof kCopObj) && CheckBytes(kRvaWreckedAt, kWrecked, sizeof kWrecked);
    Log("route knowledge: race state %s; race lines from scripts\\routes\\route<n>.csv (learned) / route<n>_est.csv",
        g_stateOk ? "readable (distance to finish, race distance, active / wrecked)" : "NOT readable (game code differs) - no route learning, parked cops or cops behind");
    if (!g_stateOk) return;
    CreateThread(nullptr, 0, RouteSaveThread, nullptr, 0, nullptr);
    bool api = CheckBytes(kCreateTable.rva, kCreateTable.bytes, 8) && CheckBytes(kSetTable.rva, kSetTable.bytes, 8) &&
               CheckBytes(kGetField.rva, kGetField.bytes, 8);
    if (api) {
        lua_createtable_ = (Fn_createtable)(g_base + kCreateTable.rva);
        lua_settable_ = (Fn_settable)(g_base + kSetTable.rva);
        lua_getfield_ = (Fn_getfield)(g_base + kGetField.rva);
    }
    bool ok = api && CheckBinding(g_bDist) && CheckBinding(g_bFirst) && CheckBinding(g_bPos) && CheckBinding(g_bDir) &&
              CheckBinding(kMidRaceJoinTrigger);
    ok = ok && Install(g_bDist, kSlotDist) && Install(g_bFirst, kSlotFirst) && Install(g_bPos, kSlotPos) && Install(g_bDir, kSlotDir);
    g_hooked = ok;
    Log("parked cops: %s (GetTriggerDistanceFromPlayer, GetFirstTriggerIndex, GetTriggerPosition, GetTriggerDirection; "
        "points per route from scripts\\routes\\route<n>_cops.csv; ini [HotPursuit] ParkedCops)",
        ok ? "trigger natives hooked" : "NOT hooked (game code differs from the analysed build) - parked cops off");
}
