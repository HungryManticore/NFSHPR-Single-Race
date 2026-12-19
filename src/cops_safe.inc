// ===================================================================== safe cop respawn + stuck-cop watchdog (v55)
// Port of the HP2010 helper's 16.9 / 16.11 fix (claude/hp2010-safe-respawn.md). Single Race racer Hot Pursuit only.
//
// 1. Safe wreck respawn. A wrecked cop comes back through 0x24A4B0 (per-cop respawn placement): it takes a point
//    ~250 m ahead of the race leader on the race line, adds a sideways offset and places the cop with the teleport
//    0x31A5C0 (world+0x31240, competitor, &pos, &dir, speed, byte, int) at 0x24A84E, followed by `mov al,1`. Nothing
//    checks the point against the map, so cops appeared on guard rails and inside tunnel walls. On a 0 result the
//    callers (0x249C71, 0x24A24B) leave the respawn phase as it is and call 0x24A4B0 again on the next update.
//    v55: that call goes to SafeRespawnPlace (through trampoline slot 52) and the `mov al,1` becomes two NOPs, so
//    0x24A4B0 returns SafeRespawnPlace's result. The spot is checked against the map collision
//    (SEACREST\TRK_UNIT*_GR.BNDL PolygonSoupLists, coll.h - the HP2010 check, verified identical on 8000 spots):
//    ground within 3 m of the race line height, not water, ground under all 9 footprint samples of a 4.8 x 2.0 m
//    car, no wall / rail / object overlapping the car or closer than 0.3 m in the band 0.25-2 m above the ground
//    (kerbs don't count; a roof overhead is allowed). If it fails, sideways shifts of +-0.75 ... +-3 m are tried
//    (keeping the game's height above the ground); if none is clear the placement is refused and retried at most
//    4 times a second, by when the spot ahead of the leader has moved on. After [HotPursuit] SafeCopRespawnMaxWait
//    seconds (default 20) the cop is placed where the game wanted.
// 2. Stuck-cop watchdog. Cops are also moved with no teleport by the off-screen AI simulation and become real cars
//    again wherever it left them (in HP2010 one landed in a tunnel wall and stayed there). Each cop has a behaviour
//    object (built by 0x25D3E0 at mgr+0xB90+8*i: class A vtable 0xE170E0, size 0x140, or class B vtable 0xE17180,
//    size 0x108, chosen by competitor+0x880); its per-frame update is slot +0x10 (A: 0x248810, B: 0x249B70; this
//    only). Both slots are wrapped: after the game's update, 4 times a second per cop, a cop within 500 m of the
//    player that has moved less than 2 m in 3 s, is not wrecked, busted or waiting to respawn, and whose spot fails
//    the check with a minimum clearance of 0 (overlapping, off the edge, no ground, water - merely touching a wall
//    doesn't count) is put at the nearest spot that passes the normal check (sideways up to +-6 m, then up to
//    +-30 m along the road), y = ground + 0.5, facing the road direction signed by the player's heading, speed 0,
//    through the same teleport (as the TeleportVehicle native does). 10 s cooldown, at most 10 per cop and event.
//    [HotPursuit] StuckCopWatchdog=0 turns this part off.
// Object layout used (all checked against the code at start-up):
//   cop behaviour object: +0x08 world (= [base+0x1279218]), +0x18 competitor, +0xF0 wrecked, +0xF1 busted.
//   world: +0x6C04 local player; competitor i at +0x1170 + i*0xB50: +0x934 vehicle index (-1 = none),
//          +0x9A1 in use, +0x9A2 cop; +0x239F8 -> respawn flags, bit 2 of byte +0xAA4+i = respawn pending;
//          +0x31240 = the teleport's object.
//   vehicle position (as GetVehiclePosition 0x296BB0): M = [[base+0x129C4C8]+8], entity = [base+0x1288A80 +
//          8*([M+0x3108] + vehicle)], transform = entity->vfunc[+0x20](), position at +0x30.
// Collision: an index of every unit's bounds (only each PolygonSoupList's 0x20-byte header is inflated) is built at
// the first Single Race Hot Pursuit; the units around a spot are read and decompressed when needed (12 cached).
// Everything runs on the game thread (inside the game's own cop update / respawn calls).
#include "coll.h"
#define Z_SOLO
#include "zlib/zlib.h"

// v56 (parked_cops.inc): race state and the race line
namespace parked {
extern bool g_stateOk;
uintptr_t World();
int PlayerIndex(uintptr_t W);
float RaceDistance(uintptr_t W);
float Dtf(uintptr_t W, int c);
bool CompActive(uintptr_t W, int c);
bool CopDown(uintptr_t W, int c);
bool RouteAt(float s, float rd, float p[3], float t[2]);
bool LineLocate(float x, float y, float z, float rd, float hint, float& s, float& tx, float& tz);  // v58
void RouteTick();
}

