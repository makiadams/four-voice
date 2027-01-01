// The sound sources, in plain C++. Bend (0 to 1) does something different on each one.
#pragma once
#include <cmath>
#include <cstdint>
namespace waves {
enum Type { saw, sine, triangle, square, pulse, bowed, glass, throat, count };
static const char* const name[count] = { "saw", "sine", "triangle", "square", "pulse", "bowed", "glass", "throat" };
constexpr float pi2 = 6.2831853f;
inline float wrap (float p) { return p - std::floor (p); }
inline float blep (float p, float d) {
    if (p < d) { p /= d; return p + p - p * p - 1; }
    if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; }
    return 0;
}
inline float cleanSaw (float p, float d) { return 2 * p - 1 - blep (p, d); }
inline float mix (float a, float b, float t) { return a + (b - a) * t; }
struct Filter {   // state variable filter
    float a = 0, b = 0, low = 0, band = 0;
    void run (float x, float hz, float q, float sr) {
        const float g = std::tan (3.14159265f * std::fmin (hz, sr * 0.45f) / sr), k = 1 / q, d = 1 / (1 + g * (g + k));
        const float v1 = d * (a + g * (x - b)), v2 = b + g * v1;
        a = 2 * v1 - a; b = 2 * v2 - b; low = v2; band = v1 * k;
    }
};
struct Source {
    float p = 0, p2 = 0, slow = 0, age = 0, tone = 0; uint32_t seed = 22222; Filter f[3];
    void start() { p = 0; p2 = 0.37f; age = 0; tone = 0; for (auto& x : f) x = Filter(); }
    float noise() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (seed >> 8) / 8388608.0f - 1; }
    float next (int type, float hz, float bend, float sr) {
        const float d = hz / sr; float y = 0;
        slow = wrap (slow + 0.31f / sr); age += 1 / sr;
        if (type == sine) {        // pure, then reedy
            y = std::sin (pi2 * p + 1.7f * bend * std::sin (pi2 * p));
            p = wrap (p + d); return 0.8f * y;
        }
        if (type == triangle) {    // leans over towards a saw
            const float top = 0.5f - 0.42f * bend;
            y = p < top ? 2 * p / top - 1 : 1 - 2 * (p - top) / (1 - top);
            p = wrap (p + d); return 0.95f * y;
        }
        if (type == square) {      // brings in a second square an octave down
            y = cleanSaw (p, d) - cleanSaw (wrap (p + 0.5f), d);
            const float under = cleanSaw (p2, d * 0.5f) - cleanSaw (wrap (p2 + 0.5f), d * 0.5f);
            p = wrap (p + d); p2 = wrap (p2 + d * 0.5f); return 0.55f * ((1 - 0.35f * bend) * y + 0.6f * bend * under);
        }
        if (type == bowed) {
            // Two strings a hair apart. The bow's position cancels harmonics: hollow at 0, nasal at 1.
            const float at = 0.5f - 0.36f * bend * bend + 0.012f * std::sin (pi2 * slow);
            const float d1 = d * 1.0014f, d2 = d / 1.0014f;
            y = 0.5f * (cleanSaw (p, d1) - cleanSaw (wrap (p + at), d1) + cleanSaw (p2, d2) - cleanSaw (wrap (p2 + at), d2));
            p = wrap (p + d1); p2 = wrap (p2 + d2);
            f[0].run (noise(), hz * 4, 1.2f, sr); y += f[0].band * (0.05f + 0.12f * bend);          // rosin
            tone += (1 - std::exp (-pi2 * std::fmin (hz * (4.5f + 14.0f * bend), sr * 0.4f) / sr)) * (y - tone);
            f[1].run (tone, hz, 0.8f, sr); f[2].run (tone, 850, 1.6f, sr);                          // thin the note's core, open the throat of it
            return 0.95f * (tone - 0.42f * f[1].band + 0.6f * f[2].band);
        }
        if (type == pulse) {
            const float w = 0.5f - 0.43f * bend;
            y = cleanSaw (p, d) - cleanSaw (wrap (p + w), d);
            p = wrap (p + d); return y * mix (0.55f, 1.0f, bend);
        }
        if (type == glass) {
            // FM bell. Overtones are whole multiples of the note, so it stays in tune at any bend. The strike is bright, then settles. Kept tame high up so it can't alias.
            const float room = std::fmax (0.0f, std::fmin (1.0f, (sr * 0.45f / hz - 1) / 12));
            const float index = (0.5f + 3.2f * bend) * (0.25f + 0.75f * std::exp (-age * 2.2f)) * room;
            y = std::sin (pi2 * p + index * ((1 - 0.45f * bend) * std::sin (pi2 * wrap (3 * p)) + 0.3f * bend * std::sin (pi2 * wrap (7 * p)))) + 0.25f * std::sin (pi2 * wrap (2 * p)) * std::exp (-age * 1.2f);
            p = wrap (p + d); return 0.78f * y;
        }
        if (type == throat) {
            static const float form[3][3] = { { 730, 1090, 2440 }, { 270, 2290, 3010 }, { 300, 870, 2240 } };   // ah ee oo
            const int i = bend < 0.5f ? 0 : 1; const float t = bend * 2 - (float) i;
            static const float gain[3] = { 1.0f, 0.75f, 0.35f };
            const float s = cleanSaw (p, d) + 0.04f * noise();
            for (int k = 0; k < 3; ++k) { f[k].run (s, form[i][k] * std::pow (form[i + 1][k] / form[i][k], t), 5.0f + 2 * (float) k, sr); y += gain[k] * f[k].band; }
            p = wrap (p + d); return 1.5f * y + 0.25f * s;
        }
        const float knee = 0.5f - 0.4f * bend, mid = 0.5f + 0.4f * bend;     // saw
        y = 2 * (p < knee ? p * mid / knee : mid + (p - knee) * (1 - mid) / (1 - knee)) - 1 - (mid - knee);
        p = wrap (p + d); return y;
    }
};
}
