// coll.h - map collision for the safe cop respawn / stuck-cop watchdog (helper v55).
// A port of the HP2010 helper's world.cpp (itself copied from the Cop Spawn Map tool) without the C++ standard
// library, because this helper links only against msvcrt.dll. Only the parts the cop placement needs are kept:
// PolygonSoupList loading, a 16 m grid, ground hits, the spot check (ground, footprint, obstacle clearance) and the
// road direction. Traffic lanes, roof and the tool's messages are left out.
//
// Remastered PolygonSoupList (resource type 0x60 in SEACREST\TRK_UNIT<n>_GR.BNDL), 64-bit layout:
//   +0x00 vec4 min, +0x10 vec4 max (world bounds), +0x20 u64 soup pointer table, +0x28 u64 (bounding box table,
//   not used), +0x30 u32 soup count, +0x34 u32 data size.
//   soup: +0x00 u64 polys, +0x08 u64 vertices, +0x10 u16 size, +0x12 i8 cell x, y, z, +0x15 u8 quads,
//         +0x16 u8 polys, +0x17 u8 vertices.
//   vertex: 3 x u16, world = cell * 500 + u * 1000/65535 (as HP2010).
//   poly (12 bytes): u32 tag (low 16 bits = surface, low byte = class), 4 x u8 vertex index (0xFF = triangle;
//   quads in strip order 0,1,3,2), 4 bytes edge data.
// HP2010 has the same data with 32-bit pointers (table +0x20, count +0x28; soup cell at +10, counts at +13..+15).
// Checked against both staged units: the vertex bounds equal the header bounds, every index is in range.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace coll {

// Growable array of plain data (malloc / realloc; zero-initialised as a global, or with = {}).
template <class T>
struct Vec {
    T* p;
    size_t n, cap;
    bool reserve(size_t c) {
        if (c <= cap) return true;
        size_t nc = cap ? cap * 2 : 64;
        if (nc < c) nc = c;
        T* q = (T*)realloc(p, nc * sizeof(T));
        if (!q) return false;
        p = q;
        cap = nc;
        return true;
    }
    bool push(const T& v) {
        if (!reserve(n + 1)) return false;
        p[n++] = v;
        return true;
    }
    bool resize(size_t c) {
        if (!reserve(c)) return false;
        n = c;
        return true;
    }
    void clear() { n = 0; }
    void release() { free(p); p = nullptr; n = cap = 0; }
    T& operator[](size_t i) { return p[i]; }
    const T& operator[](size_t i) const { return p[i]; }
    size_t size() const { return n; }
    bool empty() const { return n == 0; }
};

static inline float Absf(float x) { return x < 0 ? -x : x; }
static inline float Minf(float a, float b) { return a < b ? a : b; }
static inline float Maxf(float a, float b) { return a > b ? a : b; }
static inline float Sqrtf(float x) { return (float)sqrt((double)x); }

static inline bool SurfIsRoad(uint16_t s) { uint8_t c = s & 0xFF; return c == 0x01 || c == 0x03; }

struct Tri { uint32_t i[3]; uint16_t surf; };
struct Hit { float y; uint32_t tri; };

struct World {
    Vec<float> v;       // x, y, z per vertex
    Vec<Tri> tris;
    Vec<float> ny;      // |normal.y| per triangle
    Vec<uint32_t> cellStart, cellTris, stamp;
    uint32_t stampId;
    float mn[3], mx[3];
    float cell, gx0, gz0;
    int gw, gh;

    void reset() {
        v.clear(); tris.clear(); ny.clear(); cellStart.clear(); cellTris.clear(); stamp.clear();
        stampId = 0; gw = gh = 0;
        for (int k = 0; k < 3; ++k) { mn[k] = 1e30f; mx[k] = -1e30f; }
    }
    const float* vert(uint32_t i) const { return &v.p[3 * (size_t)i]; }
    int cellX(float x) const { int c = (int)((x - gx0) / cell); return c < 0 ? 0 : (c >= gw ? gw - 1 : c); }
    int cellZ(float z) const { int c = (int)((z - gz0) / cell); return c < 0 ? 0 : (c >= gh ? gh - 1 : c); }