namespace saferesp {

const uintptr_t kRvaRespawnPlaceCall = 0x24A84E, kRvaTeleport = 0x31A5C0;
const uint8_t kRespawnPlaceCall[] = {0xE8, 0x6D, 0xFD, 0x0C, 0x00, 0xB0, 0x01, 0xEB, 0x02, 0x32, 0xC0};
const uint8_t kTeleportRelay[] = {0xE9, 0xAB, 0xE0, 0xB4, 0x02};              // jmp 0x2E68670
const uintptr_t kRvaRespawnSysAt = 0x24A790;                                   // mov rcx,[rdi+8]; mov edx,[rdi+18h]; add rcx,31240h
const uint8_t kRespawnSys[] = {0x48, 0x8B, 0x4F, 0x08, 0x8B, 0x57, 0x18, 0x48, 0x81, 0xC1, 0x40, 0x12, 0x03, 0x00};
const uintptr_t kRvaIsCopAt = 0x244630;                                        // competitor +0x9A1 in use, +0x9A2 cop
const uint8_t kIsCop[] = {0x48, 0x63, 0xC2, 0x48, 0x69, 0xD0, 0x50, 0x0B, 0x00, 0x00, 0x80, 0xBC, 0x0A, 0xA1, 0x09, 0x00,
                          0x00, 0x00, 0x74, 0x09, 0x0F, 0xB6, 0x84, 0x0A, 0xA2, 0x09, 0x00, 0x00};
const uintptr_t kRvaVehOfCompAt = 0x244CD0;                                    // competitor +0x934 vehicle index
const uint8_t kVehOfComp[] = {0x45, 0x33, 0xC9, 0x48, 0x8D, 0x81, 0x34, 0x09, 0x00, 0x00};
const uintptr_t kRvaPlayerIdxAt = 0x248566;                                    // mov rax,[rcx+8]; ...; mov edx,[rax+6C04h]
const uint8_t kPlayerIdx[] = {0x48, 0x8B, 0x41, 0x08, 0x48, 0x8B, 0xD9, 0x8B, 0x90, 0x04, 0x6C, 0x00, 0x00};
const uintptr_t kRvaPendingAt = 0x25A780;                                      // respawn pending: bit 2 of [m+0xAA4+i]
const uint8_t kPending[] = {0x48, 0x63, 0xC2, 0x0F, 0xB6, 0x84, 0x08, 0xA4, 0x0A, 0x00, 0x00, 0xC0, 0xE8, 0x02, 0x24, 0x01, 0xC3};
const uintptr_t kRvaEntityLookup = 0x1F4FB0;                                   // entity table [0x1288A80], base [M+0x3108]
const uint8_t kEntityLookup[] = {0x48, 0x8B, 0x41, 0x08, 0x48, 0x8D, 0x0D, 0xC5, 0x3A, 0x09, 0x01, 0x8B, 0x80, 0x08,
                                 0x31, 0x00, 0x00, 0x03, 0xC2, 0x48, 0x98, 0x48, 0x8B, 0x04, 0xC1, 0xC3};
const uintptr_t kRvaVehPosAt = 0x296BEF;                                       // GetVehiclePosition: mgr global, vfunc +0x20, +0x30
const uint8_t kVehPos[] = {0x48, 0x8B, 0x0D, 0xD2, 0x58, 0x00, 0x01, 0x8B, 0xD0, 0xE8, 0xB3, 0xE3, 0xF5, 0xFF, 0x48, 0x8B,
                           0xC8, 0x48, 0x8B, 0x10, 0xFF, 0x52, 0x20, 0x33, 0xD2, 0x48, 0x8B, 0xCF, 0x0F, 0x10, 0x70, 0x30};
const uintptr_t kRvaVehicleMgr = 0x129C4C8, kRvaEntityTable = 0x1288A80;
const uintptr_t kRvaCopVtableA = 0xE170E0, kRvaCopUpdateA = 0x248810, kRvaCopVtableB = 0xE17180, kRvaCopUpdateB = 0x249B70;
const uint8_t kCopUpdateA[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x80, 0xB9, 0xF1, 0x00, 0x00, 0x00, 0x00};
const uint8_t kCopUpdateB[] = {0x40, 0x53, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0x49, 0x08,
                               0x80, 0xBB, 0xF1, 0x00, 0x00, 0x00, 0x00};
const int kRespawnStubSlot = 52;  // trampoline slot of the respawn call's stub (free before v55: 39, 52-55, 59+)

const uint32_t kOffComp = 0x1170, kCompSize = 0xB50, kOffVehIdx = 0x934, kOffInUse = 0x9A1, kOffCop = 0x9A2;
const uint32_t kOffPlayer = 0x6C04, kOffRespawnFlags = 0x239F8, kOffPendingFlags = 0xAA4, kOffTeleportSys = 0x31240;

typedef uint8_t (*Fn_Teleport)(uintptr_t sys, int comp, float* pos, float* dir, float speed, uint8_t b, int c);
typedef uint64_t (*Fn_CopUpdate)(uintptr_t self);
typedef const float* (*Fn_Transform)(uintptr_t entity);

bool g_on;                    // this event: safe respawn on
bool g_watchdog;              // this event: watchdog on
bool g_patched, g_wdHooked, g_vehOk;
DWORD g_maxWaitMs = 20000;
Fn_CopUpdate g_origUpdate[2];

// ---------------------------------------------------------------- collision index / cache
struct UnitInfo { wchar_t path[MAX_PATH]; float mn[2], mx[2]; };
UnitInfo* g_units;
int g_unitCount;
bool g_indexTried, g_indexOk;

struct CachedUnit { int unit; uint8_t* psl; size_t n; DWORD used; };
const int kCacheMax = 12;
CachedUnit g_cache[kCacheMax];
coll::World g_world;
bool g_worldOk;
int g_worldUnits[64], g_worldUnitCount;

struct CopWait { DWORD first, last; int tries; char why[64]; };
CopWait g_wait[8];

uint32_t Rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

void* ZAlloc(void*, unsigned items, unsigned size) { return calloc(items, size); }
void ZFree(void*, void* p) { free(p); }

// Reads the PolygonSoupList (type 0x60) of a TRK_UNIT bundle; headerOnly = inflate just the first 0x20 bytes.
bool ReadPsl(const wchar_t* path, bool headerOnly, uint8_t** out, size_t* outN) {
    *out = nullptr;
    *outN = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    auto readAt = [&](uint64_t off, void* dst, DWORD n) {
        LARGE_INTEGER li;
        li.QuadPart = (LONGLONG)off;
        DWORD got = 0;
        return SetFilePointerEx(f, li, nullptr, FILE_BEGIN) && ReadFile(f, dst, n, &got, nullptr) && got == n;
    };
    bool ok = false;
    uint8_t h[0x30];
    uint8_t* ents = nullptr;
    uint8_t* raw = nullptr;
    if (readAt(0, h, sizeof h) && !memcmp(h, "bnd2", 4)) {
        uint32_t cnt = Rd32(h + 0x10), eoff = Rd32(h + 0x14), blk0 = Rd32(h + 0x18), flags = Rd32(h + 0x28);
        if (cnt && cnt < 100000 && (ents = (uint8_t*)malloc((size_t)cnt * 0x50)) && readAt(eoff, ents, cnt * 0x50)) {
            for (uint32_t i = 0; i < cnt; ++i) {
                const uint8_t* e = ents + (size_t)i * 0x50;
                if (Rd32(e + 0x44) != 0x60) continue;
                uint32_t usz = Rd32(e + 0x10) & 0x0FFFFFFF, dsz = Rd32(e + 0x20) & 0x0FFFFFFF, off = Rd32(e + 0x30);
                if (!usz || usz > (64u << 20)) break;
                bool z = (flags & 1) != 0;
                uint32_t want = headerOnly ? (usz < 0x20 ? usz : 0x20) : usz;
                uint32_t readN = z ? (headerOnly ? (dsz < 4096 ? dsz : 4096) : dsz) : want;
                if (!(raw = (uint8_t*)malloc(readN ? readN : 1)) || !readAt((uint64_t)blk0 + off, raw, readN)) break;
                if (!z) { *out = raw; raw = nullptr; *outN = want; ok = true; break; }
                uint8_t* dst = (uint8_t*)malloc(want);
                if (!dst) break;
                z_stream zs;
                memset(&zs, 0, sizeof zs);
                zs.zalloc = ZAlloc;
                zs.zfree = ZFree;
                if (inflateInit(&zs) != Z_OK) { free(dst); break; }
                zs.next_in = raw;
                zs.avail_in = readN;
                zs.next_out = dst;
                zs.avail_out = want;
                int r = inflate(&zs, headerOnly ? Z_SYNC_FLUSH : Z_FINISH);
                inflateEnd(&zs);
                if (zs.avail_out == 0 || r == Z_STREAM_END) { *out = dst; *outN = want - zs.avail_out; ok = true; }
                else free(dst);
                break;
            }
        }
    }
    free(ents);
    free(raw);
    CloseHandle(f);
    return ok;
}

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
        Log("safe cop respawn: no SEACREST\\TRK_UNIT*_GR.BNDL found - spots are not checked");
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
    g_indexOk = g_unitCount > 0;
    Log("safe cop respawn: collision index of %d map units (%d unreadable) built in %lu ms", g_unitCount, bad,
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
                Log("safe cop respawn: cannot read %ls", g_units[i].path);
                continue;
            }
            CachedUnit* slot = nullptr;
            for (auto& e : g_cache) if (!e.psl) { slot = &e; break; }
            if (!slot) {  // evict the least recently used unit not needed now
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
        if (!g_world.addPsl(c->psl, c->n)) Log("safe cop respawn: collision of %ls not understood", g_units[i].path);
    }
    if (!g_world.buildGrid()) return false;
    memcpy(g_worldUnits, need, sizeof(int) * nn);
    g_worldUnitCount = nn;
    g_worldOk = true;
    DWORD ms = GetTickCount() - t0;
    if (ms > 30) Log("safe cop respawn: collision for %d map unit(s) (%d read) ready in %lu ms", nn, loaded, (unsigned long)ms);
    return true;
}

