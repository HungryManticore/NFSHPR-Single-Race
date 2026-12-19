// ====================================================================== difficulty values from the ini (v53)
// Included by NFSHPR_SingleRace.cpp inside its namespace, after the difficulty preset tables.
// As the HP2010 port's helper 16.8: every value of the presets is in the ini, one section per mode and difficulty,
// [Difficulty.<Race|HotPursuit|CopHotPursuit>.<Easy|Medium|Hard>] and [Difficulty.Weapons.<D>], read at every Single
// Race launch (SendCommandLink). The balancing record ids stay fixed per preset (Hook_BalancingSetup still swaps
// them); the ini holds the records' values, which the helper writes into the loaded records:
//  - Hook on the Lua native IsRaceBalancingManagerReady (thunk 0x292B30, registration found at start-up, trampoline
//    slot 38): the mode script polls it after SetupRaceBalancing; its first true in a Single Race event writes the
//    values, before the race starts.
//  - The records are looked for in the balancing manager (gm+0x15E9B8, the first argument of the setup 0x226190;
//    pointers / data pointers / resource handles in its first 0x300 bytes), else by a memory scan for the instance
//    header in a worker thread (P+0x10 = P+0x30, +0x18 type hash, +0x1C id; as in the weapon sets).
//  - Record layouts (BALANCINGDATA, 64-bit): data = P+0x30. RaceBalancingData dde4138d: +0 / +4 floats, +8 seven
//    pointers to 9c79b668 entries; RaceBalancingProfile ea1d92ba: MaxSpeed +0, MinSpeed +4; ShortcutBalancingData
//    2afd918d: +0 seven pointers to c291f65c entries (MinTime, TakingPercentage); CopBalancingData b5e6b6f1: +0 seven
//    pointers to 4e5ade66 entries (4 floats, UseShortcuts byte +0x10); HotPursuitCopBalancingData 2afd918d: +0 seven
//    pointers to 8f7d97d5 entries (int, 5 floats, Aggressive byte +0x18). Entry values at entry+0x30 (pointer at
//    entry+0x10). Every header and entry hash is checked before a write.
//  - The original values are saved before the first write and put back when the next event that is not a Single
//    Race sets up its balancing (career events use the same records), if the record is still loaded.
// Defaults: BalancingDefaults.h (gen_balancing_defaults.py from BALANCINGDATA sr_v2), plus the scalars of the
// preset tables. Hot Pursuit Hard uses Medium's racer records (1136024 / 1136043 / 1136006) with Hard's cops
// (1070057), as the HP2010 port's helper 16.6: on Hard's own racer records the 1st AI racer pulled away.
#include "BalancingDefaults.h"

enum BalKind { kBkRacers, kBkProfile, kBkShortcuts, kBkCops, kBkHpCops, kBkCount };
const char* const kBkNames[kBkCount] = {"racer balancing", "racer profile", "shortcut balancing", "cop balancing",
                                        "hot pursuit cop balancing"};
const uint32_t kBkHash[kBkCount] = {0xDDE4138D, 0xEA1D92BA, 0x2AFD918D, 0xB5E6B6F1, 0x2AFD918D};
const uint32_t kBkEntryHash[kBkCount] = {0x9C79B668, 0, 0xC291F65C, 0x4E5ADE66, 0x8F7D97D5};
const int kBkListAt[kBkCount] = {8, -1, 0, 0, 0};
enum BalType { kBtFloat, kBtInt, kBtFlag };
struct BalField {
    int kind;
    bool perCar;
    uint32_t off;
    int type;
    const char* key;
};
const BalField kBalFields[] = {
    {kBkRacers, false, 0x0, kBtFloat, "Racers.Unknown_63ad8760"},
    {kBkRacers, false, 0x4, kBtFloat, "Racers.Unknown_5c4d040f"},
    {kBkRacers, true, 0x00, kBtFloat, "Racers.AheadDistance"},
    {kBkRacers, true, 0x04, kBtFloat, "Racers.BehindDistance"},
    {kBkRacers, true, 0x08, kBtFloat, "Racers.Unknown_b11db112"},
    {kBkRacers, true, 0x0C, kBtFloat, "Racers.EndSpeedValueAhead"},
    {kBkRacers, true, 0x10, kBtFloat, "Racers.EndSpeedValueBehind"},
    {kBkRacers, true, 0x14, kBtFloat, "Racers.Unknown_871a887d"},
    {kBkRacers, true, 0x18, kBtFloat, "Racers.StartSpeedValueAhead"},
    {kBkRacers, true, 0x1C, kBtFloat, "Racers.StartSpeedValueBehind"},
    {kBkProfile, false, 0x0, kBtFloat, "Racers.MaxSpeed"},
    {kBkProfile, false, 0x4, kBtFloat, "Racers.MinSpeed"},
    {kBkShortcuts, true, 0x0, kBtFloat, "Shortcuts.MinTime"},
    {kBkShortcuts, true, 0x4, kBtFloat, "Shortcuts.TakingPercentage"},
    {kBkCops, true, 0x00, kBtFloat, "Cops.AggressionDelay"},
    {kBkCops, true, 0x04, kBtFloat, "Cops.Unknown_4efc142b"},
    {kBkCops, true, 0x08, kBtFloat, "Cops.Unknown_ce85c0ee"},
    {kBkCops, true, 0x0C, kBtFloat, "Cops.Unknown_60f63364"},
    {kBkCops, true, 0x10, kBtFlag, "Cops.UseShortcuts"},
    {kBkHpCops, true, 0x00, kBtInt, "Racers.Unknown_ceeeb89f"},
    {kBkHpCops, true, 0x04, kBtFloat, "Racers.AggressionDelay"},
    {kBkHpCops, true, 0x08, kBtFloat, "Racers.Unknown_806a918b"},
    {kBkHpCops, true, 0x0C, kBtFloat, "Racers.Unknown_35c78063"},
    {kBkHpCops, true, 0x10, kBtFloat, "Racers.Unknown_60f63364"},
    {kBkHpCops, true, 0x14, kBtFloat, "Racers.WeaponAvoidancePercentage"},
    {kBkHpCops, true, 0x18, kBtFlag, "Racers.Aggressive"},
};
const int kBalFieldCount = (int)(sizeof(kBalFields) / sizeof(kBalFields[0]));
const int kCars = 7;

