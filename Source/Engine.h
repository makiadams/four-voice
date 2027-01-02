// Per-voice effects, in plain C++ so they can be tested without a plugin host.
// Per voice: dry -> chaos ring mod -> drive/fold -> crush -> chorus -> flanger -> grains -> stutter/laser
//            -> echo (cross-fed) -> space (shimmer) -> pan -> EQ.
// Each voice is a middle signal plus a side one. Width only ever adds to the side, so it vanishes in mono and
// leaves the middle exactly as it was.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "Eq.h"

namespace engine {

enum Fx { driveFx, crushFx, grainFx, echoFx, spaceFx, chorusFx, flangerFx, eqFx, effects };
constexpr float twoPi = 6.2831853f;

struct Controls {
    float spread = 0, drift = 0, speed = 0.3f, chaos = 0;
    float drive = 0, fold = 0, bits = 0, rate = 0;
    float chMix = 0, chRate = 0.35f, chWidth = 0, flMix = 0, flRate = 0.25f, flWidth = 0;
    float gMix = 0, gSize = 0.3f, gScatter = 0.3f, gPitch = 0.5f, gSpray = 0;
    float dTime = 0.3f, dFeed = 0.4f, dMix = 0, dCross = 0.5f;
    float rSize = 0.6f, rMix = 0, shimmer = 0;
    float on[effects] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    bool tuned = false;      // the echo follows the note
};

inline float clamp (float x, float lo = 0.0f, float hi = 1.0f) { return std::min (std::max (x, lo), hi); }

struct Random {
    uint32_t s = 22222;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) / 16777216.0f; }
};

struct Line {
    std::vector<float> data; int write = 0;
    void resize (int n) { data.assign ((size_t) n, 0.0f); write = 0; }
    void clear() { std::fill (data.begin(), data.end(), 0.0f); }
    void push (float x) { data[(size_t) write] = x; if (++write == (int) data.size()) write = 0; }
    float read (float delay) const {
        const int n = (int) data.size();
        const float d = clamp (delay, 1.0f, (float) n - 2.0f);
        // Split the delay, not the write position, so long lines keep their precision.
        const int whole = (int) d; const float f = d - (float) whole;
        int i = write - whole; if (i < 0) i += n;
        const int j = i == 0 ? n - 1 : i - 1;
        return data[(size_t) i] * (1.0f - f) + data[(size_t) j] * f;
    }
    // Keeps its highs when the same sound goes round thousands of times.
    float readClean (float delay) const {
        const int n = (int) data.size(); const float d = clamp (delay, 3.0f, (float) n - 4.0f);
        const int whole = (int) d; const float f = d - (float) whole;
        auto at = [&] (int k) { int i = write - whole - k; if (i < 0) i += n; return data[(size_t) (i >= n ? i - n : i)]; };
        const float a = at (-1), b = at (0), c = at (1), e = at (2);
        return a * (-f * (f - 1) * (f - 2) / 6) + b * ((f + 1) * (f - 1) * (f - 2) / 2) + c * (-(f + 1) * f * (f - 2) / 2) + e * ((f + 1) * f * (f - 1) / 6);
    }
};

struct Reverb {
    std::array<Line, 4> comb; std::array<Line, 2> pass;
    std::array<int, 4> combLength {}; std::array<int, 2> passLength {};
    std::array<float, 4> low {};
    void prepare (double sr, int offset) {
        const int c[] = { 1557, 1617, 1491, 1422 }, a[] = { 556, 441 };
        for (size_t i = 0; i < 4; ++i) { combLength[i] = (int) ((c[i] + offset) * sr / 44100.0); comb[i].resize (combLength[i] + 4); }
        for (size_t i = 0; i < 2; ++i) { passLength[i] = (int) ((a[i] + offset) * sr / 44100.0); pass[i].resize (passLength[i] + 4); }
        low.fill (0);
    }
    void clear() { for (auto& l : comb) l.clear(); for (auto& l : pass) l.clear(); low.fill (0); }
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

struct Grain { float age = 0, length = 0, delay = 0, ratio = 1, pan = 0; };

struct Lane {
    Line grainLine, echoLine, shiftLine, chorusLine, flangerLine, grainSide, echoSide;
    std::array<Grain, 8> grains {};
    Reverb left, right;
    Random random, panRandom;
    float held = 0, holdCount = 0, spawn = 0;
    float chorusPhase = 0, flangerPhase = 0;
    // Echo: a slow glide for the knob, a crossfade between two scales for chaos jumps.
    float echoTime = 0.3f, echoLow = 0, scaleA = 1, scaleB = 1, scaleFade = 1;
    float shimmerBack = 0, shiftPhase = 0, shiftLow = 0, shiftTone = 0;
    // Drift: a smooth curve through four random points.
    float drift[4] {}, driftPhase = 0, driftNow = 0;
    // Chaos events.
    float eventWait = 0, stutterMix = 0, laserMix = 0;
    bool reverse = false, octave = false, pending = false;
    int stutterAt = 0, stutterLength = 1, stutterFor = 0, laserAt = -1;
    float pan = 0.5f;
    eq::Eq eq;