// v56 (HP2010 16.12): another competitor's car within 8 m of (x, z) and 4 m in height - two respawning cops were
// placed on the same race line point 4 s apart, one on top of the other. The competitor being placed is not counted.
int g_occSelf = -1;
bool Occupied(float x, float y, float z, int& who);

// Checks the car at (x, y, z) facing (dx, dz). gy = the ground height used.
bool SpotClear(float x, float y, float z, float dx, float dz, float& gy, char* why, size_t whyN, float minClear = 0.3f) {
    int who;
    if (g_occSelf >= 0 && Occupied(x, y, z, who)) { _snprintf(why, whyN, "another car there (competitor %d)", who); why[whyN - 1] = 0; return false; }
    coll::Check c = coll::CheckSpot(g_world, x, y, z, dx, dz);
    gy = c.gy;
    if (!c.ground) { _snprintf(why, whyN, "no ground"); why[whyN - 1] = 0; return false; }
    if (coll::Absf(c.gy - y) > 3.f) { _snprintf(why, whyN, "no ground near the race line height"); why[whyN - 1] = 0; return false; }
    if ((c.surf & 0xFF) == 0x30) { _snprintf(why, whyN, "water"); why[whyN - 1] = 0; return false; }
    if (c.fpGround < c.fpSamples) { _snprintf(why, whyN, "edge / drop under the car"); why[whyN - 1] = 0; return false; }
    if (c.clearance <= 0.f) { _snprintf(why, whyN, "overlaps a wall / rail / object"); why[whyN - 1] = 0; return false; }
    if (c.clearance < minClear) {
        _snprintf(why, whyN, "%.2f m from a wall / rail / object", c.clearance);
        why[whyN - 1] = 0;
        return false;
    }
    return true;
}

bool Finite(float v) { return v == v && v < 1e30f && v > -1e30f; }

bool g_respawnBehind = true;  // v56: [HotPursuit] CopRespawnPosition=Behind|Ahead

// v58: the last placement of each cop the helper knows of (for the tracker's ONCOMING line)
struct Src { const char* what; DWORD t; float x, z; };
Src g_src[8];
bool g_trackOn = true;      // [Log] CopTracker
bool g_calLogged;           // the player's matrix rows against his movement, once per event
void NoteSrc(int c, const char* what, float x, float z) {
    if (c < 0 || c >= 8) return;
    g_src[c].what = what; g_src[c].t = GetTickCount(); g_src[c].x = x; g_src[c].z = z;
}


}  // namespace saferesp

// The respawn placement's teleport call (0x24A84E). Returns 1 = placed, 0 = refused (the game asks again).
uint8_t SafeRespawnPlace(uintptr_t sys, int comp, float* pos, float* dir, float speed, uint8_t b, int c) {
    using namespace saferesp;
    Fn_Teleport tp = (Fn_Teleport)(g_base + kRvaTeleport);
    const char* srcWhat = "wreck respawn at the game's spot";
    auto place = [&]() -> uint8_t {
        tp(sys, comp, pos, dir, speed, b, c);
        NoteSrc(comp, srcWhat, pos[0], pos[2]);  // v58
        if (comp >= 0 && comp < 8) g_wait[comp].first = 0, g_wait[comp].tries = 0;
        return 1;
    };
    if (!g_on || !g_indexOk || !pos || !dir || comp < 0 || comp >= 8) return place();
    float x = pos[0], y = pos[1], z = pos[2];
    float dx = dir[0], dz = dir[2], L = coll::Sqrtf(dx * dx + dz * dz);
    if (!(L > 1e-4f) || !Finite(x) || !Finite(y) || !Finite(z)) return place();
    dx /= L;
    dz /= L;
    {   // while waiting, check at most 4 times a second (the game asks on every update)
        CopWait& w = g_wait[comp];
        DWORD now = GetTickCount();
        if (w.first && now - w.first < g_maxWaitMs && now - w.last < 250) return 0;
        w.last = now;
    }
    g_occSelf = comp;
    struct OccReset { ~OccReset() { g_occSelf = -1; } } occReset;
    // v56 (HP2010 16.12, the U-turn fix): [HotPursuit] CopRespawnPosition=Behind (default): the cop comes back on the race
    // line 150-350 m BEHIND the player, facing the race, instead of ahead of the leader (a cop ahead turns round and drives
    // at the player head-on). The race line is the learned / estimated one (parked_cops.inc); without it, or without a
    // clear spot there, the game's own spot ahead is used.
    if (g_respawnBehind && parked::g_stateOk) {
        uintptr_t W = parked::World();
        int player = parked::PlayerIndex(W);
        float rd = parked::RaceDistance(W), dtf = player >= 0 ? parked::Dtf(W, player) : -1;
        if (rd > 0 && dtf >= 0 && dtf < rd) {
            float sp = rd - dtf;
            static const float kBack[] = {200.f, 250.f, 150.f, 300.f, 350.f};
            static const float kSide[] = {0.f, 0.75f, -0.75f, 1.5f, -1.5f, 2.25f, -2.25f, 3.f, -3.f};
            char why[64];
            for (float back : kBack) {
                float q[3], t[2], gy;
                if (sp - back < 30.f || !parked::RouteAt(sp - back, rd, q, t)) continue;
                if (!WorldFor(q[0] - 40, q[2] - 40, q[0] + 40, q[2] + 40)) continue;
                for (float sh : kSide) {
                    float bx = q[0] + t[1] * sh, bz = q[2] - t[0] * sh;
                    if (!SpotClear(bx, q[1], bz, t[0], t[1], gy, why, sizeof why)) continue;
                    pos[0] = bx; pos[1] = gy + 0.5f; pos[2] = bz;
                    dir[0] = t[0]; dir[1] = 0.f; dir[2] = t[1];
                    srcWhat = "wreck respawn behind the player";
                    Log("cops: cop %d respawns %.0f m behind the player on the race line at (%.0f, %.0f, %.0f)%s", comp, back,
                        pos[0], pos[1], pos[2], g_wait[comp].first ? " (after waiting)" : "");
                    return place();
                }
            }
            static DWORD lastLog;
            if (GetTickCount() - lastLog > 5000) {
                lastLog = GetTickCount();
                Log("cops: cop %d: no clear spot 150-350 m behind the player on the known race line - the game's spot ahead is used", comp);
            }
        }
    }
    if (!WorldFor(x - 40, z - 40, x + 40, z + 40)) {
        Log("cops: cop %d respawn at (%.0f, %.0f, %.0f): no collision data there - placed unchecked", comp, x, y, z);
        return place();
    }
    // the spot, then sideways shifts (right = (dz, -dx))
    static const float kShift[] = {0.f, 0.75f, -0.75f, 1.5f, -1.5f, 2.25f, -2.25f, 3.f, -3.f};
    char why0[64] = "", why[64];
    float gy0 = y, gy;
    bool first = true;
    for (float s : kShift) {
        float sx = x + dz * s, sz = z - dx * s;
        if (SpotClear(sx, y, sz, dx, dz, gy, why, sizeof why)) {
            if (!first) {
                pos[0] = sx;
                pos[2] = sz;
                pos[1] = gy + (y - gy0);  // keep the game's height above the ground
            }
            CopWait& w = g_wait[comp];
            if (w.first)
                Log("cops: cop %d respawn placed after %.1f s of waiting (%d refusals; first refused: %s)", comp,
                    (GetTickCount() - w.first) / 1000.f, w.tries, w.why);
            if (s != 0.f)
                Log("cops: cop %d respawn spot (%.0f, %.0f, %.0f): %s - moved %.2f m sideways to a clear spot", comp, x, y, z, why0, s);
            else if (!w.first)
                Log("cops: cop %d respawn spot (%.0f, %.0f, %.0f) checked: clear", comp, x, y, z);
            return place();
        }
        if (first) {
            strcpy(why0, why);
            gy0 = coll::Absf(gy - y) <= 3.f ? gy : y;
            first = false;
        }
    }
    // nothing clear: refuse (the game tries again on its next update), up to the time limit
    CopWait& w = g_wait[comp];
    DWORD now = GetTickCount();
    if (!w.first) {
        w.first = now ? now : 1;
        w.tries = 0;
        Log("cops: cop %d respawn spot (%.0f, %.0f, %.0f) refused: %s; no clear spot within 3 m sideways - waiting for a "
            "better one (up to %lu s)", comp, x, y, z, why0, (unsigned long)(g_maxWaitMs / 1000));
    }
    if (!w.tries) { _snprintf(w.why, sizeof w.why, "%s", why0); w.why[sizeof w.why - 1] = 0; }
    ++w.tries;
    if (now - w.first >= g_maxWaitMs) {
        Log("cops: cop %d respawn placed anyway after %.1f s (%d refusals) at (%.0f, %.0f, %.0f): %s", comp,
            (now - w.first) / 1000.f, w.tries, x, y, z, why0);
        return place();
    }
    return 0;
}