enum BalMode { kBmRace, kBmHotPursuit, kBmCopHotPursuit, kBmCount };
const wchar_t* const kBmSection[kBmCount] = {L"Race", L"HotPursuit", L"CopHotPursuit"};
const char* const kBmLabel[kBmCount] = {"Race", "Hot Pursuit", "Cop Hot Pursuit"};
const wchar_t* const kDiffW[kDifficultyCount] = {L"Easy", L"Medium", L"Hard"};
// record kinds per mode (Race: no cops; racer Hot Pursuit: its hot pursuit cop record is the event's own (0))
const bool kBmUses[kBmCount][kBkCount] = {
    {true, true, true, false, false},
    {true, true, true, true, false},
    {false, false, true, false, true},
};

// The values in use (ini or default), raw 32-bit words; per-car fields use [0..6], the others [0].
uint32_t g_balValues[kBmCount][kDifficultyCount][kBalFieldCount][kCars];

// mutable copies of the preset tables (defaults above, the ini's values over them)
DifficultyPreset g_racePresets[kDifficultyCount], g_hotPursuitPresets[kDifficultyCount];
CopPursuitPreset g_copPursuitPresets[kDifficultyCount];
WeaponTiming g_copWeaponTiming[kDifficultyCount][4], g_racerWeaponTiming[kDifficultyCount][4];

uint32_t PresetRecordId(int mode, int d, int kind) {
    if (mode == kBmCopHotPursuit) {
        const CopPursuitPreset& q = kCopPursuitPresets[d];
        return kind == kBkShortcuts ? q.shortcuts : kind == kBkHpCops ? q.hpCops : 0;
    }
    const DifficultyPreset& p = mode == kBmRace ? kRacePresets[d] : kHotPursuitPresets[d];
    switch (kind) {
        case kBkRacers: return p.raceBalancing;
        case kBkProfile: return p.profile;
        case kBkShortcuts: return p.shortcuts;
        case kBkCops: return p.cops;
    }
    return 0;
}

const BalRecordDefaults* RecordDefaults(uint32_t id) {
    for (const BalRecordDefaults& r : kBalRecordDefaults)
        if (r.id == id) return &r;
    return nullptr;
}

// v61 (claude/single-race-cop-tuning.md): racer Hot Pursuit cop defaults tuned from tester feedback, in place of
// the career records' values. AggressionDelay (s), Unknown_4efc142b (aim / ramming accuracy, lower = closer to the
// target; near 0 is best), Unknown_ce85c0ee (how fast a cop may close in; low = a "dead zone" around the player),
// Unknown_60f63364 (how soon cops start pressing and ramming; low = they pace alongside). All within the career
// records' own ranges. UseShortcuts stays the record's.
const float kTunedCops[kDifficultyCount][4][kCars] = {
    {{2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f},
     {40, 40, 30, 30, 40, 40, 40},
     {200, 200, 200, 200, 200, 200, 200},
     {35, 35, 40, 40, 35, 35, 35}},
    {{2, 2, 1.5f, 1.5f, 2, 2, 2},
     {20, 20, 10, 10, 20, 20, 20},
     {230, 230, 230, 250, 230, 230, 230},
     {45, 45, 45, 55, 45, 45, 45}},
    {{1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f},
     {10, 10, 0, 0, 10, 10, 10},
     {250, 250, 270, 270, 270, 250, 250},
     {50, 50, 55, 55, 50, 50, 50}},
};

uint32_t RecordWord(int mode, int d, int f, int car) {  // the record's own value (the pre-v61 default)
    const BalField& b = kBalFields[f];
    const BalRecordDefaults* r = RecordDefaults(PresetRecordId(mode, d, b.kind));
    if (!r) return 0;
    uint32_t w = b.perCar ? r->entry[car][b.off / 4] : r->top[b.off / 4];
    return b.type == kBtFlag ? (w & 0xFF ? 1 : 0) : w;
}

uint32_t DefaultWord(int mode, int d, int f, int car) {
    const BalField& b = kBalFields[f];
    if (mode == kBmHotPursuit && b.kind == kBkCops && b.off < 0x10) {
        uint32_t w;
        memcpy(&w, &kTunedCops[d][b.off / 4][car], 4);
        return w;
    }
    return RecordWord(mode, d, f, car);
}

float WordFloat(uint32_t w) {
    float f;
    memcpy(&f, &w, 4);
    return f;
}
uint32_t FloatWord(float f) {
    uint32_t w;
    memcpy(&w, &f, 4);
    return w;
}

// "%g" without the exponent form for the values used here
void FormatNumber(char* out, size_t cap, double v) {
    _snprintf(out, cap, "%.6g", v);
    out[cap - 1] = 0;
}
void FormatWord(char* out, size_t cap, int type, uint32_t w) {
    if (type == kBtFloat) FormatNumber(out, cap, WordFloat(w));
    else _snprintf(out, cap, "%d", (int)w), out[cap - 1] = 0;
}