    // Appends a Remastered (64-bit) PolygonSoupList. false = malformed (nothing of it is kept).
    bool addPsl(const uint8_t* b, size_t n) {
        const float G = 1000.f / 65535.f;
        if (n < 0x38) return false;
        uint64_t sp; uint32_t cnt;
        memcpy(&sp, b + 0x20, 8);
        memcpy(&cnt, b + 0x30, 4);
        if (sp + 8ull * cnt > n) return false;
        size_t v0 = v.size(), t0 = tris.size();
        for (uint32_t k = 0; k < cnt; ++k) {
            uint64_t s;
            memcpy(&s, b + sp + 8ull * k, 8);
            if (s + 0x18 > n) goto bad;
            uint64_t pp, vp;
            memcpy(&pp, b + s, 8);
            memcpy(&vp, b + s + 8, 8);
            int cx = (int8_t)b[s + 0x12], cy = (int8_t)b[s + 0x13], cz = (int8_t)b[s + 0x14];
            unsigned np = b[s + 0x16], nv = b[s + 0x17];
            if (vp + 6ull * nv > n || pp + 12ull * np > n) goto bad;
            uint32_t base = (uint32_t)(v.size() / 3);
            if (!v.reserve(v.size() + 3 * (size_t)nv)) goto bad;
            for (unsigned i = 0; i < nv; ++i) {
                uint16_t q[3];
                memcpy(q, b + vp + 6 * i, 6);
                float p[3] = {cx * 500.f + q[0] * G, cy * 500.f + q[1] * G, cz * 500.f + q[2] * G};
                for (int a = 0; a < 3; ++a) {
                    v.push(p[a]);
                    if (p[a] < mn[a]) mn[a] = p[a];
                    if (p[a] > mx[a]) mx[a] = p[a];
                }
            }
            for (unsigned i = 0; i < np; ++i) {
                const uint8_t* o = b + pp + 12 * i;
                uint32_t tag;
                memcpy(&tag, o, 4);
                uint16_t surf = (uint16_t)(tag & 0xFFFF);
                const uint8_t* id = o + 4;
                bool quad = id[3] != 0xFF;
                if (id[0] >= nv || id[1] >= nv || id[2] >= nv || (quad && id[3] >= nv)) goto bad;
                // quads are stored in strip order: polygon = v0, v1, v3, v2
                Tri t1 = {{base + id[0], base + id[1], base + (quad ? id[3] : id[2])}, surf};
                if (!tris.push(t1)) goto bad;
                if (quad) {
                    Tri t2 = {{base + id[0], base + id[3], base + id[2]}, surf};
                    if (!tris.push(t2)) goto bad;
                }
            }
        }
        for (size_t t = ny.size(); t < tris.size(); ++t) {
            const float *a = vert(tris[t].i[0]), *bb = vert(tris[t].i[1]), *c = vert(tris[t].i[2]);
            float e1[3] = {bb[0] - a[0], bb[1] - a[1], bb[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            float nx = e1[1] * e2[2] - e1[2] * e2[1], nyv = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
            float L = Sqrtf(nx * nx + nyv * nyv + nz * nz);
            if (!ny.push(L > 1e-9f ? Absf(nyv) / L : 0.f)) goto bad;
        }
        return true;
    bad:
        v.resize(v0);
        tris.resize(t0);
        ny.resize(t0);
        return false;
    }

    template <class F>
    void triRange(uint32_t t, F f) const {
        const float *a = vert(tris[t].i[0]), *b = vert(tris[t].i[1]), *c = vert(tris[t].i[2]);
        int x0 = cellX(Minf(a[0], Minf(b[0], c[0]))), x1 = cellX(Maxf(a[0], Maxf(b[0], c[0])));
        int z0 = cellZ(Minf(a[2], Minf(b[2], c[2]))), z1 = cellZ(Maxf(a[2], Maxf(b[2], c[2])));
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) f((size_t)z * gw + x);
    }

    bool buildGrid(float cellSize = 16.f) {
        cell = cellSize;
        gw = gh = 0;
        if (tris.empty()) return false;
        gx0 = mn[0] - 1;
        gz0 = mn[2] - 1;
        int w = (int)((mx[0] - gx0) / cell) + 2, h = (int)((mx[2] - gz0) / cell) + 2;
        size_t nc = (size_t)w * h;
        if (!cellStart.resize(nc + 1)) return false;
        memset(cellStart.p, 0, (nc + 1) * sizeof(uint32_t));
        gw = w;
        gh = h;
        for (uint32_t t = 0; t < tris.size(); ++t) triRange(t, [&](size_t c) { cellStart[c + 1]++; });
        for (size_t c = 0; c < nc; ++c) cellStart[c + 1] += cellStart[c];
        Vec<uint32_t> fill = {};
        if (!cellTris.resize(cellStart[nc]) || !fill.resize(nc)) { fill.release(); gw = gh = 0; return false; }
        memcpy(fill.p, cellStart.p, nc * sizeof(uint32_t));
        for (uint32_t t = 0; t < tris.size(); ++t) triRange(t, [&](size_t c) { cellTris[fill[c]++] = t; });
        fill.release();
        if (!stamp.resize(tris.size())) { gw = gh = 0; return false; }
        memset(stamp.p, 0, tris.size() * sizeof(uint32_t));
        stampId = 0;
        return true;
    }

    // Calls f(triIndex) once for every triangle whose cell overlaps the rectangle.
    template <class F>
    void forTrisInRect(float x0, float z0, float x1, float z1, F f) {
        if (gw == 0) return;
        if (++stampId == 0) { memset(stamp.p, 0, stamp.size() * sizeof(uint32_t)); stampId = 1; }
        int cx0 = cellX(x0), cx1 = cellX(x1), cz0 = cellZ(z0), cz1 = cellZ(z1);
        for (int cz = cz0; cz <= cz1; ++cz)
            for (int cx = cx0; cx <= cx1; ++cx) {
                size_t c = (size_t)cz * gw + cx;
                for (uint32_t k = cellStart[c]; k < cellStart[c + 1]; ++k) {
                    uint32_t t = cellTris[k];
                    if (stamp[t] != stampId) { stamp[t] = stampId; f(t); }
                }
            }
    }

    // Height of triangle t at (x, z); false if (x, z) is outside its projection.
    bool triHeight(uint32_t t, float x, float z, float& y) const {
        const float *a = vert(tris[t].i[0]), *b = vert(tris[t].i[1]), *c = vert(tris[t].i[2]);
        float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
        if (Absf(d) < 1e-6f) return false;
        float l1 = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d;
        float l2 = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
        float l3 = 1.f - l1 - l2;
        const float e = -1e-5f;
        if (l1 < e || l2 < e || l3 < e) return false;
        y = l1 * a[1] + l2 * b[1] + l3 * c[1];
        return true;
    }

    // Surfaces crossing the vertical line at (x, z), highest first; returns the count (at most maxN kept).
    int groundHits(float x, float z, Hit* out, int maxN) {
        int n = 0;
        forTrisInRect(x, z, x, z, [&](uint32_t t) {
            if (ny[t] < 0.02f) return;  // vertical faces have no height at a point
            float y;
            if (!triHeight(t, x, z, y)) return;
            // insertion, highest first (as std::sort by y descending)
            int i;
            if (n < maxN) i = n++;
            else if (out[maxN - 1].y >= y) return;  // full: drop the lowest
            else i = maxN - 1;
            while (i > 0 && out[i - 1].y < y) { out[i] = out[i - 1]; --i; }
            out[i].y = y;
            out[i].tri = t;
        });
        return n;
    }
};

// ---------------------------------------------------------------- 2D geometry (as world.cpp)
struct V2 { float x, z; };
static inline float Dot2(V2 a, V2 b) { return a.x * b.x + a.z * b.z; }
static inline V2 ClosestOnSeg(V2 p, V2 a, V2 b) {
    V2 ab = {b.x - a.x, b.z - a.z};
    float L = Dot2(ab, ab);
    V2 ap = {p.x - a.x, p.z - a.z};
    float t = L > 1e-12f ? Dot2(ap, ab) / L : 0.f;
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    V2 r = {a.x + ab.x * t, a.z + ab.z * t};
    return r;
}
static inline float Dist2(V2 a, V2 b) { float dx = a.x - b.x, dz = a.z - b.z; return dx * dx + dz * dz; }

static bool Separated(const V2* A, int na, const V2* B, int nb, V2 axis) {
    float amin = 1e30f, amax = -1e30f, bmin = 1e30f, bmax = -1e30f;
    for (int i = 0; i < na; ++i) { float d = Dot2(A[i], axis); amin = Minf(amin, d); amax = Maxf(amax, d); }
    for (int i = 0; i < nb; ++i) { float d = Dot2(B[i], axis); bmin = Minf(bmin, d); bmax = Maxf(bmax, d); }
    return amax < bmin || bmax < amin;
}

// Do the convex polygons A (rectangle) and B (1..n points) overlap? Separating axis test.
static bool ConvexOverlap(const V2* A, int na, const V2* B, int nb) {
    for (int i = 0; i < na; ++i) {
        V2 e = {A[(i + 1) % na].x - A[i].x, A[(i + 1) % na].z - A[i].z};
        V2 ax = {-e.z, e.x};
        if (Separated(A, na, B, nb, ax)) return false;
    }
    if (nb >= 2) {
        for (int i = 0; i < nb; ++i) {
            V2 e = {B[(i + 1) % nb].x - B[i].x, B[(i + 1) % nb].z - B[i].z};
            if (Dot2(e, e) < 1e-12f) continue;
            V2 ax = {-e.z, e.x};
            if (Separated(A, na, B, nb, ax)) return false;
        }
    }
    return true;
}

// Distance between polygon A and polygon B (0 = overlapping).
static float PolyDistance(const V2* A, int na, const V2* B, int nb) {
    if (ConvexOverlap(A, na, B, nb)) return 0.f;
    float best = 1e30f;
    for (int i = 0; i < na; ++i) {
        V2 a0 = A[i], a1 = A[(i + 1) % na];
        for (int j = 0; j < nb; ++j) {
            V2 b0 = B[j], b1 = B[(j + 1) % nb];
            best = Minf(best, Dist2(a0, ClosestOnSeg(a0, b0, b1)));
            best = Minf(best, Dist2(b0, ClosestOnSeg(b0, a0, a1)));
            if (nb == 1) continue;
            best = Minf(best, Dist2(a1, ClosestOnSeg(a1, b0, b1)));
            best = Minf(best, Dist2(b1, ClosestOnSeg(b1, a0, a1)));
        }
    }
    return Sqrtf(best);
}

// Clip triangle t to lo <= y <= hi; returns the clipped polygon's (x, z) points.
static int ClipBand(const World& w, uint32_t t, float lo, float hi, V2* out) {
    float P[8][3], Q[8][3];
    int n = 3;
    for (int k = 0; k < 3; ++k) memcpy(P[k], w.vert(w.tris[t].i[k]), 12);
    for (int pass = 0; pass < 2 && n; ++pass) {
        float lim = pass == 0 ? lo : hi;
        bool keepAbove = pass == 0;
        int m = 0;
        for (int i = 0; i < n; ++i) {
            const float* a = P[i];
            const float* b = P[(i + 1) % n];
            bool ain = keepAbove ? a[1] >= lim : a[1] <= lim;
            bool bin = keepAbove ? b[1] >= lim : b[1] <= lim;
            if (ain) memcpy(Q[m++], a, 12);
            if (ain != bin) {
                float s = (lim - a[1]) / (b[1] - a[1]);
                Q[m][0] = a[0] + (b[0] - a[0]) * s;
                Q[m][1] = lim;
                Q[m][2] = a[2] + (b[2] - a[2]) * s;
                ++m;
            }
        }
        n = m;
        memcpy(P, Q, sizeof(float) * 3 * m);
    }
    for (int i = 0; i < n; ++i) { out[i].x = P[i][0]; out[i].z = P[i][2]; }
    return n;
}

// ---------------------------------------------------------------- spot check (world.cpp checkSpot, cut down)
struct Check {
    bool ground;
    float gy;
    uint16_t surf;
    int fpGround, fpSamples;
    float clearance;  // m; 0 = overlapping
};

static const int kMaxHits = 32;

// The car (4.8 x 2.0 m) at (x, y, z) facing (dx, dz). The ground is the surface nearest y; obstacles are the steep
// surfaces (|n.y| < 0.5) in the band 0.25-2 m above it (kerbs don't count); clearance is measured up to 3 m.
static Check CheckSpot(World& w, float x, float y, float z, float dx, float dz) {
    const float carLen = 4.8f, carWid = 2.0f, warnClear = 0.3f,  // warnClear as the HP2010 respawn sets it (search reach)
                bandLo = 0.25f, bandHi = 2.0f;
    Check c;
    memset(&c, 0, sizeof c);
    c.clearance = 1e9f;
    Hit hits[kMaxHits];
    int nh = w.groundHits(x, z, hits, kMaxHits);
    if (!nh) return c;
    Hit h = hits[0];
    for (int i = 0; i < nh; ++i) if (Absf(hits[i].y - y) < Absf(h.y - y)) h = hits[i];
    c.ground = true;
    c.gy = h.y;
    c.surf = w.tris[h.tri].surf;
    float fx = dx, fz = dz, L = Sqrtf(fx * fx + fz * fz);
    if (L < 1e-6f) { fx = 0; fz = 1; } else { fx /= L; fz /= L; }
    float rx = fz, rz = -fx;
    float hl = carLen * 0.5f, hw = carWid * 0.5f;
    V2 rect[4] = {{x + fx * hl + rx * hw, z + fz * hl + rz * hw}, {x + fx * hl - rx * hw, z + fz * hl - rz * hw},
                  {x - fx * hl - rx * hw, z - fz * hl - rz * hw}, {x - fx * hl + rx * hw, z - fz * hl + rz * hw}};
    // footprint: 3 x 3 samples over the car rectangle
    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b) {
            float px = x + fx * hl * a * 0.95f + rx * hw * b * 0.95f, pz = z + fz * hl * a * 0.95f + rz * hw * b * 0.95f;
            Hit hh[kMaxHits];
            int n = w.groundHits(px, pz, hh, kMaxHits);
            c.fpSamples++;
            for (int i = 0; i < n; ++i)
                if (Absf(hh[i].y - c.gy) < 1.0f) { c.fpGround++; break; }
        }
    // obstacles: steep surfaces within the body's height band
    float reach = hl + hw + warnClear + 1.f;
    float lo = c.gy + bandLo, hi = c.gy + bandHi;
    w.forTrisInRect(x - reach, z - reach, x + reach, z + reach, [&](uint32_t t) {
        if (w.ny[t] >= 0.5f) return;
        V2 poly[8];
        int n = ClipBand(w, t, lo, hi, poly);
        if (n == 0) return;
        float d = PolyDistance(rect, 4, poly, n);
        if (d < c.clearance) c.clearance = d;
    });
    return c;
}