// ---------------------------------------------------------------- stuck-cop watchdog
namespace saferesp {

struct Watch {
    DWORD lastSample, stillSince, cooldownUntil;
    float sx, sy, sz;
    int fixes;
    bool gaveUpLogged;
    bool placed;            // re-placed by the watchdog at (px, pz) facing (phx, phz)
    float px, pz, phx, phz;
    // v58 cop tracker: last sample, moves by the game, oncoming cops
    float x, y, z;
    bool have;
    DWORD lastJumpLog, follUntil, lastOncoming;
    float fx, fz;
    // v60 ping-pong fix: last sample (kept whatever CopTracker is), where the last jump of over 60 m came from, how
    // many jumps in a row went back to the spot before
    float qx, qy, qz, jfx, jfz, jtx, jtz;
    bool qHave;
    DWORD jt;
    int pp;
    // v60 10 s summary: path driven (jumps left out) and the last state seen
    float path, lastDp;
    DWORD lastSeen;
    uint8_t state;  // 0 not seen, 1 chasing, 2 wrecked / busted / respawn pending
};
Watch g_watch[8];
float g_plx, g_ply, g_plz, g_phx, g_phz = 1;  // player position sample / heading (unit, xz)
float g_pl0x, g_pl0z;                          // the player's first position in this event
bool g_plHave, g_pl0Have, g_started;
DWORD g_plt;
int g_wdEvent = -1;
DWORD g_eventT0;

// The transform (4 rows of 4 floats; the position is row 3) of vehicle veh (as GetVehiclePosition).
bool VehicleXf(int veh, float* out16) {
    if (!g_vehOk || veh < 0 || veh >= 256) return false;
    uintptr_t G = 0, M = 0, ent = 0, vt = 0, fn = 0;
    int32_t baseIdx = 0;
    if (!SafeRead(g_base + kRvaVehicleMgr, &G, 8) || !G || !SafeRead(G + 8, &M, 8) || !M ||
        !SafeRead(M + 0x3108, &baseIdx, 4) || baseIdx < 0 || baseIdx > 0x100000 ||
        !SafeRead(g_base + kRvaEntityTable + 8 * ((uintptr_t)baseIdx + veh), &ent, 8) || !ent ||
        !SafeRead(ent, &vt, 8) || !vt || !SafeRead(vt + 0x20, &fn, 8) || fn < g_base || fn >= g_base + 0x1C000000)
        return false;
    const float* m = ((Fn_Transform)fn)(ent);
    if (!m || !SafeRead((uintptr_t)m, out16, 64) || !Finite(out16[12]) || !Finite(out16[13]) || !Finite(out16[14])) return false;
    return true;
}
bool VehiclePos(int veh, float* out) {
    float m[16];
    if (!VehicleXf(veh, m)) return false;
    out[0] = m[12]; out[1] = m[13]; out[2] = m[14];
    return true;
}
// v58: how the transform's first three rows line up with a horizontal direction (dx, dz): cos per row (0 if a row is
// vertical). Logged until the forward row is known for certain.
void RowsVs(int veh, float dx, float dz, float r[3]) {
    float m[16];
    r[0] = r[1] = r[2] = 0;
    if (!VehicleXf(veh, m)) return;
    for (int k = 0; k < 3; ++k) {
        float ax = m[4 * k], az = m[4 * k + 2], L = coll::Sqrtf(ax * ax + az * az);
        if (L > 0.2f) r[k] = (ax * dx + az * dz) / L;
    }
}

struct Comp { bool ok, cop; int veh; float x, y, z; };

bool ReadComp(uintptr_t world, int i, Comp& c) {
    memset(&c, 0, sizeof c);
    if (i < 0 || i >= 8) return false;
    uintptr_t p = world + kOffComp + (uintptr_t)i * kCompSize;
    uint8_t inUse = 0, cop = 0;
    int32_t veh = -1;
    if (!SafeRead(p + kOffInUse, &inUse, 1) || !inUse || !SafeRead(p + kOffCop, &cop, 1) || !SafeRead(p + kOffVehIdx, &veh, 4) ||
        veh < 0)
        return false;
    float pos[3];
    if (!VehiclePos(veh, pos)) return false;
    c.ok = true; c.cop = cop != 0; c.veh = veh; c.x = pos[0]; c.y = pos[1]; c.z = pos[2];
    return true;
}

float Secs() { return (GetTickCount() - g_eventT0) / 1000.f; }

bool Occupied(float x, float y, float z, int& who) {
    uintptr_t W = parked::World();
    if (!W || !parked::g_stateOk) return false;
    for (int c = 0; c < 8; ++c) {
        if (c == g_occSelf) continue;
        Comp k;
        if (!ReadComp(W, c, k) || !parked::CompActive(W, c) || (k.cop && parked::CopDown(W, c))) continue;
        float dx = k.x - x, dz = k.z - z;
        if (dx * dx + dz * dz < 8.f * 8.f && coll::Absf(k.y - y) < 4.f) { who = c; return true; }
    }
    return false;
}

// heading for the check / placement: the road direction at the spot, signed like the player's heading
void Heading(float x, float y, float z, float& hx, float& hz) {
    hx = g_phx;
    hz = g_phz;
    float dx = g_phx, dz = g_phz;
    if (coll::RoadDirection(g_world, x, y, z, dx, dz)) {
        float L = coll::Sqrtf(dx * dx + dz * dz);
        if (L > 1e-4f) { hx = dx / L; hz = dz / L; }
    }
}

// v58 cop tracker (the wrong-way cop investigation, claude/hpr-wrong-way-cops.md), 4 times a second per cop:
//  - a cop that moves more than 60 m between two samples (the game's own move of far cars; the helper's placements
//    reset the sample) is logged with where it landed on the race line relative to the player and how its transform
//    rows line up with the race direction; 1.5 s later the distance and direction it has driven since;
//  - a cop ahead of the player within 700 m driving against the race faster than 30 km/h is logged as ONCOMING (once
//    per cop per 15 s) with the last placement the helper knows of.
// Positions on the race line come from the estimated line (no seams). Off with [Log] CopTracker=0.
void Track(Watch& w, uintptr_t world, int comp, int player, const Comp& c, const Comp& P, float dp, DWORD now) {
    bool jumped = false, haveV = false;
    float jd = 0, vx = 0, vz = 0;
    if (w.have) {
        float dx = c.x - w.x, dy = c.y - w.y, dz = c.z - w.z;
        jd = coll::Sqrtf(dx * dx + dy * dy + dz * dz);
        jumped = jd > 60.f;
        if (!jumped) { vx = dx; vz = dz; haveV = true; }
    }
    float ox = w.x, oz = w.z;
    bool hadPrev = w.have;
    w.x = c.x; w.y = c.y; w.z = c.z;
    w.have = true;
    if (!g_started || Secs() < 20.f || dp > 1500.f) { if (jumped) w.follUntil = 0; return; }
    float rd = parked::RaceDistance(world);
    if (!(rd > 0)) return;
    float pd = parked::Dtf(world, player), hint = pd >= 0 ? rd - pd : -1.f;
    float ps = 0, ptx = 0, ptz = 1, cs = 0, ctx = 0, ctz = 1;
    bool pok = parked::LineLocate(P.x, P.y, P.z, rd, hint, ps, ptx, ptz);
    bool cok = parked::LineLocate(c.x, c.y, c.z, rd, pok ? ps : hint, cs, ctx, ctz);
    char where[64];
    if (pok && cok) _snprintf(where, sizeof where, "%.0f m %s the player on the race line", coll::Absf(cs - ps), cs >= ps ? "AHEAD of" : "behind");
    else _snprintf(where, sizeof where, "off the race line (%s)", cok ? "player off it" : "cop off it");
    where[sizeof where - 1] = 0;
    if (jumped) {
        if (now - w.lastJumpLog > 3000) {
            w.lastJumpLog = now;
            float r[3] = {0, 0, 0};
            if (cok) RowsVs(c.veh, ctx, ctz, r);
            Log("cops: %6.1f s  cop %d moved %.0f m by the game (from (%.0f, %.0f) to (%.1f, %.1f, %.1f)): %s, %.0f m from him; "
                "rows vs race %.2f %.2f %.2f", Secs(), comp, jd, hadPrev ? ox : 0.f, hadPrev ? oz : 0.f, c.x, c.y, c.z, where, dp,
                r[0], r[1], r[2]);
            w.follUntil = now + 1500;
            w.fx = c.x; w.fz = c.z;
        }
        NoteSrc(comp, "moved by the game", c.x, c.z);
        return;
    }
    if (w.follUntil && (int)(now - w.follUntil) >= 0) {
        w.follUntil = 0;
        float dx = c.x - w.fx, dz = c.z - w.fz, L = coll::Sqrtf(dx * dx + dz * dz);
        float cosr = cok && L > 1.f ? (dx * ctx + dz * ctz) / L : 0.f;
        Log("cops: %6.1f s  cop %d 1.5 s after the move: drove %.0f m, %s (cos %.2f); now %s, %.0f m from him", Secs(), comp, L,
            L < 3.f ? "standing" : cosr > 0.5f ? "WITH the race" : cosr < -0.5f ? "AGAINST the race" : "across the race", cosr,
            where, dp);
    }
    if (haveV && pok && cok && cs - ps > 20.f && dp < 700.f && now - w.lastOncoming > 15000) {
        float L = coll::Sqrtf(vx * vx + vz * vz);
        if (L > 2.1f && (vx * ctx + vz * ctz) / L < -0.7f) {  // over 30 km/h (4 samples a second), against the race
            w.lastOncoming = now;
            const Src& sr = g_src[comp];
            char last[128];
            if (sr.what) _snprintf(last, sizeof last, "%s %.1f s ago at (%.0f, %.0f)", sr.what, (now - sr.t) / 1000.f, sr.x, sr.z);
            else _snprintf(last, sizeof last, "none this event (its start position)");
            last[sizeof last - 1] = 0;
            float r[3];
            RowsVs(c.veh, ctx, ctz, r);
            Log("cops: %6.1f s  cop %d ONCOMING: %s, %.0f m from him, driving against the race at %.0f km/h; rows vs race %.2f "
                "%.2f %.2f; last placement: %s", Secs(), comp, where, dp, L * 14.4f, r[0], r[1], r[2], last);
        }
    }
}

// v60: the game sometimes moves a far cop back and forth between two spots hundreds of metres apart, twice a second,
// for 5-15 s (HP2010 16.20 log: cops 5 and 7, 500-1100 m from the player; NFSHPR 11:18: cop 7, 508 m). Every jump
// restarted the stuck timer, so the watchdog only freed it once the jumping stopped. After three jumps in a row that go
// back to the spot before (each within 2.5 s), the cop is re-placed 150-350 m behind the player on the race line, as a
// wreck respawn is (CopRespawnPosition=Behind). Counts towards the 10 fixes per cop and event; 10 s cooldown.
void PingPongFix(Watch& w, uintptr_t world, int comp, int player, const Comp& c, float dp, DWORD now) {
    float rd = parked::RaceDistance(world), dtf = parked::Dtf(world, player);
    if (rd > 0 && dtf >= 0 && dtf < rd) {
        float sp = rd - dtf;
        static const float kBack[] = {200.f, 250.f, 150.f, 300.f, 350.f};
        static const float kSide[] = {0.f, 0.75f, -0.75f, 1.5f, -1.5f, 2.25f, -2.25f, 3.f, -3.f};
        char why[64];
        g_occSelf = comp;
        struct OccReset { ~OccReset() { g_occSelf = -1; } } occReset;
        for (float back : kBack) {
            float q[3], t[2], gy;
            if (sp - back < 30.f || !parked::RouteAt(sp - back, rd, q, t)) continue;
            if (!WorldFor(q[0] - 40, q[2] - 40, q[0] + 40, q[2] + 40)) continue;
            for (float sh : kSide) {
                float bx = q[0] + t[1] * sh, bz = q[2] - t[0] * sh;
                if (!SpotClear(bx, q[1], bz, t[0], t[1], gy, why, sizeof why)) continue;
                alignas(16) float pos[4] = {bx, gy + 0.5f, bz, 1.f};
                alignas(16) float dir[4] = {t[0], 0.f, t[1], 0.f};
                Log("cops: %6.1f s  cop %d PING-PONG: moved back and forth %d times between (%.0f, %.0f) and (%.0f, %.0f), "
                    "%.0f m from the player - re-placed %.0f m behind the player on the race line at (%.0f, %.0f, %.0f)",
                    Secs(), comp, w.pp + 1, w.jtx, w.jtz, c.x, c.z, dp, back, pos[0], pos[1], pos[2]);
                ((Fn_Teleport)(g_base + kRvaTeleport))(world + kOffTeleportSys, comp, pos, dir, 0.f, 0, 0);
                ++w.fixes;
                NoteSrc(comp, "ping-pong fix", bx, bz);
                w.have = false;
                w.qHave = false;
                w.pp = 0;
                w.placed = true;
                w.px = bx; w.pz = bz; w.phx = t[0]; w.phz = t[1];
                w.cooldownUntil = now + 10000;
                w.stillSince = now;
                return;
            }
        }
    }
    Log("cops: %6.1f s  cop %d PING-PONG: moved back and forth %d times between (%.0f, %.0f) and (%.0f, %.0f), %.0f m from "
        "the player - no clear spot 150-350 m behind the player on the race line, left where it is", Secs(), comp, w.pp + 1,
        w.jtx, w.jtz, c.x, c.z, dp);
    w.pp = 0;
    w.cooldownUntil = now + 5000;
}

// v60: every 10 s from the start (with [Log] CopTracker), in the HP2010 port's format, to compare the two games: the
// player's progress and, per cop, its distance to the player and its average speed over the 10 s (jumps left out).
DWORD g_sumT;
void Summary(uintptr_t world, int player, DWORD now) {
    if (!g_trackOn || !g_started) {
        g_sumT = now;
        for (Watch& v : g_watch) v.path = 0;
        return;
    }
    if (now - g_sumT < 10000) return;
    float secs = (now - g_sumT) / 1000.f;
    g_sumT = now;
    float rd = parked::RaceDistance(world), dtf = parked::Dtf(world, player);
    int nNear = 0, nActive = 0;
    for (int k = 0; k < 8; ++k) {
        const Watch& v = g_watch[k];
        if (v.state == 1 && now - v.lastSeen < 2000) { ++nActive; if (v.lastDp <= 300.f) ++nNear; }
    }
    if (rd > 0 && dtf >= 0)
        Log("cops: %6.1f s  player %d: progress %d %% (%.0f m to finish of %.0f); %d cops chasing, %d within 300 m of the player",
            Secs(), player, (int)(100.f * (rd - dtf) / rd), dtf, rd, nActive, nNear);
    else
        Log("cops: %6.1f s  player %d: %d cops chasing, %d within 300 m of the player", Secs(), player, nActive, nNear);
    for (int k = 0; k < 8; ++k) {
        Watch& v = g_watch[k];
        if (!v.state) continue;
        if (now - v.lastSeen >= 2000) Log("cops:           cop %d: not seen for %.0f s", k, (now - v.lastSeen) / 1000.f);
        else if (v.state == 2) Log("cops:           cop %d: WRECKED, to player %.0f m", k, v.lastDp);
        else Log("cops:           cop %d: to player %.0f m, avg %.0f km/h", k, v.lastDp, v.path / secs * 3.6f);
        v.path = 0;
    }
}

void Watchdog(uintptr_t self) {
    int comp = -1;
    uintptr_t world = 0;
    if (!SafeRead(self + 0x18, &comp, 4) || comp < 0 || comp >= 8 || !SafeRead(self + 8, &world, 8) || !world) return;
    DWORD now = GetTickCount();
    if (g_wdEvent != E.number) {
        g_wdEvent = E.number;
        memset(g_watch, 0, sizeof g_watch);
        g_plHave = g_pl0Have = g_started = false;
        g_calLogged = false;
        g_sumT = now;
    }
    int player = -1;
    if (!SafeRead(world + kOffPlayer, &player, 4) || player < 0 || player >= 8 || player == comp) return;
    Comp P;
    if (now - g_plt >= 250) {  // player heading from its movement; the race counts as started once he has moved 30 m
        if (ReadComp(world, player, P)) {
            if (g_plHave) {
                float dx = P.x - g_plx, dz = P.z - g_plz, L = coll::Sqrtf(dx * dx + dz * dz);
                if (L > 2.f && L < 60.f) { g_phx = dx / L; g_phz = dz / L; }
                if (g_trackOn && !g_calLogged && g_started && L > 8.f && L < 60.f) {  // v58: which row is forward
                    float r[3];
                    RowsVs(P.veh, g_phx, g_phz, r);
                    g_calLogged = true;
                    Log("cops: tracker: the player's transform rows vs his direction of travel (%.0f km/h): %.2f %.2f %.2f "
                        "(the row near 1.00 is forward)", L * 14.4f, r[0], r[1], r[2]);
                }
            }
            if (!g_pl0Have) { g_pl0x = P.x; g_pl0z = P.z; g_pl0Have = true; }
            else if (!g_started) {
                float dx = P.x - g_pl0x, dz = P.z - g_pl0z;
                if (dx * dx + dz * dz > 900.f) g_started = true;
            }
            g_plx = P.x; g_ply = P.y; g_plz = P.z;
            g_plHave = true;
            g_plt = now;
        }
        Summary(world, player, now);  // v60
    }
    Watch& w = g_watch[comp];
    if (now - w.lastSample < 250) return;
    w.lastSample = now;
    uint8_t wrecked = 0, busted = 0, pend = 0;
    uintptr_t flags = 0;
    SafeRead(self + 0xF0, &wrecked, 1);
    SafeRead(self + 0xF1, &busted, 1);
    if (SafeRead(world + kOffRespawnFlags, &flags, 8) && flags) SafeRead(flags + kOffPendingFlags + comp, &pend, 1);
    Comp c;
    if (wrecked || busted || (pend & 4) || !ReadComp(world, comp, c) || !c.cop || !ReadComp(world, player, P)) {
        w.have = false;
        w.qHave = false;
        w.pp = 0;
        w.follUntil = 0;
        if (wrecked || busted || (pend & 4)) {
            w.state = 2;
            w.lastSeen = now;
            Comp k, Q;
            if (ReadComp(world, comp, k) && ReadComp(world, player, Q)) {
                float ex = k.x - Q.x, ey = k.y - Q.y, ez = k.z - Q.z;
                w.lastDp = coll::Sqrtf(ex * ex + ey * ey + ez * ez);
            }
        }
        return;
    }
    float dpx = c.x - P.x, dpy = c.y - P.y, dpz = c.z - P.z, dp = coll::Sqrtf(dpx * dpx + dpy * dpy + dpz * dpz);
    // v60: path for the 10 s summary, and the back-and-forth jumps
    bool qJump = false;
    if (w.qHave) {
        float dx = c.x - w.qx, dy = c.y - w.qy, dz = c.z - w.qz, d = coll::Sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > 60.f) {
            qJump = true;
            float bx = c.x - w.jfx, bz = c.z - w.jfz;
            bool backAgain = w.jt && now - w.jt < 2500 && bx * bx + bz * bz < 15.f * 15.f;
            w.pp = backAgain ? w.pp + 1 : 0;
            w.jtx = w.jfx; w.jtz = w.jfz;  // the other spot of the pair
            w.jfx = w.qx; w.jfz = w.qz;
            w.jt = now;
        } else {
            w.path += d;
            if (w.jt && now - w.jt > 2500) w.pp = 0;
        }
    }
    w.qx = c.x; w.qy = c.y; w.qz = c.z;
    w.qHave = true;
    w.state = 1;
    w.lastDp = dp;
    w.lastSeen = now;
    if (g_trackOn) Track(w, world, comp, player, c, P, dp, now);
    if (!(g_watchdog && g_indexOk)) return;
    if (!g_started) { w.stillSince = now; w.sx = c.x; w.sy = c.y; w.sz = c.z; return; }
    if (qJump && w.pp >= 3) {
        if ((int)(now - w.cooldownUntil) >= 0 && w.fixes < 10) PingPongFix(w, world, comp, player, c, dp, now);
        return;
    }
    float mx = c.x - w.sx, my = c.y - w.sy, mz = c.z - w.sz;
    if (coll::Sqrtf(mx * mx + my * my + mz * mz) > 2.f) {
        w.stillSince = now; w.sx = c.x; w.sy = c.y; w.sz = c.z;
        return;
    }
    if (now - w.stillSince < 3000 || (int)(now - w.cooldownUntil) < 0 || dp > 500.f || w.fixes >= 10) return;
    if (!WorldFor(c.x - 50, c.z - 50, c.x + 50, c.z + 50)) return;
    float hx, hz, gy;
    char why[64];
    Heading(c.x, c.y, c.z, hx, hz);
    if (w.placed && (c.x - w.px) * (c.x - w.px) + (c.z - w.pz) * (c.z - w.pz) < 2.25f) {
        hx = w.phx;  // still where the watchdog put it: check it the way it was placed (the road direction can
        hz = w.phz;  // differ there, and a car checked at another angle can "overlap" a wall it is parallel to)
    }
    // stuck = overlapping the geometry (touching a wall after a crash is not enough), off the edge, no ground, water
    if (SpotClear(c.x, c.y, c.z, hx, hz, gy, why, sizeof why, 0.f)) {  // stopped, but not inside anything: leave it
        w.cooldownUntil = now + 5000;
        return;
    }
    // stuck in the geometry: nearest clear spot (sideways first, then along the road)
    static const float kSide[] = {0.f, 0.75f, -0.75f, 1.5f, -1.5f, 2.25f, -2.25f, 3.f, -3.f, 4.f, -4.f, 5.f, -5.f, 6.f, -6.f};
    static const float kAlong[] = {0.f, 6.f, -6.f, 12.f, -12.f, 20.f, -20.f, 30.f, -30.f};
    char why2[64];
    for (float a : kAlong) {
        for (float s : kSide) {
            if (a == 0.f && s == 0.f) continue;
            float x = c.x + hx * a + hz * s, z = c.z + hz * a - hx * s, g2;
            if (!SpotClear(x, c.y, z, hx, hz, g2, why2, sizeof why2)) continue;
            alignas(16) float pos[4] = {x, g2 + 0.5f, z, 1.f};
            alignas(16) float dir[4] = {hx, 0.f, hz, 0.f};
            Log("cops: %6.1f s  cop %d STUCK for %.1f s at (%.1f, %.1f, %.1f), %.0f m from the player: %s - re-placed %.1f m along "
                "the road, %.1f m sideways, at (%.1f, %.1f, %.1f)", Secs(), comp, (now - w.stillSince) / 1000.f, c.x, c.y, c.z,
                dp, why, a, s, pos[0], pos[1], pos[2]);
            ((Fn_Teleport)(g_base + kRvaTeleport))(world + kOffTeleportSys, comp, pos, dir, 0.f, 0, 0);
            ++w.fixes;
            NoteSrc(comp, "stuck-cop fix", x, z);
            w.have = false;
            w.placed = true;
            w.px = x; w.pz = z; w.phx = hx; w.phz = hz;
            w.cooldownUntil = now + 10000;
            w.stillSince = now;
            return;
        }
    }
    if (!w.gaveUpLogged) {
        w.gaveUpLogged = true;
        Log("cops: %6.1f s  cop %d STUCK at (%.1f, %.1f, %.1f): %s - no clear spot within 30 m, left where it is", Secs(), comp,
            c.x, c.y, c.z, why);
    }
    w.cooldownUntil = now + 5000;
}

}  // namespace saferesp

