// Per-voice effects, in plain C++ so they can be tested without a plugin host.
// Per voice: dry -> drive/fold -> crush -> grains -> echo (cross-fed) -> space (shimmer) -> pan.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace engine {

enum Fx { driveFx, crushFx, grainFx, echoFx, spaceFx, effects };

struct Controls {
    float spread = 0, drift = 0, speed = 0.3f, chaos = 0;
    float drive = 0, fold = 0, bits = 0, rate = 0;
    float gMix = 0, gSize = 0.3f, gScatter = 0.3f, gPitch = 0.5f;
    float dTime = 0.3f, dFeed = 0.4f, dMix = 0, dCross = 0.5f;
    float rSize = 0.6f, rMix = 0, shimmer = 0;
    float on[effects] = { 1, 1, 1, 1, 1 };
};

struct Random {
    uint32_t s = 22222;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) / 16777216.0f; }
};

struct Line {
    std::vector<float> data; int write = 0;
    void resize (int n) { data.assign ((size_t) n, 0.0f); write = 0; }
    void push (float x) { data[(size_t) write] = x; if (++write == (int) data.size()) write = 0; }
    float read (float delay) const {
        const int n = (int) data.size();
        float p = (float) write - std::min (std::max (delay, 1.0f), (float) n - 2.0f);
        if (p < 0) p += (float) n;
        int i = (int) p; const float f = p - (float) i;
        if (i >= n) i -= n;
        const int j = i + 1 == n ? 0 : i + 1;
        return data[(size_t) i] + f * (data[(size_t) j] - data[(size_t) i]);
    }
};

struct Reverb {
    std::array<Line, 4> comb; std::array<Line, 2> pass;
    std::array<int, 4> combLength {}; std::array<int, 2> passLength {};
    std::array<float, 4> low {};
    void prepare (double sr, int offset) {
        const int c[] = { 1557, 1617, 1491, 1422 }, a[] = { 556, 441 };
        for (int i = 0; i < 4; ++i) { combLength[(size_t) i] = (int) ((c[i] + offset) * sr / 44100.0); comb[(size_t) i].resize (combLength[(size_t) i] + 4); }
        for (int i = 0; i < 2; ++i) { passLength[(size_t) i] = (int) ((a[i] + offset) * sr / 44100.0); pass[(size_t) i].resize (passLength[(size_t) i] + 4); }
        low.fill (0);
    }
    float process (float x, float feedback) {
        float sum = 0;
        for (size_t i = 0; i < 4; ++i) {
            const float y = comb[i].read ((float) combLength[i]);
            low[i] += 0.65f * (y - low[i]);
            comb[i].push (x + low[i] * feedback);
            sum += y;
        }
        for (size_t i = 0; i < 2; ++i) {
            const float d = pass[i].read ((float) passLength[i]);
            pass[i].push (sum + d * 0.5f);
            sum = d - sum * 0.5f;
        }
        return sum;
    }
};

struct Grain { float age = 0, length = 0, delay = 0, ratio = 1; };

struct Lane {
    Line grainLine, echoLine, shiftLine;
    std::array<Grain, 8> grains {};
    Reverb left, right;
    Random random;
    float held = 0, holdCount = 0, spawn = 0, echoTime = 0.3f, shimmerBack = 0, shiftPhase = 0;
    float driftNow = 0, driftGoal = 0, driftWait = 0;
    // Chaos state: changes at random moments while chaos is up.
    float eventWait = 0, echoScale = 1, stutterFor = 0; bool reverse = false;
    int stutterAt = 0, stutterLength = 1;
    float pan = 0.5f;
};

struct Rack {
    std::array<Lane, 4> lanes;
    float sr = 44100;
    int route = 0;   // echo goes to: 0 next voice, 1 opposite voice, 2 previous voice

    void prepare (double sampleRate) {
        sr = (float) sampleRate;
        for (int v = 0; v < 4; ++v) {
            auto& l = lanes[(size_t) v];
            l = Lane();
            l.random.s = 1234567u * (uint32_t) (v + 1);
            l.grainLine.resize ((int) (sr * 2)); l.echoLine.resize ((int) (sr * 2.5f)); l.shiftLine.resize ((int) (sr * 0.2f));
            l.left.prepare (sampleRate, v * 11); l.right.prepare (sampleRate, v * 11 + 23);
        }
    }

