// Checks the effects without a plugin host:  clang++ -std=c++17 -O2 Tests/EngineTest.cpp -o /tmp/engine-test && /tmp/engine-test
#include "../Source/Engine.h"
#include <chrono>
#include <cstdio>
#include <functional>

using namespace engine;
static int failures = 0;
static void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++failures; }
static float saw (int i, int voice) { return (float) (2 * std::fmod (i * 110.0 * (voice + 2) / 2 / 44100, 1.0) - 1) * 0.1f; }

static std::vector<float> run (std::function<void (Controls&)> set, int playing = 44100, int total = 88200, std::function<void (Rack&)> setup = {}) {
    Rack r; r.prepare (44100); if (setup) setup (r);
    Controls c[4]; for (auto& k : c) set (k);
    std::vector<float> out;
    for (int i = 0; i < total; ++i) {
        float d[4], L, R, v[4];
        for (int q = 0; q < 4; ++q) d[q] = i < playing ? saw (i, q) : 0;
        r.process (d, c, L, R, v); out.push_back (L);
    }
    return out;
}
static double rms (const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += x[i] * x[i]; return std::sqrt (s / (double) (b - a)); }

// Steady sine in one voice; counts sudden kinks in its output.
static int clicks (float chaos, float grid, int& lasers, float chaosGrid = 0) {
    Rack r; r.prepare (44100); r.gridLength = grid; r.chaosLength = chaosGrid;
    Controls c[4]; for (auto& k : c) { k.chaos = chaos; k.dMix = 0.6f; k.rMix = 0.3f; k.shimmer = 0.5f; }
    int count = 0, last = -999; float a = 0, b = 0;
    for (int i = 0; i < 882000; ++i) {
        float d[4] = { 0.1f * std::min (1.0f, (float) i / 4000.0f) * std::sin ((float) std::fmod (twoPi * 220.0 * i / 44100, (double) twoPi)), 0, 0, 0 }, L, R, v[4];
        r.process (d, c, L, R, v);
        if (std::abs (v[0] - 2 * b + a) > 0.006f && i - last > 200) { ++count; last = i; }
        a = b; b = v[0];
    }
    lasers = r.lasers;
    return count;
}

int main() {
    const auto dry = run ([] (Controls&) {});
    auto changes = [&] (const char* name, std::function<void (Controls&)> set) {
        auto o = run (set); double diff = 0, ref = 0;
        for (size_t i = 0; i < o.size(); ++i) { diff += (o[i] - dry[i]) * (o[i] - dry[i]); ref += dry[i] * dry[i]; }
        char text[96]; const double amount = 100 * std::sqrt (diff / ref);
        std::snprintf (text, sizeof text, "%s changes the sound (%.0f%%)", name, amount); check (amount > 8, text);
    };
    changes ("drive", [] (Controls& k) { k.drive = 0.5f; });     changes ("fold", [] (Controls& k) { k.fold = 0.5f; });
    changes ("bits", [] (Controls& k) { k.bits = 0.6f; });       changes ("rate", [] (Controls& k) { k.rate = 0.5f; });
    changes ("chorus", [] (Controls& k) { k.chMix = 0.6f; });    changes ("flanger", [] (Controls& k) { k.flMix = 0.6f; });
    changes ("grain", [] (Controls& k) { k.gMix = 0.7f; });      changes ("echo", [] (Controls& k) { k.dMix = 0.5f; });
    changes ("space", [] (Controls& k) { k.rMix = 0.5f; });
    const auto room = run ([] (Controls& k) { k.rMix = 0.5f; }), shim = run ([] (Controls& k) { k.rMix = 0.5f; k.shimmer = 0.8f; });
    double d = 0; for (size_t i = 22050; i < 44100; ++i) d += (shim[i] - room[i]) * (shim[i] - room[i]);
    check (std::sqrt (d / 22050) / rms (room, 22050, 44100) > 0.03, "shimmer is audible over plain space");

    bool dies = true;
    for (float size : { 0.3f, 0.6f, 0.9f, 1.0f }) for (float amount : { 0.4f, 0.8f, 1.0f })
        dies = dies && rms (run ([&] (Controls& k) { k.rMix = 1; k.rSize = size; k.shimmer = amount; }, 176400, 44100 * 15), 44100 * 14, 44100 * 15) < 0.0005;
    check (dies, "shimmer always dies away");

    int lasers = 0;
    for (float chaos : { 0.3f, 0.6f, 0.84f, 1.0f }) for (float grid : { 0.0f, 5512.5f }) {
        const int n = clicks (chaos, grid, lasers);
        char text[96]; std::snprintf (text, sizeof text, "chaos %.0f%%%s: %d clicks, %d lasers in 20 s", chaos * 100, grid > 0 ? " synced" : "", n, lasers);
        check (n == 0 && (chaos > 0.85f ? lasers > 0 && lasers < 20 : lasers == 0), text);
    }

    for (float length : { 2756.25f, 5512.5f, 22050.0f }) { const int n = clicks (1.0f, 0, lasers, length); char text[96]; std::snprintf (text, sizeof text, "chaos on a %.0f-sample grid: %d clicks", length, n); check (n == 0, text); }

    // Everything on full, then everything on full while the sound is cleared.
    bool finite = true; Rack r; r.prepare (48000); Controls c[4];
    for (auto& k : c) { k.spread = k.drift = k.speed = k.chaos = k.drive = k.fold = k.bits = k.rate = k.chMix = k.chRate = k.flMix = k.flRate = 1;
                        k.gMix = k.gSize = k.gScatter = k.gPitch = k.dFeed = k.dMix = k.dCross = k.rSize = k.rMix = k.shimmer = k.chWidth = k.flWidth = k.gSpray = 1; k.dTime = 1.5f; }
    const auto start = std::chrono::steady_clock::now(); float L = 0, R = 0, v[4];
    for (int i = 0; i < 480000; ++i) { float in[4]; for (int q = 0; q < 4; ++q) in[q] = saw (i, q); r.process (in, c, L, R, v); finite = finite && std::isfinite (L) && std::isfinite (R); }
    const double cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() * 10;
    char text[96]; std::snprintf (text, sizeof text, "everything on full stays finite (%.1f%% CPU)", cpu); check (finite && cpu < 25, text);
    r.clear(); float in[4] {}; float peak = 0;
    for (int i = 0; i < 48000; ++i) { r.process (in, c, L, R, v); peak = std::max (peak, std::abs (L)); }
    check (peak < 0.0001f, "kill tails silences everything");
    std::printf ("%d failed\n", failures);
    return failures;
}