uint64_t Hook_CopUpdateA(uintptr_t self) {
    uint64_t r = saferesp::g_origUpdate[0](self);
    parked::RouteTick();
    if (saferesp::g_on && ((saferesp::g_watchdog && saferesp::g_indexOk) || saferesp::g_trackOn)) saferesp::Watchdog(self);
    return r;
}
uint64_t Hook_CopUpdateB(uintptr_t self) {
    uint64_t r = saferesp::g_origUpdate[1](self);
    parked::RouteTick();
    if (saferesp::g_on && ((saferesp::g_watchdog && saferesp::g_indexOk) || saferesp::g_trackOn)) saferesp::Watchdog(self);
    return r;
}

// Called at every StopTraffic (event start).
void SafeRespawnEventStart(bool hpSingleRace) {
    using namespace saferesp;
    memset(g_wait, 0, sizeof g_wait);
    g_eventT0 = GetTickCount();
    bool want = hpSingleRace && GetPrivateProfileIntW(L"HotPursuit", L"SafeCopRespawn", 1, g_iniPath) != 0;
    int wait = (int)GetPrivateProfileIntW(L"HotPursuit", L"SafeCopRespawnMaxWait", 20, g_iniPath);
    g_maxWaitMs = (DWORD)(wait < 0 ? 0 : wait > 600 ? 600 : wait) * 1000;
    g_watchdog = GetPrivateProfileIntW(L"HotPursuit", L"StuckCopWatchdog", 1, g_iniPath) != 0;
    g_trackOn = GetPrivateProfileIntW(L"Log", L"CopTracker", 1, g_iniPath) != 0;  // v58
    memset(g_src, 0, sizeof g_src);
    {
        wchar_t v[32];
        GetPrivateProfileStringW(L"HotPursuit", L"CopRespawnPosition", L"Behind", v, 32, g_iniPath);
        g_respawnBehind = _wcsicmp(v, L"Ahead") != 0;
    }
    if (want && g_patched) BuildIndex();
    g_on = want && g_patched;
    if (!hpSingleRace) return;
    if (!want) Log("cops: safe respawn off ([HotPursuit] SafeCopRespawn=0)");
    else if (!g_patched) Log("cops: safe respawn not available (respawn placement not patched)");
    else if (g_indexOk) Log("cops: safe respawn on (spots checked against the collision; wait up to %lu s)", (unsigned long)(g_maxWaitMs / 1000));
    else Log("cops: safe respawn on, but no collision data - spots are not checked");
    if (g_on)
        Log("cops: wrecked cops come back %s", g_respawnBehind && parked::g_stateOk
                                                   ? "BEHIND the player on the race line ([HotPursuit] CopRespawnPosition=Behind)"
                                                   : "ahead (the game's spot; [HotPursuit] CopRespawnPosition=Ahead)");
    if (g_on)
        Log("cops: stuck-cop watchdog %s", !g_watchdog ? "off ([HotPursuit] StuckCopWatchdog=0)"
                                          : !g_wdHooked ? "not available (cop update not hooked)"
                                          : !g_vehOk ? "not available (vehicle positions not readable)"
                                                     : "on ([HotPursuit] StuckCopWatchdog=0 turns it off)");
    if (g_on && g_trackOn)
        Log("cops: tracker on (moves by the game, cops driving at the player; [Log] CopTracker=0 turns it off)");
}