    void clear() {
        for (auto* l : { &grainLine, &echoLine, &shiftLine, &chorusLine, &flangerLine, &grainSide, &echoSide }) l->clear();
        left.clear(); right.clear();
        for (auto& g : grains) g = Grain();
        eq.clear(); echoLow = held = shimmerBack = shiftLow = shiftTone = stutterMix = laserMix = 0;
        stutterFor = 0; laserAt = -1; pending = false;
    }
};

struct Rack {
    std::array<Lane, 4> lanes;
    float sr = 44100, lowCut = 0, toneCut = 0;
    int route = 0;        // echo goes to: 0 next voice, 1 opposite voice, 2 previous voice
    int lasers = 0;       // how many lasers have fired, for the interface
    // Tempo grid for stutters, in samples. gridLength 0 = free running.
    float gridLength = 0, gridPosition = 0;
    // Chaos grid, in samples. 0 = events come whenever they like.
    float chaosLength = 0, chaosPosition = 0;
    int events = 0;       // how many chaos events there have been

    void prepare (double sampleRate) {
        sr = (float) sampleRate;
        lowCut = 1.0f - std::exp (-twoPi * 180.0f / sr);
        toneCut = 1.0f - std::exp (-twoPi * 4500.0f / sr);
        for (int v = 0; v < 4; ++v) {
            auto& l = lanes[(size_t) v];
            l = Lane();
            l.random.s = 1234567u * (uint32_t) (v + 1);
            l.panRandom.s = 7654321u * (uint32_t) (v + 1);
            l.chorusPhase = l.flangerPhase = 0.25f * (float) v;
            l.grainLine.resize ((int) (sr * 2)); l.echoLine.resize ((int) (sr * 4.5f)); l.grainSide.resize ((int) (sr * 2)); l.echoSide.resize ((int) (sr * 4.5f)); l.shiftLine.resize ((int) (sr * 0.2f));
            l.chorusLine.resize ((int) (sr * 0.05f)); l.flangerLine.resize ((int) (sr * 0.02f));
            l.left.prepare (sampleRate, v * 11); l.right.prepare (sampleRate, v * 11 + 23);
            for (auto& d : l.drift) d = l.random.next() * 2.0f - 1.0f;
        }
    }
    void clear() { for (auto& l : lanes) l.clear(); }