    void process (const float dry[4], const Controls c[4], float& outL, float& outR, float voiceOut[4]) {
        static const float position[] = { -1.0f, -0.33f, 0.33f, 1.0f };
        static const float jumps[] = { 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
        float echo[4];
        for (int v = 0; v < 4; ++v) {
            auto& l = lanes[(size_t) v];
            const float want = c[v].dTime * l.echoScale;
            l.echoTime += 0.0008f * (want - l.echoTime);
            echo[v] = l.echoLine.read (l.echoTime * sr);
        }
        outL = outR = 0;
        const int from = route == 0 ? 3 : route == 1 ? 2 : 1;
        for (int v = 0; v < 4; ++v) {
            auto& l = lanes[(size_t) v];
            const auto& k = c[v];
            float s = dry[v];

            // Chaos events: echo time jumps, grains flip, short stutters.
            if (--l.eventWait <= 0) {
                l.eventWait = sr * (0.15f + 0.8f * l.random.next());
                const bool hit = l.random.next() < k.chaos;
                l.echoScale = hit ? jumps[(int) (l.random.next() * 4.999f)] : 1.0f;
                l.reverse = hit && l.random.next() < 0.5f;
                if (hit && l.random.next() < 0.5f) {
                    l.stutterLength = (int) (sr * (0.03f + 0.09f * l.random.next()));
                    l.stutterAt = 0; l.stutterFor = (float) l.stutterLength * 4;
                }
            }
            // Voices ring-modulate their neighbour.
            s += s * dry[(v + 3) % 4] * 20.0f * k.chaos;

            const float driveAmount = k.on[driveFx] * k.drive;
            if (driveAmount > 0) {
                const float wet = 0.16f * std::tanh (s * 5.0f * (1.0f + 150.0f * driveAmount * driveAmount));
                s += (wet - s) * std::min (1.0f, driveAmount * 4.0f);
            }
            const float foldAmount = k.on[driveFx] * k.fold;
            if (foldAmount > 0) {
                const float wet = 0.18f * std::sin (s * 8.0f * (1.0f + 10.0f * foldAmount));
                s += (wet - s) * std::min (1.0f, foldAmount * 4.0f);
            }

            if (--l.holdCount <= 0) {
                l.holdCount += 1.0f + 80.0f * k.rate * k.rate;
                const float levels = std::pow (2.0f, 14.0f - 13.0f * k.bits);
                l.held = k.bits > 0.001f ? std::round (s * 3.0f * levels) / (3.0f * levels) : s;
            }
            if (k.bits > 0.001f || k.rate > 0.001f) s += (l.held - s) * k.on[crushFx];

            l.grainLine.push (s);
            const float size = sr * (0.01f + 0.35f * k.gSize);
            if (--l.spawn <= 0) {
                l.spawn = size / 3.0f;
                for (auto& g : l.grains) if (g.age >= g.length) {
                    float semis = std::round (k.gPitch * 24.0f - 12.0f);
                    if (l.random.next() < k.gScatter * 0.5f) semis += l.random.next() < 0.5f ? -12.0f : 12.0f;
                    float ratio = std::pow (2.0f, semis / 12.0f);
                    if (l.reverse) ratio = -ratio;
                    g.age = 0; g.length = size; g.ratio = ratio;
                    g.delay = std::max (0.0f, ratio - 1.0f) * size + 2.0f + l.random.next() * k.gScatter * sr * 0.9f;
                    break;
                }
            }
            float cloud = 0;
            for (auto& g : l.grains) {
                if (g.age >= g.length) continue;
                const float window = 0.5f - 0.5f * std::cos (6.2831853f * g.age / g.length);
                cloud += window * l.grainLine.read (g.delay);
                g.delay += 1.0f - g.ratio; g.age += 1;
            }
            s += (cloud * 0.8f - s) * k.on[grainFx] * k.gMix;

            if (l.stutterFor > 0) {
                --l.stutterFor;
                s = l.grainLine.read ((float) (l.stutterLength - l.stutterAt % l.stutterLength));
                ++l.stutterAt;
            }

            // Echo: its own repeats, blended with another voice's.
            const float back = echo[v] + (echo[(v + from) % 4] - echo[v]) * k.dCross;
            float in = s * k.on[echoFx] + back * 1.15f * k.dFeed;
            in = 0.6f * std::tanh (in / 0.6f);
            l.echoLine.push (in);
            s += echo[v] * 1.5f * k.dMix;

            // Space, with an octave-up shimmer fed back into the reverb.
            const float roomFeed = 0.70f + 0.26f * k.rSize;
            const float roomIn = (s * k.on[spaceFx] + l.shimmerBack) * 0.06f;
            const float roomL = l.left.process (roomIn, roomFeed), roomR = l.right.process (roomIn, roomFeed);
            l.shiftLine.push (0.5f * (roomL + roomR));
            const float span = sr * 0.08f;
            l.shiftPhase += 1.0f / span; if (l.shiftPhase >= 1) l.shiftPhase -= 1;
            float up = 0;
            for (int tap = 0; tap < 2; ++tap) {
                float p = l.shiftPhase + 0.5f * (float) tap; if (p >= 1) p -= 1;
                up += std::sin (3.14159265f * p) * l.shiftLine.read ((1.0f - p) * span + 2.0f);
            }
            l.shimmerBack = 0.12f * std::tanh (up * 3.5f * k.shimmer);

            // Drift: a smooth random walk added to the voice's place in the stereo field.
            if (--l.driftWait <= 0) {
                const float hz = 0.05f + 8.0f * k.speed * k.speed;
                l.driftWait = sr / hz;
                l.driftGoal = l.random.next() * 2.0f - 1.0f;
            }
            l.driftNow += (l.driftGoal - l.driftNow) * std::min (1.0f, (0.05f + 8.0f * k.speed * k.speed) * 4.0f / sr);
            l.pan = std::min (1.0f, std::max (0.0f, 0.5f + 0.5f * (k.spread * position[v] + k.drift * l.driftNow * 1.4f)));

            const float gl = std::sqrt (1.0f - l.pan), gr = std::sqrt (l.pan);
            const float wl = s * gl + roomL * k.rMix * (0.5f + 0.5f * gl);
            const float wr = s * gr + roomR * k.rMix * (0.5f + 0.5f * gr);
            outL += wl; outR += wr;
            voiceOut[v] = 0.5f * (wl + wr);
        }
    }
};
}