bool PatchPtr(uintptr_t at, uintptr_t value) {
    DWORD old;
    if (!VirtualProtect((void*)at, 8, PAGE_READWRITE, &old)) return false;
    memcpy((void*)at, &value, 8);
    VirtualProtect((void*)at, 8, old, &old);
    return true;
}

void WriteStub(int slot, void* target) {
    uint8_t* s = g_tramp + 16 * slot;  // jmp [rip+0]; dq target
    s[0] = 0xFF;
    s[1] = 0x25;
    memset(s + 2, 0, 4);
    uintptr_t t = (uintptr_t)target;
    memcpy(s + 6, &t, 8);
}

void InstallSafeRespawn() {
    using namespace saferesp;
    // ini keys (added with their defaults when missing)
    wchar_t t[16];
    if (!GetPrivateProfileStringW(L"HotPursuit", L"SafeCopRespawn", L"", t, 16, g_iniPath))
        WritePrivateProfileStringW(L"HotPursuit", L"SafeCopRespawn", L"1", g_iniPath);
    if (!GetPrivateProfileStringW(L"HotPursuit", L"SafeCopRespawnMaxWait", L"", t, 16, g_iniPath))
        WritePrivateProfileStringW(L"HotPursuit", L"SafeCopRespawnMaxWait", L"20", g_iniPath);
    if (!GetPrivateProfileStringW(L"HotPursuit", L"StuckCopWatchdog", L"", t, 16, g_iniPath))
        WritePrivateProfileStringW(L"HotPursuit", L"StuckCopWatchdog", L"1", g_iniPath);
    // 1. the respawn placement's teleport call
    bool ok = CheckBytes(kRvaRespawnPlaceCall, kRespawnPlaceCall, sizeof kRespawnPlaceCall) &&
              CheckBytes(kRvaTeleport, kTeleportRelay, sizeof kTeleportRelay) &&
              CheckBytes(kRvaRespawnSysAt, kRespawnSys, sizeof kRespawnSys);
    if (ok) {
        WriteStub(kRespawnStubSlot, (void*)&SafeRespawnPlace);
        uint8_t* p = (uint8_t*)(g_base + kRvaRespawnPlaceCall);
        uint8_t patch[7];
        patch[0] = 0xE8;
        int32_t rel = (int32_t)((intptr_t)(g_tramp + 16 * kRespawnStubSlot) - (intptr_t)(p + 5));
        memcpy(patch + 1, &rel, 4);
        patch[5] = 0x90;  // mov al,1 -> nop nop: 0x24A4B0 returns SafeRespawnPlace's result
        patch[6] = 0x90;
        DWORD old;
        ok = VirtualProtect(p, sizeof patch, PAGE_EXECUTE_READWRITE, &old) != 0;
        if (ok) {
            memcpy(p, patch, sizeof patch);
            VirtualProtect(p, sizeof patch, old, &old);
            FlushInstructionCache(GetCurrentProcess(), p, sizeof patch);
        }
    }
    g_patched = ok;
    Log("safe cop respawn: %s (on in Single Race racer Hot Pursuit; ini [HotPursuit] SafeCopRespawn, SafeCopRespawnMaxWait)",
        ok ? "respawn placement call patched (rva 24A84E)" : "NOT patched (game code differs from the analysed build)");
    if (!ok) return;
    // 2. the watchdog: vehicle positions and the cop updates
    g_vehOk = CheckBytes(kRvaEntityLookup, kEntityLookup, sizeof kEntityLookup) && CheckBytes(kRvaVehPosAt, kVehPos, sizeof kVehPos) &&
              CheckBytes(kRvaIsCopAt, kIsCop, sizeof kIsCop) && CheckBytes(kRvaVehOfCompAt, kVehOfComp, sizeof kVehOfComp) &&
              CheckBytes(kRvaPlayerIdxAt, kPlayerIdx, sizeof kPlayerIdx) && CheckBytes(kRvaPendingAt, kPending, sizeof kPending);
    uintptr_t slotA = g_base + kRvaCopVtableA + 0x10, slotB = g_base + kRvaCopVtableB + 0x10, a = 0, b = 0;
    bool hk = g_vehOk && SafeRead(slotA, &a, 8) && a == g_base + kRvaCopUpdateA && SafeRead(slotB, &b, 8) &&
              b == g_base + kRvaCopUpdateB && CheckBytes(kRvaCopUpdateA, kCopUpdateA, sizeof kCopUpdateA) &&
              CheckBytes(kRvaCopUpdateB, kCopUpdateB, sizeof kCopUpdateB);
    if (hk) {
        g_origUpdate[0] = (Fn_CopUpdate)a;
        g_origUpdate[1] = (Fn_CopUpdate)b;
        hk = PatchPtr(slotA, (uintptr_t)&Hook_CopUpdateA) && PatchPtr(slotB, (uintptr_t)&Hook_CopUpdateB);
    }
    g_wdHooked = hk;
    Log("stuck-cop watchdog: %s (with the safe respawn; ini [HotPursuit] StuckCopWatchdog)",
        hk ? "cop updates hooked (vtable slots E170F0 -> 248810, E17190 -> 249B70)"
           : "NOT hooked (game code differs from the analysed build)");
}