// Distance one can travel from (x, y, z) along (dx, dz) while staying on road surface (following slopes).
static float RoadRun(World& w, float x, float y, float z, float dx, float dz, float maxLen) {
    const float step = 1.f;
    float cy = y;
    for (float d = step; d <= maxLen; d += step) {
        Hit hits[kMaxHits];
        int n = w.groundHits(x + dx * d, z + dz * d, hits, kMaxHits);
        const Hit* best = nullptr;
        for (int i = 0; i < n; ++i)
            if (Absf(hits[i].y - cy) < 1.5f && (!best || Absf(hits[i].y - cy) < Absf(best->y - cy))) best = &hits[i];
        if (!best || !SurfIsRoad(w.tris[best->tri].surf)) return d - step;
        cy = best->y;
    }
    return maxLen;
}

// The road direction at (x, y, z): where a car can travel furthest on road surface both ways; signed like (dx, dz).
static bool RoadDirection(World& w, float x, float y, float z, float& dx, float& dz) {
    const float maxLen = 30.f;
    auto score = [&](float deg) {
        float a = deg / 57.29578f, ex = (float)sin(a), ez = (float)cos(a);
        return RoadRun(w, x, y, z, ex, ez, maxLen) + RoadRun(w, x, y, z, -ex, -ez, maxLen);
    };
    float best = -1, bestDeg = 0;
    for (float deg = 0; deg < 180; deg += 3) { float s = score(deg); if (s > best) { best = s; bestDeg = deg; } }
    float lo = bestDeg, hi = bestDeg;
    for (float deg = bestDeg - 3; deg >= bestDeg - 60; deg -= 0.5f) { if (score(deg) >= best) lo = deg; else break; }
    for (float deg = bestDeg + 0.5f; deg <= bestDeg + 60; deg += 0.5f) {
        float s = score(deg);
        if (s > best) { best = s; lo = hi = deg; } else if (s >= best) hi = deg; else break;
    }
    if (best < 8.f) return false;
    float deg = (lo + hi) * 0.5f, a = deg / 57.29578f;
    float ox = (float)sin(a), oz = (float)cos(a);
    if (ox * dx + oz * dz < 0) { ox = -ox; oz = -oz; }
    dx = ox;
    dz = oz;
    return true;
}

}  // namespace coll
