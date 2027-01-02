// The EQ at the end of each voice's effects, in plain C++. Four bands: a low cut or shelf, two bells, and a high
// shelf or cut. The window draws its curve from the same numbers the sound uses.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>

namespace eq {
struct Band { float hz = 1000, db = 0, q = 1; int slope = 0; bool cut = false; };    // slope: 12, 24 or 48 dB per octave
using Bands = Band[4];

// A cut pushed all the way to its edge is off.
inline bool idle (const Band& b, int i) { return b.cut && (i == 0 ? b.hz <= 20.1f : b.hz >= 19900.0f); }

// One state variable filter stage. Steady while its settings move.
struct Stage {
    float g = 0, k = 1, m0 = 1, m1 = 0, m2 = 0, a1 = 0, a2 = 0, a3 = 0;
    void ready() { a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    float run (float x, float* s) const {
        const float v3 = x - s[1], v1 = a1 * s[0] + a2 * v3, v2 = s[1] + a2 * s[0] + a3 * v3;
        s[0] = 2 * v1 - s[0]; s[1] = 2 * v2 - s[1];
        return m0 * x + m1 * v1 + m2 * v2;
    }
    float gain (float warped) const {    // how much it lets through at tan (pi * hz / sr)
        const std::complex<float> s (0, warped / g);
        return std::abs (m0 + (m1 * s + m2) / (s * s + k * s + 1.0f));
    }
};
inline float warp (float hz, float sr) { return std::tan (3.14159265f * std::min (hz, sr * 0.48f) / sr); }

// Fills in the stages a band needs, and returns how many.
inline int design (const Band& b, int i, float sr, Stage* out) {
    if (idle (b, i)) return 0;
    const float g = warp (b.hz, sr);
    if (b.cut) {
        static const float q[3][4] = { { 0.7071f }, { 0.5412f, 1.3066f }, { 0.5098f, 0.6013f, 0.9f, 2.5629f } };
        const int n = 1 << b.slope;
        for (int s = 0; s < n; ++s) { auto& t = out[s]; t.g = g; t.k = 1 / q[b.slope][s]; if (i == 0) { t.m0 = 1; t.m1 = -t.k; t.m2 = -1; } else { t.m0 = t.m1 = 0; t.m2 = 1; } t.ready(); }
        return n;
    }
    const float a = std::pow (10.0f, b.db / 40); auto& t = out[0];
    if (i == 1 || i == 2) { t.g = g; t.k = 1 / (b.q * a); t.m0 = 1; t.m1 = t.k * (a * a - 1); t.m2 = 0; }
    else {
        t.k = 1 / (0.7071f * b.q);
        if (i == 0) { t.g = g / std::sqrt (a); t.m0 = 1; t.m1 = t.k * (a - 1); t.m2 = a * a - 1; }
        else        { t.g = g * std::sqrt (a); t.m0 = a * a; t.m1 = t.k * (1 - a) * a; t.m2 = 1 - a * a; }
    }
    t.ready(); return 1;
}
// The whole curve at one frequency, in decibels.
inline float curve (const Bands& bands, float hz, float sr) {
    float y = 1; const float w = warp (hz, sr); Stage s[4];
    for (int i = 0; i < 4; ++i) for (int n = design (bands[i], i, sr, s), j = 0; j < n; ++j) y *= s[j].gain (w);
    return 20 * std::log10 (std::max (y, 1.0e-6f));
}

struct Eq {
    Band want[4], now[4]; Stage stage[4][4]; int count[4] {}; float state[2][4][4][2] {};
    float gate = 1; int wait = 0; bool settled = false;
    static bool same (const Band& a, const Band& b, int i) { return a.cut == b.cut && (! a.cut || (a.slope == b.slope && idle (a, i) == idle (b, i))); }
    void jump() { for (int i = 0; i < 4; ++i) now[i] = want[i]; settled = false; gate = 1; wait = 0; }
    void clear() { for (auto& c : state) for (auto& b : c) for (auto& s : b) s[0] = s[1] = 0; }
    void process (float& l, float& r, float on, float sr) {
        // Changing a band's type or slope needs different filters, so the EQ dips out for a few milliseconds while they swap.
        bool swap = false; for (int i = 0; i < 4; ++i) swap = swap || ! same (want[i], now[i], i);
        if (swap) { gate -= 1 / (0.004f * sr); if (gate <= 0) { gate = 0; for (int i = 0; i < 4; ++i) if (! same (want[i], now[i], i)) { now[i] = want[i]; for (auto& c : state) for (auto& s : c[i]) s[0] = s[1] = 0; } wait = 0; } }
        else if (gate < 1) gate = std::min (1.0f, gate + 1 / (0.004f * sr));
        if (--wait <= 0) {
            wait = 8; bool moving = ! settled; settled = true;
            for (int i = 0; i < 4; ++i) {
                auto& n = now[i]; const auto& w = want[i];
                auto ease = [&] (float& a, float b, float close) { if (a == b) return; moving = true; if (std::abs (a - b) < close) a = b; else { a += 0.025f * (b - a); settled = false; } };
                float octave = std::log2 (n.hz); const float goal = std::log2 (w.hz);
                if (n.hz != w.hz) { ease (octave, goal, 0.0005f); n.hz = octave == goal ? w.hz : std::exp2 (octave); if (idle (n, i) != idle (w, i)) n.hz = w.hz; }
                ease (n.db, w.db, 0.005f); ease (n.q, w.q, 0.002f);
            }
            if (moving) for (int i = 0; i < 4; ++i) count[i] = design (now[i], i, sr, stage[i]);
        }
        float x[2] = { l, r };
        for (int i = 0; i < 4; ++i) {
            if (! now[i].cut && now[i].db == 0) { if (count[i] > 0) for (auto& c : state) c[i][0][0] = c[i][0][1] = 0; continue; }
            for (int s = 0; s < count[i]; ++s) for (int c = 0; c < 2; ++c) x[c] = stage[i][s].run (x[c], state[c][i][s]);
        }
        const float amount = on * gate; l += (x[0] - l) * amount; r += (x[1] - r) * amount;
    }
};
}