// ---- ini parsing
// One number: optional sign, digits, optional fraction; -100000 < v < 100000.
bool ParseNumber(const char* s, double* out) {
    while (*s == ' ' || *s == '\t') ++s;
    bool neg = *s == '-';
    if (*s == '-' || *s == '+') ++s;
    double v = 0, scale = 1;
    int digits = 0;
    for (; *s >= '0' && *s <= '9'; ++s, ++digits) v = v < 1e9 ? v * 10 + (*s - '0') : v;
    if (*s == '.')
        for (++s; *s >= '0' && *s <= '9'; ++s, ++digits) scale /= 10, v += (*s - '0') * scale;
    while (*s == ' ' || *s == '\t') ++s;
    if (!digits || *s) return false;
    if (neg) v = -v;
    if (!(v > -100000.0 && v < 100000.0)) return false;
    *out = v;
    return true;
}

// A list of up to n numbers, comma separated. Returns the count, 0 if any is malformed or there are more than n.
int ParseList(const char* s, double* out, int n) {
    char buf[256];
    int count = 0;
    while (true) {
        const char* c = strchr(s, ',');
        size_t len = c ? (size_t)(c - s) : strlen(s);
        if (len >= sizeof(buf) || count >= n) return 0;
        memcpy(buf, s, len);
        buf[len] = 0;
        if (!ParseNumber(buf, &out[count])) return 0;
        ++count;
        if (!c) return count;
        s = c + 1;
    }
}

uint32_t NumberWord(int type, double v) {
    if (type == kBtFloat) return FloatWord((float)v);
    if (type == kBtFlag) return v > 0 ? 1 : 0;
    return (uint32_t)(int32_t)(v < 0 ? v - 0.5 : v + 0.5);
}

void SectionName(wchar_t* out, size_t cap, const wchar_t* mode, int d) {
    _snwprintf(out, cap, L"Difficulty.%ls.%ls", mode, kDiffW[d]);
    out[cap - 1] = 0;
}

// Reads a key; a missing key is written with def (narrow text). Returns false if the key is missing / empty.
bool IniValue(const wchar_t* sec, const char* key, const char* def, char* out, size_t cap) {
    wchar_t k[64], w[512];
    MultiByteToWideChar(CP_ACP, 0, key, -1, k, 64);
    if (GetPrivateProfileStringW(sec, k, L"\x01", w, 512, g_iniPath) == 1 && w[0] == 1) {
        wchar_t dw[512];
        MultiByteToWideChar(CP_ACP, 0, def, -1, dw, 512);
        WritePrivateProfileStringW(sec, k, dw, g_iniPath);
        lstrcpynA(out, def, (int)cap);
        return false;
    }
    WideCharToMultiByte(CP_ACP, 0, w, -1, out, (int)cap, nullptr, nullptr);
    out[cap - 1] = 0;
    return true;
}

// A float scalar: the ini's value, or def (logged if malformed).
float IniFloat(const wchar_t* sec, const char* key, float def, float lo, float hi) {
    char d[32], v[128];
    FormatNumber(d, sizeof(d), def);
    if (!IniValue(sec, key, d, v, sizeof(v))) return def;
    double x;
    if (!ParseNumber(v, &x) || x < lo || x > hi) {
        Log("ini [%ls] %s=%s is not a number from %g to %g - the default %s is used", sec, key, v, lo, hi, d);
        return def;
    }
    return (float)x;
}

// A per-car float list (n values or one for all).
void IniFloatList(const wchar_t* sec, const char* key, float* vals, int n, float lo, float hi) {
    char d[256] = "", v[256];
    for (int i = 0; i < n; ++i) {
        char one[32];
        FormatNumber(one, sizeof(one), vals[i]);
        size_t l = strlen(d);
        _snprintf(d + l, sizeof(d) - l - 1, "%s%s", i ? ", " : "", one);
    }
    if (!IniValue(sec, key, d, v, sizeof(v))) return;
    double x[kCars];
    int c = ParseList(v, x, n);
    bool ok = c == 1 || c == n;
    for (int i = 0; ok && i < c; ++i) ok = x[i] >= lo && x[i] <= hi;
    if (!ok) {
        Log("ini [%ls] %s=%s: needs %d numbers from %g to %g (or one for all) - the defaults %s are used", sec, key, v, n,
            lo, hi, d);
        return;
    }
    for (int i = 0; i < n; ++i) vals[i] = (float)x[c == 1 ? 0 : i];
}

// Weapon timing: 4 x recharge/delay, comma separated.
void IniTiming(const wchar_t* sec, const char* key, WeaponTiming* t) {
    char d[128] = "", v[256];
    for (int i = 0; i < 4; ++i) {
        size_t l = strlen(d);
        _snprintf(d + l, sizeof(d) - l - 1, "%s%g/%g", i ? ", " : "", t[i].recharge, t[i].useDelay);
    }
    if (!IniValue(sec, key, d, v, sizeof(v))) return;
    WeaponTiming r[4];
    const char* s = v;
    bool ok = true;
    for (int i = 0; i < 4 && ok; ++i) {
        const char* c = strchr(s, ',');
        size_t len = c ? (size_t)(c - s) : strlen(s);
        char part[64];
        if (len >= sizeof(part) || (i < 3 && !c) || (i == 3 && c)) { ok = false; break; }
        memcpy(part, s, len);
        part[len] = 0;
        char* slash = strchr(part, '/');
        double a = 0, b = 0;
        if (!slash) { ok = false; break; }
        *slash = 0;
        ok = ParseNumber(part, &a) && ParseNumber(slash + 1, &b) && a >= 0 && b >= 0 && a <= 3600 && b <= 3600;
        r[i].recharge = (float)a;
        r[i].useDelay = (float)b;
        s = c ? c + 1 : s + len;
    }
    if (!ok) {
        Log("ini [%ls] %s=%s: needs 4 recharge/delay pairs in seconds (0-3600) - the defaults %s are used", sec, key, v, d);
        return;
    }
    memcpy(t, r, sizeof(r));
}

