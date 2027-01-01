// Squish: snap bends the start of a note, material makes it ring like an object, smear keeps its end hanging.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include "Waves.h"

namespace squish {
using waves::pi2;

// Semitones away from the note, t seconds in. Above 0 drops into pitch, below 0 pops up into it.
inline float snap (float amount, float t) { return 30 * amount * std::fabs (amount) * std::exp (-t / 0.035f); }

// Rubber, plastic, glass, metal. Every overtone is a whole multiple of the note, so it's always in tune.
struct Material {
    float p = 0, age = 0;
    void start() { p = age = 0; }
    float next (float hz, float amount, float sr) {
        static const float ratio[4][4] = { { 1, 2, 3, 4 }, { 1, 3, 4, 6 }, { 1, 4, 6, 10 }, { 2, 5, 9, 13 } };
        static const float ring[4] = { 0.05f, 0.13f, 0.6f, 1.1f }, edge[4] = { 0.25f, 0.55f, 0.6f, 0.85f }, even[4] = { 1.5f, 1.0f, 0.5f, 0.33f };
        const float m = std::fmin (amount, 0.9999f) * 3, f = m - (float) (int) m;
        float y = 0;
        for (int s = 0; s < 2; ++s) {
            const int k = std::min (3, (int) m + s); float level = even[k] * (s ? f : 1 - f);
            for (int n = 0; n < 4; ++n) {
                const float r = ratio[k][n];
                if (r * hz < sr * 0.42f) y += level * std::sin (pi2 * waves::wrap (r * p)) * std::exp (-age * (1 + 0.5f * (float) n) / ring[k]);
                level *= edge[k];
            }
        }
        p = waves::wrap (p + hz / sr); age += 1 / sr;
        return y * std::fmin (1.0f, age / 0.001f);
    }
};

// When a note ends, its last moment hangs as a cloud of grains until the voice plays again.
struct Smear {
    struct Grain { int age = 0, length = 0, at = 0; };
    std::vector<float> line; std::array<Grain, 6> grains {};
    int write = 0, filled = 0, wait = 0; float level = 0, life = 0; bool held = false; uint32_t seed = 991;
    void prepare (float sr) { line.assign ((size_t) (sr * 0.3f), 0.0f); clear(); }
    void clear() { std::fill (line.begin(), line.end(), 0.0f); for (auto& g : grains) g = Grain(); write = filled = wait = 0; level = life = 0; held = false; }
    float random() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (seed >> 8) / 16777216.0f; }
    void noteEnded() { if (! held) { held = true; life = 1; wait = 0; } }
    void noteStarted() { held = false; filled = 0; }
    float next (float x, float amount, float sr) {
        const int n = (int) line.size();
        level += ((held ? amount : 0.0f) - level) / (sr * (held ? 0.03f : 0.008f));
        if (! held || amount <= 0) {
            if (level < 0.001f) level = 0;
            line[(size_t) write] = x; if (++write == n) write = 0;      // only this note's sound is ever used
            filled = std::min (n, filled + 1);
            if (level <= 0) return x;
        }
        life *= 1 - 1 / (sr * (0.4f + 4 * amount));
        if (held && life < 0.0005f) { life = 0; return x; }
        const int length = std::min ((int) (sr * 0.11f), filled / 2);
        if (held && length > 64 && --wait <= 0) {
            wait = length / 4;
            for (auto& g : grains) if (g.age >= g.length) { g.age = 0; g.length = length; g.at = (write - filled + (int) (random() * (float) (filled - length - 1)) + n) % n; break; }
        }
        float y = 0;
        for (auto& g : grains) if (g.age < g.length) { y += (0.5f - 0.5f * std::cos (pi2 * (float) g.age / (float) g.length)) * line[(size_t) ((g.at + g.age) % n)]; ++g.age; }
        return x + y * 0.75f * level * life;
    }
};
}