    void chaosEvent (Lane& l, float chaos) {
        static const float jumps[] = { 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
        if (chaos > 0) ++events;
        l.eventWait = sr * (0.15f + 0.8f * l.random.next());
        const bool hit = l.random.next() < chaos;
        const float scale = hit ? jumps[(int) (l.random.next() * 4.999f)] : 1.0f;
        if (l.scaleFade >= 1.0f && scale != l.scaleA) { l.scaleB = scale; l.scaleFade = 0; }
        l.reverse = hit && l.random.next() < 0.5f;
        if (hit && l.random.next() < 0.5f && l.stutterFor <= 0) {
            if (chaosLength > 0) {
                float length = chaosLength;
                while (length > 0.35f * sr) length *= 0.5f;
                while (length < 0.03f * sr) length *= 2.0f;
                l.stutterLength = (int) length;
                startStutter (l);
            } else if (gridLength > 0) {
                float length = gridLength * (l.random.next() < 0.5f ? 1.0f : 0.5f);
                while (length > 0.35f * sr) length *= 0.5f;
                l.stutterLength = (int) std::max (length, 0.03f * sr);
                l.pending = true;
            } else {
                l.stutterLength = (int) (sr * (0.06f + 0.09f * l.random.next()));
                startStutter (l);
            }
            // Below half way every repeat is at pitch. Above it, more and more jump up an octave.
            l.octave = chaos > 0.5f && l.random.next() < 0.3f + 1.2f * (chaos - 0.5f);
        }
        // Lasers: only above 85% chaos, and rare.
        if (chaos > 0.85f && l.laserAt < 0 && l.random.next() < 0.01f + 0.15f * (chaos - 0.85f)) { l.laserAt = 0; l.laserMix = 0; ++lasers; }
    }
    static void startStutter (Lane& l) { l.stutterAt = 0; l.stutterFor = l.stutterLength * 4; l.pending = false; }

    void process (const float dry[4], const Controls c[4], float& outL, float& outR, float voiceOut[4]) {
        static const float position[] = { -1.0f, -0.33f, 0.33f, 1.0f };
        const float fade = sr * 0.005f;
        bool tick = false;
        if (gridLength > 0) { gridPosition += 1.0f; if (gridPosition >= gridLength) { gridPosition = std::fmod (gridPosition, gridLength); tick = true; } }

        bool beat = chaosLength <= 0;
        if (chaosLength > 0) { chaosPosition += 1.0f; if (chaosPosition >= chaosLength) { chaosPosition = std::fmod (chaosPosition, chaosLength); beat = true; } }

        float echo[4], echoWide[4];
        for (int v = 0; v < 4; ++v) {
            auto& l = lanes[(size_t) v];
            l.echoTime += clamp ((c[v].tuned ? 0.004f : 0.0008f) * (c[v].dTime - l.echoTime), -0.3f / sr, 0.3f / sr);
            if (l.scaleFade < 1.0f) { l.scaleFade = std::min (1.0f, l.scaleFade + 1.0f / (sr * 0.04f)); if (l.scaleFade >= 1.0f) l.scaleA = l.scaleB; }
            const bool metal = l.echoTime < 0.0199f;      // short enough to ring as a pitch
            auto tap = [&] (const Line& line, float scale) { const float d = l.echoTime * scale * sr; return metal ? line.readClean (d) : line.read (d); };
            echo[v] = tap (l.echoLine, l.scaleA);
            echoWide[v] = tap (l.echoSide, l.scaleA);
            if (l.scaleFade < 1.0f) {
                echo[v] += l.scaleFade * (tap (l.echoLine, l.scaleB) - echo[v]);
                echoWide[v] += l.scaleFade * (tap (l.echoSide, l.scaleB) - echoWide[v]);
            }
        }
        outL = outR = 0;
        const int from = route == 0 ? 3 : route == 1 ? 2 : 1;
        for (int v = 0; v < 4; ++v) {
            auto& l = lanes[(size_t) v];
            const auto& k = c[v];
            float s = dry[v], side = 0;

            if (--l.eventWait <= 0 && beat) chaosEvent (l, k.chaos);
            if (l.pending && (tick || gridLength <= 0)) startStutter (l);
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
                const float levels = std::pow (2.0f, 14.0f - 13.0f * std::sqrt (k.bits));
                l.held = k.bits > 0.001f ? std::round (s * 3.0f * levels) / (3.0f * levels) : s;
            }
            if (k.bits > 0.001f || k.rate > 0.001f) s += (l.held - s) * k.on[crushFx];

            // Chorus: two slow taps, a different phase per voice so Spread makes it wide.
            l.chorusPhase += (0.1f + 4.0f * k.chRate * k.chRate) / sr; if (l.chorusPhase >= 1) l.chorusPhase -= 1;
            l.chorusLine.push (s);
            const float chorus = k.on[chorusFx] * k.chMix;
            if (chorus > 0.0001f) {
                const float w = twoPi * l.chorusPhase, depth = sr * 0.004f;
                const float one = l.chorusLine.read (sr * 0.013f + depth * std::sin (w)), two = l.chorusLine.read (sr * 0.019f + depth * std::sin (w + 2.1f));
                const float wet = one + two;
                side = chorus * 0.55f * k.chWidth * (one - two);      // at full width each tap has its own ear
                s = s * (1.0f - 0.45f * chorus) + chorus * 0.55f * wet;
            }
            // Flanger: one very short swept tap with feedback.
            l.flangerPhase += (0.04f + 3.0f * k.flRate * k.flRate) / sr; if (l.flangerPhase >= 1) l.flangerPhase -= 1;
            const float flanger = k.on[flangerFx] * k.flMix;
            const float swept = l.flangerLine.read (sr * (0.0004f + 0.0055f * (0.5f - 0.5f * std::cos (twoPi * l.flangerPhase))));
            const float apart = flanger * k.flWidth;
            if (apart > 0.0001f) {
                auto sweep = [&] (float by) { return l.flangerLine.read (sr * (0.0004f + 0.0055f * (0.5f - 0.5f * std::cos (twoPi * (l.flangerPhase + by))))); };
                side += 0.7f * apart * (sweep (0.13f) - sweep (-0.13f));
            }
            l.flangerLine.push (s + swept * 0.8f * flanger);
            if (flanger > 0.0001f) { s = (s + swept * flanger) / (1.0f + 0.35f * flanger); side /= 1.0f + 0.35f * flanger; }

            l.grainLine.push (s); l.grainSide.push (side);
            const float size = sr * (0.01f + 0.35f * k.gSize);
            if (--l.spawn <= 0) {
                l.spawn = size / 3.0f;
                for (auto& g : l.grains) if (g.age >= g.length) {
                    float semis = std::round (k.gPitch * 24.0f - 12.0f);
                    if (l.random.next() < k.gScatter * 0.5f) semis += l.random.next() < 0.5f ? -12.0f : 12.0f;
                    float ratio = std::pow (2.0f, semis / 12.0f);
                    if (l.reverse) ratio = -ratio;
                    g.age = 0; g.length = size; g.ratio = ratio; g.pan = l.panRandom.next() * 2.0f - 1.0f;
                    g.delay = std::max (0.0f, ratio - 1.0f) * size + 2.0f + l.random.next() * k.gScatter * sr * 0.9f;
                    break;
                }
            }
            const float grainMix = k.on[grainFx] * k.gMix;
            float cloud = 0, cloudSide = 0;
            for (auto& g : l.grains) {
                if (g.age >= g.length) continue;
                if (grainMix > 0) {
                    const float y = (0.5f - 0.5f * std::cos (twoPi * g.age / g.length)) * l.grainLine.read (g.delay);
                    cloud += y; cloudSide += y * g.pan * k.gSpray;
                }
                g.delay += 1.0f - g.ratio; g.age += 1;
            }
            s += (cloud * 0.8f - s) * grainMix; side += (cloudSide * 1.1f - side) * grainMix;

            // Stutter: repeats one slice, faded in, out and across every loop so it never clicks.
            if (l.stutterFor > 0 || l.stutterMix > 0) {
                l.stutterMix = clamp (l.stutterMix + ((float) l.stutterFor > fade ? 1.0f : -1.0f) / fade);
                const int pos = (l.octave ? l.stutterAt * 2 : l.stutterAt) % l.stutterLength;
                const float seam = fade * (l.octave ? 2.0f : 1.0f), base = (float) (l.stutterAt + l.stutterLength + 1);
                float y = l.grainLine.read (base - (float) pos), z = l.grainSide.read (base - (float) pos);
                const float into = (float) (pos - l.stutterLength) + seam;
                if (into > 0) {
                    y += into / seam * (l.grainLine.read (base - (float) pos + (float) l.stutterLength) - y);
                    z += into / seam * (l.grainSide.read (base - (float) pos + (float) l.stutterLength) - z);
                }
                s += (y - s) * l.stutterMix; side += (z - side) * l.stutterMix;
                if (l.stutterFor > 0) --l.stutterFor;
                ++l.stutterAt;
            }
            // Laser: a tap that races from 150 ms back up to the present.
            if (l.laserAt >= 0) {
                const float length = sr * 0.3f, t = (float) l.laserAt;
                l.laserMix = std::min (1.0f, l.laserMix + 1.0f / fade);
                const float y = l.grainLine.read (1.0f + sr * 0.15f * std::exp (-t / (sr * 0.04f)));
                const float amount = l.laserMix * clamp ((length - t) / fade);
                s += (y - s) * amount; side -= side * amount;
                if (++l.laserAt > (int) length) l.laserAt = -1;
            }

            // Echo: its own repeats, blended with another voice's.
            // Under 20 ms the repeats run together into a pitch. There feedback sets how long that pitch rings (up to
            // 12 s) instead of how loud each repeat is, and what goes in is turned down a little, since it builds up.
            float feed = 1.15f * k.dFeed, into = k.on[echoFx], loud = 1.5f * k.dMix, sound = s, soundWide = side;
            l.echoLow += 15.0f * twoPi / sr * (s - l.echoLow);
            if (const float metal = clamp ((0.0199f - l.echoTime) / 0.004f); metal > 0) {
                const float ring = 0.03f * std::exp2 (8.644f * k.dFeed);     // 0.03 to 12 s
                const float goal = std::min (1.0f, 4 * k.dFeed) * std::exp2 (-9.966f * l.echoTime / ring);
                feed += (goal - feed) * metal; feed = std::min (feed, 1.0f - 0.0004f * metal);
                into *= 1 + (std::pow (std::max (0.0001f, 1 - goal), 0.1f) - 1) * metal;
                sound -= l.echoLow * metal;                                   // nothing but sound goes round
                loud *= 1 - 0.3f * metal;
            }
            const float back = echo[v] + (echo[(v + from) % 4] - echo[v]) * k.dCross;
            l.echoLine.push (0.6f * std::tanh ((sound * into + back * feed) / 0.6f));
            s += echo[v] * loud;
            const float backWide = echoWide[v] + (echoWide[(v + from) % 4] - echoWide[v]) * k.dCross;
            l.echoSide.push (0.6f * std::tanh ((soundWide * into + backWide * feed) / 0.6f));
            side += echoWide[v] * loud;

            // Space, with an octave-up shimmer fed back into the reverb. The loop removes DC and lows,
            // softens highs, and its gain is scaled to the room size, so it always dies away.
            const float roomFeed = 0.70f + 0.26f * k.rSize;
            const float roomIn = (s * k.on[spaceFx] + l.shimmerBack) * 0.06f;
            const float roomWide = side * k.on[spaceFx] * 0.06f;
            const float roomL = l.left.process (roomIn + roomWide, roomFeed), roomR = l.right.process (roomIn - roomWide, roomFeed);
            const float room = 0.5f * (roomL + roomR);
            l.shiftLow += lowCut * (room - l.shiftLow);
            l.shiftTone += toneCut * (room - l.shiftLow - l.shiftTone);
            l.shiftLine.push (l.shiftTone);
            const float span = sr * 0.08f;
            l.shiftPhase += 1.0f / span; if (l.shiftPhase >= 1) l.shiftPhase -= 1;
            float up = 0;
            if (k.shimmer > 0) for (int tap = 0; tap < 2; ++tap) {
                float p = l.shiftPhase + 0.5f * (float) tap; if (p >= 1) p -= 1;
                const float w = std::sin (3.14159265f * p);
                up += w * w * l.shiftLine.read ((1.0f - p) * span + 2.0f);
            }
            l.shimmerBack = 0.12f * std::tanh (up * 52.0f * k.shimmer * std::sqrt (1.0f - roomFeed * roomFeed));
            const float sparkle = up * 1.6f * k.shimmer;

            // Drift: a smooth wander added to the voice's place in the stereo field.
            l.driftPhase += (0.05f + 8.0f * k.speed * k.speed) / sr;
            if (l.driftPhase >= 1) {
                l.driftPhase -= 1;
                for (int i = 0; i < 3; ++i) l.drift[i] = l.drift[i + 1];
                l.drift[3] = l.random.next() * 2.0f - 1.0f;
            }
            const float t = l.driftPhase, *d = l.drift;
            l.driftNow = d[1] + 0.5f * t * (d[2] - d[0] + t * (2 * d[0] - 5 * d[1] + 4 * d[2] - d[3] + t * (3 * (d[1] - d[2]) + d[3] - d[0])));
            l.pan = clamp (0.5f + 0.5f * (k.spread * position[v] + k.drift * l.driftNow * 1.4f));

            const float gl = std::sqrt (1.0f - l.pan), gr = std::sqrt (l.pan), wet = 2.5f * k.rMix;
            const float wide = side * 0.7071f;
            float wl = s * gl + wide + (roomL + sparkle) * wet * (0.5f + 0.5f * gl);
            float wr = s * gr - wide + (roomR + sparkle) * wet * (0.5f + 0.5f * gr);
            l.eq.process (wl, wr, k.on[eqFx], sr);
            outL += wl; outR += wr;
            voiceOut[v] = 0.5f * (wl + wr);
        }
    }
};
}
