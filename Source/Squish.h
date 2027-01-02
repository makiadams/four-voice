// Squish: snap bends the start of a note, material makes it ring like an object, blur smudges it. And the LFO.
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
// The strike rings off quickly and leaves a body that lasts as long as the note does; the envelope shapes it all.
struct Material {
    float p = 0, age = 0;
    void start() { p = age = 0; }
    float next (float hz, float amount, float sr) {
        static const float ratio[4][4] = { { 1, 2, 3, 4 }, { 1, 3, 4, 6 }, { 1, 4, 6, 10 }, { 2, 5, 9, 13 } };
        static const float ring[4] = { 0.05f, 0.13f, 0.6f, 1.1f }, edge[4] = { 0.25f, 0.55f, 0.6f, 0.85f }, even[4] = { 1.5f, 1.0f, 0.5f, 0.33f };
        static const float body[4] = { 0.75f, 0.62f, 0.55f, 0.55f };
        const float m = std::fmin (amount, 0.9999f) * 3, f = m - (float) (int) m;
        float y = 0;
        for (int s = 0; s < 2; ++s) {
            const int k = std::min (3, (int) m + s); float level = even[k] * (s ? f : 1 - f);
            for (int n = 0; n < 4; ++n) {
                const float r = ratio[k][n];
                if (r * hz < sr * 0.42f) y += level * std::sin (pi2 * waves::wrap (r * p)) * (body[n] + (1 - body[n]) * std::exp (-age * (1 + 0.5f * (float) n) / ring[k]));
                level *= edge[k];
            }
        }
        p = waves::wrap (p + hz / sr); age += 1 / sr;
        return y * std::fmin (1.0f, age / 0.001f);
    }
};

// Blur: six short delays in a row that let every pitch through equally but at different times, so each hit spreads
// out into a haze. At full it takes about 121 ms to get through.
struct Blur {
    static constexpr int stages = 6;
    std::vector<float> line[stages]; int write = 0, size = 0; float scale = 0;
    void prepare (float sr) { size = (int) (sr * 0.05f) + 8; for (auto& l : line) l.assign ((size_t) size, 0.0f); write = 0; scale = 0; }
    void clear() { for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f); }
    void jump (float amount) { scale = amount; }
    float next (float x, float amount, float sr) {
        static const float length[stages] = { 0.0353f, 0.0271f, 0.0217f, 0.0163f, 0.0119f, 0.0087f };
        const float move = 0.0008f * (amount - scale), most = 2.0f / sr;
        scale += std::fmin (most, std::fmax (-most, move)); if (amount <= 0 && scale < 0.0004f) scale = 0;
        const float wet = std::fmin (1.0f, scale * 25), g = 0.62f * std::fmin (1.0f, scale * 6);
        float y = x;
        for (int i = 0; i < stages; ++i) {
            auto& l = line[i]; const float d = 1 + scale * length[i] * sr; const int whole = (int) d; const float f = d - (float) whole;
            int a = write - whole; if (a < 0) a += size; const int b = a == 0 ? size - 1 : a - 1;
            const float old = l[(size_t) a] * (1 - f) + l[(size_t) b] * f, in = y + g * old;
            l[(size_t) write] = in; y = old - g * in;
        }
        if (++write == size) write = 0;
        return wet > 0 ? x + (y - x) * wet : x;
    }
};

// A slow wave from -1 to 1: sine, triangle, saw, square or random steps.
enum Shape { lfoSine, lfoTriangle, lfoSaw, lfoSquare, lfoRandom, shapes };
static const char* const shapeName[shapes] = { "sine", "triangle", "saw", "square", "random" };
struct Lfo {
    float phase = 0, step = 0; int half = -1; uint32_t seed = 4242;
    void start() { phase = 0; half = -1; }
    float next (int shape, float hz, float sr) {
        const int h = phase < 0.5f ? 0 : 1;
        if (h != half) { half = h; seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; step = (float) (seed >> 8) / 8388608.0f - 1; }
        const float u = phase; phase = waves::wrap (phase + hz / sr);
        return shape == lfoSine ? std::sin (pi2 * u) : shape == lfoTriangle ? (u < 0.25f ? 4 * u : u < 0.75f ? 2 - 4 * u : 4 * u - 4)
             : shape == lfoSaw ? 2 * u - 1 : shape == lfoSquare ? (u < 0.5f ? 1.0f : -1.0f) : step;
    }
};
}