// A balancing field: one value (top level) or a per-car list.
void IniBalField(const wchar_t* sec, int mode, int d, int f) {
    const BalField& b = kBalFields[f];
    uint32_t* w = g_balValues[mode][d][f];
    int n = b.perCar ? kCars : 1;
    for (int i = 0; i < n; ++i) w[i] = DefaultWord(mode, d, f, i);
    char def[256] = "", v[256];
    for (int i = 0; i < n; ++i) {
        char one[32];
        FormatWord(one, sizeof(one), b.type, w[i]);
        size_t l = strlen(def);
        _snprintf(def + l, sizeof(def) - l - 1, "%s%s", i ? ", " : "", one);
    }
    if (!IniValue(sec, b.key, def, v, sizeof(v))) return;
    double x[kCars];
    int c = ParseList(v, x, n);
    if (c != 1 && c != n) {
        Log("ini [%ls] %s=%s: needs %s numbers (-100000 to 100000) - the defaults %s are used", sec, b.key, v,
            n == 1 ? "1" : "7 (or one for all)", def);
        return;
    }
    for (int i = 0; i < n; ++i) w[i] = NumberWord(b.type, x[c == 1 ? 0 : i]);
}

const char kDifficultyHelp[] =
    "\r\n"
    "; ---- Difficulty presets (helper v53), read at every Single Race launch. One section per mode and difficulty:\r\n"
    "; [Difficulty.<Race|HotPursuit|CopHotPursuit>.<Easy|Medium|Hard>], plus [Difficulty.Weapons.<difficulty>].\r\n"
    "; The defaults are the career events' AI balancing (early / mid / late career); a deleted key or section comes\r\n"
    "; back with its default at the next launch. Hot Pursuit Hard uses Medium's racer balancing (its own let the 1st\r\n"
    "; AI racer pull away) with Hard's cops and toughness.\r\n"
    "; Per-car keys: 7 values, one per AI car (racers in grid order, cops in order), or one value for all.\r\n"
    ";  Racers.AheadDistance / BehindDistance: distance (m) to the player that the AI paces itself on;\r\n"
    ";  Start/EndSpeedValueAhead / Behind: speed scaling while ahead of / behind the player (higher = faster);\r\n"
    ";  Racers.MaxSpeed / MinSpeed: speed range; Unknown_xxxxxxxx: field names not known (their hash).\r\n"
    ";  Shortcuts.MinTime (s) / TakingPercentage (%): AI shortcut use. Cops.AggressionDelay (s), UseShortcuts (0/1).\r\n"
    ";  Cop Hot Pursuit Racers.*: the AI racers' behaviour (Aggressive 0/1, WeaponAvoidancePercentage).\r\n"
    ";  PlayerToughness: your car's durability scale (higher = tougher); RacerToughness / CopToughness: the AI's.\r\n"
    ";  CopRespawnTime: seconds (0-3600) until a wrecked cop comes back.\r\n"
    ";  Weapons: AI weapon timing, recharge/use delay in seconds - CopTiming: spike strip, EMP, roadblock,\r\n"
    ";  helicopter; RacerTiming: spike strip, EMP, jammer, turbo.\r\n";

// v53: [HotPursuit] CopRespawnTime (v33) is now per difficulty: its value (if any) becomes the three difficulties'
// CopRespawnTime, then the key and its two comment lines go.
int MigrateCopRespawnTime() {
    wchar_t t[64];
    if (GetPrivateProfileStringW(L"HotPursuit", L"CopRespawnTime", L"\x01", t, 64, g_iniPath) == 1 && t[0] == 1) return -1;
    int secs = -1;
    const wchar_t* q = t;
    while (*q == L' ' || *q == L'\t') ++q;
    if (*q >= L'0' && *q <= L'9') {
        secs = _wtoi(q);
        if (secs > 3600) secs = 3600;
    }
    WritePrivateProfileStringW(L"HotPursuit", L"CopRespawnTime", nullptr, g_iniPath);
    HANDLE f = CreateFileW(g_iniPath, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD size = GetFileSize(f, nullptr), got = 0;
        char* buf = size < 1000000 ? (char*)HeapAlloc(GetProcessHeap(), 0, size + 1) : nullptr;
        bool ok = buf && ReadFile(f, buf, size, &got, nullptr) && got == size;
        CloseHandle(f);
        if (ok) {
            buf[size] = 0;
            const char* drop[] = {
                "; Seconds until a wrecked cop comes back (0-3600). Empty = the difficulty's own (Easy 60, Medium 60, Hard 90);",
                "; a number here is used for all three difficulties."};
            char* out = (char*)HeapAlloc(GetProcessHeap(), 0, size + 1);
            size_t o = 0;
            int removed = 0;
            for (char* line = buf; *line;) {
                char* e = strchr(line, '\n');
                size_t len = e ? (size_t)(e - line + 1) : strlen(line);
                size_t body = len;
                while (body && (line[body - 1] == '\n' || line[body - 1] == '\r')) --body;
                bool skip = false;
                for (const char* d : drop) skip |= strlen(d) == body && !memcmp(line, d, body);
                if (skip) ++removed;
                else memcpy(out + o, line, len), o += len;
                line += len;
            }
            if (removed) {
                HANDLE w = CreateFileW(g_iniPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
                DWORD n = 0;
                if (w != INVALID_HANDLE_VALUE) WriteFile(w, out, (DWORD)o, &n, nullptr), CloseHandle(w);
            }
            HeapFree(GetProcessHeap(), 0, out);
        }
        if (buf) HeapFree(GetProcessHeap(), 0, buf);
    }
    Log("ini: [HotPursuit] CopRespawnTime moved to [Difficulty.HotPursuit.*] CopRespawnTime (%s)",
        secs >= 0 ? "its value used for all three" : "it was empty - the difficulties' own");
    return secs;
}

// Reads every difficulty section (adding what is missing with the defaults). At start-up and at every Single Race
// launch.
// v60: Hot Pursuit Hard's CopRespawnTime default went from 90 to 45 s. An ini that still has 90 there (the old default)
// is set to 45, once: [Updates] HardCopRespawn45=1 marks it done, so a 90 put back by hand stays.
void MigrateHardCopRespawn() {
    if (GetPrivateProfileIntW(L"Updates", L"HardCopRespawn45", 0, g_iniPath)) return;
    wchar_t t[64];
    if (GetPrivateProfileStringW(L"Difficulty.HotPursuit.Hard", L"CopRespawnTime", L"", t, 64, g_iniPath)) {
        const wchar_t* q = t;
        while (*q == L' ' || *q == L'\t') ++q;
        if (q[0] == L'9' && q[1] == L'0' && (!q[2] || q[2] == L' ' || q[2] == L'\t' || (q[2] == L'.' && (!q[3] || q[3] == L'0')))) {
            WritePrivateProfileStringW(L"Difficulty.HotPursuit.Hard", L"CopRespawnTime", L"45", g_iniPath);
            Log("ini: [Difficulty.HotPursuit.Hard] CopRespawnTime 90 (the old default) -> 45");
        }
    }
    WritePrivateProfileStringW(L"Updates", L"HardCopRespawn45", L"1", g_iniPath);
}

// v61: the tuned cop defaults replace the record values in an ini, once ([Updates] CopTuning61=1), but only keys that
// still hold the old (record) values; a key the player changed stays.
void MigrateCopTuning() {
    if (GetPrivateProfileIntW(L"Updates", L"CopTuning61", 0, g_iniPath)) return;
    int changed = 0;
    for (int d = 0; d < kDifficultyCount; ++d) {
        wchar_t sec[64];
        SectionName(sec, 64, kBmSection[kBmHotPursuit], d);
        for (int f = 0; f < kBalFieldCount; ++f) {
            const BalField& b = kBalFields[f];
            if (b.kind != kBkCops || b.off >= 0x10) continue;
            wchar_t k[64], w[512];
            MultiByteToWideChar(CP_ACP, 0, b.key, -1, k, 64);
            if (GetPrivateProfileStringW(sec, k, L"\x01", w, 512, g_iniPath) == 1 && w[0] == 1) continue;  // no key
            char v[512];
            WideCharToMultiByte(CP_ACP, 0, w, -1, v, sizeof v, nullptr, nullptr);
            v[sizeof v - 1] = 0;
            double x[kCars];
            int c = ParseList(v, x, kCars);
            if (c != 1 && c != kCars) continue;
            bool old = true;
            for (int i = 0; i < kCars && old; ++i) {
                float o = WordFloat(RecordWord(kBmHotPursuit, d, f, i)), e = (float)x[c == 1 ? 0 : i];
                if (e - o > 0.001f || o - e > 0.001f) old = false;
            }
            if (!old) continue;
            char def[256] = "";
            for (int i = 0; i < kCars; ++i) {
                char one[32];
                FormatWord(one, sizeof(one), b.type, DefaultWord(kBmHotPursuit, d, f, i));
                size_t l = strlen(def);
                _snprintf(def + l, sizeof(def) - l - 1, "%s%s", i ? ", " : "", one);
            }
            wchar_t dw[512];
            MultiByteToWideChar(CP_ACP, 0, def, -1, dw, 512);
            WritePrivateProfileStringW(sec, k, dw, g_iniPath);
            Log("ini: [%ls] %s %s (the old default) -> %s", sec, b.key, v, def);
            ++changed;
        }
    }
    WritePrivateProfileStringW(L"Updates", L"CopTuning61", L"1", g_iniPath);
    Log("ini: tuned cop defaults (helper 61): %d key(s) updated", changed);
}

void LoadDifficultyIni() {
    int oldRespawn = MigrateCopRespawnTime();
    MigrateHardCopRespawn();  // v60
    MigrateCopTuning();       // v61
    // the help block before the first section is created
    {
        wchar_t t[8];
        if (!GetPrivateProfileSectionW(L"Difficulty.Race.Easy", t, 8, g_iniPath)) {
            HANDLE f = CreateFileW(g_iniPath, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
            if (f != INVALID_HANDLE_VALUE) {
                DWORD n = 0;
                WriteFile(f, kDifficultyHelp, sizeof(kDifficultyHelp) - 1, &n, nullptr);
                CloseHandle(f);
                Log("ini: difficulty sections added with the career defaults");
            }
        }
    }
    for (int d = 0; d < kDifficultyCount; ++d) {
        wchar_t sec[64];
        // Race
        SectionName(sec, 64, kBmSection[kBmRace], d);
        g_racePresets[d] = kRacePresets[d];
        g_racePresets[d].playerToughnessScale = IniFloat(sec, "PlayerToughness", kRacePresets[d].playerToughnessScale, 0.01f, 100);
        for (int f = 0; f < kBalFieldCount; ++f)
            if (kBmUses[kBmRace][kBalFields[f].kind]) IniBalField(sec, kBmRace, d, f);
        // Hot Pursuit
        SectionName(sec, 64, kBmSection[kBmHotPursuit], d);
        DifficultyPreset& h = g_hotPursuitPresets[d];
        h = kHotPursuitPresets[d];
        h.playerToughnessScale = IniFloat(sec, "PlayerToughness", h.playerToughnessScale, 0.01f, 100);
        float respawnDef = oldRespawn >= 0 ? (float)oldRespawn : h.copRespawnSeconds;
        h.copRespawnSeconds = IniFloat(sec, "CopRespawnTime", respawnDef, 0, 3600);
        h.racerToughness = IniFloat(sec, "RacerToughness", h.racerToughness, 0.01f, 100);
        IniFloatList(sec, "CopToughness", h.copToughness, 6, 0.01f, 100);
        for (int f = 0; f < kBalFieldCount; ++f)
            if (kBmUses[kBmHotPursuit][kBalFields[f].kind]) IniBalField(sec, kBmHotPursuit, d, f);
        // Cop Hot Pursuit
        SectionName(sec, 64, kBmSection[kBmCopHotPursuit], d);
        CopPursuitPreset& c = g_copPursuitPresets[d];
        c = kCopPursuitPresets[d];
        c.playerCopToughnessScale = IniFloat(sec, "PlayerToughness", c.playerCopToughnessScale, 0.01f, 100);
        IniFloatList(sec, "RacerToughness", c.racerToughness, 7, 0.01f, 100);
        for (int f = 0; f < kBalFieldCount; ++f)
            if (kBmUses[kBmCopHotPursuit][kBalFields[f].kind]) IniBalField(sec, kBmCopHotPursuit, d, f);
        // weapons
        SectionName(sec, 64, L"Weapons", d);
        memcpy(g_copWeaponTiming[d], kCopWeaponTiming[d], sizeof(g_copWeaponTiming[d]));
        memcpy(g_racerWeaponTiming[d], kRacerWeaponTiming[d], sizeof(g_racerWeaponTiming[d]));
        IniTiming(sec, "CopTiming", g_copWeaponTiming[d]);
        IniTiming(sec, "RacerTiming", g_racerWeaponTiming[d]);
    }
}

// ---- writing the values into the loaded records
struct BalRequest {
    int mode, diff;
    uintptr_t mgr;
    uint32_t ids[kBkCount];  // 0 = not written
    uint32_t values[kBalFieldCount][kCars];
};
BalRequest g_balReq;
volatile LONG g_balPending;   // set by the setup of a Single Race event, cleared by the first ready
volatile LONG g_balWorker;    // a worker thread is running
volatile LONG g_balEvent;     // bumped by every balancing setup: a worker of an older event stops
SRWLOCK g_balLock = SRWLOCK_INIT;

struct BalSaved {
    uintptr_t p;
    uint32_t hash, id;
    int n;
    uintptr_t addr[64];
    uint32_t orig[64];
    uint8_t size[64];
};
BalSaved g_balSaved[8];
int g_balSavedCount;

bool CheckInstance(uintptr_t p, uint32_t hash, uint32_t id) {
    if (!p || (p & 7)) return false;
    uint64_t h[4];
    return SafeRead(p, h, sizeof(h)) && h[2] == p + 0x30 && (uint32_t)h[3] == hash && (uint32_t)(h[3] >> 32) == id;
}

// The record among the balancing manager's pointers / data pointers / resource handles, 0 if not there.
uintptr_t FindInManager(uintptr_t mgr, uint32_t hash, uint32_t id) {
    if (!mgr) return 0;
    uint64_t q[0x300 / 8 + 1];
    if (!SafeRead(mgr, q, 0x300)) return 0;
    q[0x300 / 8] = 0;
    uintptr_t nullRes = 0;
    SafeRead(g_base + kRvaNullResource, &nullRes, 8);
    for (int i = 0; i < 0x300 / 8; ++i) {
        uintptr_t v = (uintptr_t)q[i];
        if (v < 0x10000 || (v & 7)) continue;
        if (CheckInstance(v, hash, id)) return v;
        if (CheckInstance(v - 0x30, hash, id)) return v - 0x30;
        uintptr_t base = 0;
        if (v != nullRes && SafeRead(v + 0x28, &base, 8) && base) {   // handle: resource, then the offset
            uintptr_t p = base + (uint32_t)q[i + 1];
            if (CheckInstance(p, hash, id)) return p;
        }
    }
    return 0;
}

// Memory scan for the instance headers of the wanted records (all copies). found[k] gets up to 4 addresses each.
void ScanForRecords(const uint32_t* hashes, const uint32_t* ids, int count, uintptr_t (*found)[4], int* nFound) {
    const size_t kChunk = 4 << 20;
    uint8_t* buf = (uint8_t*)VirtualAlloc(nullptr, kChunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) return;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uintptr_t a = (uintptr_t)si.lpMinimumApplicationAddress, end = (uintptr_t)si.lpMaximumApplicationAddress;
    MEMORY_BASIC_INFORMATION mbi;
    while (a < end && VirtualQuery((void*)a, &mbi, sizeof(mbi))) {
        uintptr_t rb = (uintptr_t)mbi.BaseAddress, rs = mbi.RegionSize;
        DWORD pr = mbi.Protect & 0xFF;
        bool rw = pr == PAGE_READWRITE || pr == PAGE_WRITECOPY || pr == PAGE_EXECUTE_READWRITE;
        if (mbi.State == MEM_COMMIT && mbi.Type != MEM_IMAGE && rw && !(mbi.Protect & PAGE_GUARD) && rb != (uintptr_t)buf) {
            for (uintptr_t c = rb; c < rb + rs; c += kChunk) {
                size_t len = rb + rs - c < kChunk ? rb + rs - c : kChunk;
                SIZE_T got = 0;
                if (!ReadProcessMemory(GetCurrentProcess(), (void*)c, buf, len, &got) || got != len) continue;
                for (size_t i = 0x18; i + 8 <= len; i += 8) {
                    uint64_t w;
                    memcpy(&w, buf + i, 8);
                    uint32_t lo = (uint32_t)w, hi = (uint32_t)(w >> 32);
                    for (int k = 0; k < count; ++k) {
                        if (lo != hashes[k] || hi != ids[k]) continue;
                        uintptr_t p = c + i - 0x18;
                        uint64_t dp;
                        memcpy(&dp, buf + i - 8, 8);
                        if (dp == p + 0x30 && nFound[k] < 4) found[k][nFound[k]++] = p;
                    }
                }
            }
        }
        a = rb + rs;
    }
    VirtualFree(buf, 0, MEM_RELEASE);
}

bool WriteWord(uintptr_t addr, uint32_t w, int size) {
    SIZE_T n = 0;
    uint8_t b = (uint8_t)w;
    return WriteProcessMemory(GetCurrentProcess(), (void*)addr, size == 1 ? (void*)&b : (void*)&w, size, &n) &&
           n == (SIZE_T)size;
}

// Writes the request's values of one record kind into the record at p. Returns the number of values written.
int WriteRecord(const BalRequest& r, int kind, uintptr_t p, int* bad) {
    uint32_t hash = kBkHash[kind], id = r.ids[kind];
    if (!CheckInstance(p, hash, id)) return 0;
    uintptr_t data = p + 0x30;
    AcquireSRWLockExclusive(&g_balLock);
    BalSaved* s = nullptr;
    bool fresh = false;
    for (int i = 0; i < g_balSavedCount; ++i)
        if (g_balSaved[i].id == id && g_balSaved[i].hash == hash) {
            if (g_balSaved[i].p == p) s = &g_balSaved[i];
            else if (!CheckInstance(g_balSaved[i].p, hash, id))   // an older copy that was unloaded since
                g_balSaved[i] = g_balSaved[--g_balSavedCount], --i;
        }
    if (!s && g_balSavedCount < 8) {
        s = &g_balSaved[g_balSavedCount++];
        s->p = p;
        s->hash = hash;
        s->id = id;
        s->n = 0;
        fresh = true;
    }
    int written = 0;
    for (int f = 0; f < kBalFieldCount; ++f) {
        const BalField& b = kBalFields[f];
        if (b.kind != kind) continue;
        int n = b.perCar ? kCars : 1;
        for (int car = 0; car < n; ++car) {
            uintptr_t addr = data + b.off;
            if (b.perCar) {
                uintptr_t e = 0, ed = 0;
                uint32_t eh = 0;
                if (!SafeRead(data + kBkListAt[kind] + 8 * car, &e, 8) || !e || !SafeRead(e + 0x18, &eh, 4) ||
                    eh != kBkEntryHash[kind] || !SafeRead(e + 0x10, &ed, 8) || ed != e + 0x30) {
                    ++*bad;
                    continue;
                }
                addr = ed + b.off;
            }
            int size = b.type == kBtFlag ? 1 : 4;
            if (fresh && s && s->n < 64) {
                uint32_t o = 0;
                if (SafeRead(addr, &o, size)) {
                    s->addr[s->n] = addr;
                    s->orig[s->n] = o;
                    s->size[s->n] = (uint8_t)size;
                    ++s->n;
                }
            }
            if (WriteWord(addr, r.values[f][car], size)) ++written;
            else ++*bad;
        }
    }
    ReleaseSRWLockExclusive(&g_balLock);
    return written;
}

void LogRecordValues(const BalRequest& r, int kind) {
    char line[900];
    int o = _snprintf(line, sizeof(line), "balancing:   %s values:", kBkNames[kind]);
    for (int f = 0; f < kBalFieldCount && o > 0 && o < (int)sizeof(line) - 80; ++f) {
        const BalField& b = kBalFields[f];
        if (b.kind != kind) continue;
        const char* dot = strchr(b.key, '.');
        o += _snprintf(line + o, sizeof(line) - o, " %s=", dot ? dot + 1 : b.key);
        for (int car = 0; car < (b.perCar ? kCars : 1) && o < (int)sizeof(line) - 20; ++car) {
            char one[32];
            FormatWord(one, sizeof(one), b.type, r.values[f][car]);
            o += _snprintf(line + o, sizeof(line) - o, "%s%s", car ? "," : "", one);
        }
    }
    line[sizeof(line) - 1] = 0;
    Log("%s", line);
}

// Applies a request: manager first, then (allowScan) a memory scan. Returns the kinds still not found (bit mask).
unsigned ApplyBalancing(const BalRequest& r, unsigned want, bool allowScan, const char* when) {
    DWORD t0 = GetTickCount();
    unsigned left = 0;
    uint32_t hashes[kBkCount], ids[kBkCount];
    int kinds[kBkCount], nScan = 0;
    for (int k = 0; k < kBkCount; ++k) {
        if (!(want & (1u << k)) || !r.ids[k]) continue;
        uintptr_t p = FindInManager(r.mgr, kBkHash[k], r.ids[k]);
        if (p) {
            int bad = 0, n = WriteRecord(r, k, p, &bad);
            Log("balancing: %s %s - %s record %u at %p (manager): %d values from the ini written%s", kBmLabel[r.mode],
                kDifficultyNames[r.diff], kBkNames[k], r.ids[k], (void*)p, n, bad ? " - SOME ENTRIES NOT AS EXPECTED" : "");
            LogRecordValues(r, k);
        } else {
            hashes[nScan] = kBkHash[k];
            ids[nScan] = r.ids[k];
            kinds[nScan++] = k;
        }
    }
    if (nScan && allowScan) {
        uintptr_t found[kBkCount][4];
        int nFound[kBkCount] = {};
        ScanForRecords(hashes, ids, nScan, found, nFound);
        for (int j = 0; j < nScan; ++j) {
            int k = kinds[j];
            if (!nFound[j]) {
                left |= 1u << k;
                continue;
            }
            for (int i = 0; i < nFound[j]; ++i) {
                int bad = 0, n = WriteRecord(r, k, found[j][i], &bad);
                Log("balancing: %s %s - %s record %u at %p (memory scan, copy %d of %d): %d values from the ini written%s",
                    kBmLabel[r.mode], kDifficultyNames[r.diff], kBkNames[k], r.ids[k], (void*)found[j][i], i + 1,
                    nFound[j], n, bad ? " - SOME ENTRIES NOT AS EXPECTED" : "");
            }
            LogRecordValues(r, k);
        }
    } else {
        for (int j = 0; j < nScan; ++j) left |= 1u << kinds[j];
    }
    Log("balancing: applied in %lu ms (%s)%s", (unsigned long)(GetTickCount() - t0), when,
        left ? " - some records not found yet" : "");
    return left;
}

// Worker: retries the records not found yet (the scan takes a while; the game keeps loading meanwhile).
struct BalWorkerArg {
    BalRequest r;
    unsigned want;
    LONG event;
    DWORD delay;
};
BalWorkerArg g_balWorkerArg;
DWORD WINAPI BalWorker(void*) {
    BalWorkerArg a = g_balWorkerArg;
    Sleep(a.delay);
    unsigned left = a.want;
    for (int attempt = 0; left && attempt < 12 && g_balEvent == a.event; ++attempt) {
        if (attempt) Sleep(5000);
        if (g_balEvent != a.event) break;
        left = ApplyBalancing(a.r, left, true, attempt ? "worker, retry" : "worker");
    }
    for (int k = 0; k < kBkCount; ++k)
        if (left & (1u << k))
            Log("balancing: %s record %u NOT FOUND in memory - those values keep the record's own", kBkNames[k], a.r.ids[k]);
    InterlockedExchange(&g_balWorker, 0);
    return 0;
}
void StartBalWorker(const BalRequest& r, unsigned want, DWORD delay) {
    if (InterlockedExchange(&g_balWorker, 1)) {
        Log("balancing: a worker is still running - not started again");
        return;
    }
    g_balWorkerArg.r = r;
    g_balWorkerArg.want = want;
    g_balWorkerArg.event = g_balEvent;
    g_balWorkerArg.delay = delay;
    HANDLE t = CreateThread(nullptr, 0, BalWorker, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    else InterlockedExchange(&g_balWorker, 0);
}

void RestoreBalancing(const char* why) {
    AcquireSRWLockExclusive(&g_balLock);
    for (int i = 0; i < g_balSavedCount; ++i) {
        BalSaved& s = g_balSaved[i];
        if (!CheckInstance(s.p, s.hash, s.id)) {
            Log("balancing: record %u is no longer loaded - nothing to restore", s.id);
            continue;
        }
        int ok = 0;
        for (int k = 0; k < s.n; ++k) ok += WriteWord(s.addr[k], s.orig[k], s.size[k]);
        Log("balancing: original values restored in record %u (%d of %d; %s)", s.id, ok, s.n, why);
    }
    g_balSavedCount = 0;
    ReleaseSRWLockExclusive(&g_balLock);
}

Binding g_balReady = {"IsRaceBalancingManagerReady", 0x292B30, 0, nullptr, nullptr};
const int kBalReadySlot = 38;
bool g_balReadyHooked;

// The value at the top of the Lua stack is true (boolean) or non-zero (number).
bool TopTruthy(lua_State* L) {
    uint8_t* top = *(uint8_t**)((uint8_t*)L + 0x10);
    if (top - Base(L) < 16) return false;
    uint8_t* t = top - 16;
    int tag = *(int*)(t + 8);
    if (tag == LUA_TBOOLEAN) return *(int*)t != 0;
    if (tag == LUA_TNUMBER) return *(double*)t != 0.0;
    return false;
}

int Hook_BalancingReady(lua_State* L) {
    int n = g_balReady.original(L);
    if (n == 1 && g_balPending && TopTruthy(L) && InterlockedExchange(&g_balPending, 0)) {
        BalRequest r = g_balReq;
        unsigned want = 0;
        for (int k = 0; k < kBkCount; ++k)
            if (r.ids[k]) want |= 1u << k;
        unsigned left = ApplyBalancing(r, want, false, "IsRaceBalancingManagerReady");
        if (left) {
            Log("balancing: not all records in the manager - memory scan in a worker thread");
            StartBalWorker(r, left, 0);
        }
    }
    return n;
}

// Called by Hook_BalancingSetup with the ids that go to the game.
void PrepareBalancing(uintptr_t mgr, int mode, int d, const uint32_t* ids) {
    InterlockedIncrement(&g_balEvent);
    BalRequest& r = g_balReq;
    r.mode = mode;
    r.diff = d;
    r.mgr = mgr;
    for (int k = 0; k < kBkCount; ++k) r.ids[k] = kBmUses[mode][k] ? ids[k] : 0;
    memcpy(r.values, g_balValues[mode][d], sizeof(r.values));
    InterlockedExchange(&g_balPending, 1);
    if (!g_balReadyHooked) {   // no ready signal: a worker looks for the records while the event loads
        InterlockedExchange(&g_balPending, 0);
        unsigned want = 0;
        for (int k = 0; k < kBkCount; ++k)
            if (r.ids[k]) want |= 1u << k;
        StartBalWorker(r, want, 3000);
    }
}

bool InstallBalancingReadyHook() {
    g_balReady.hook = Hook_BalancingReady;
    bool found = FindRegistration(g_balReady, 0x280000, 0x2A0000) || FindRegistration(g_balReady, 0x100000, 0x2D00000);
    uint8_t op = 0;
    if (!found || !SafeRead(g_base + g_balReady.fnRva, &op, 1) || op != 0xE9) {
        Log("balancing: IsRaceBalancingManagerReady not found as expected - the ini values are written by a worker thread");
        return false;
    }
    if (!Install(g_balReady, kBalReadySlot)) return false;
    Log("balancing: IsRaceBalancingManagerReady hooked (registration site %X)", (unsigned)g_balReady.regRva);
    g_balReadyHooked = true;
    return true;
}
