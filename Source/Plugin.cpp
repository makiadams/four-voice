#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include <cstring>
#include <map>
#include "Engine.h"
#include "Squish.h"
#include "Waves.h"

// Five sections, each with a lock. Locked, all four voices share voice 1's settings. Unlocked, each has its own.
namespace sec { enum { sound, volume, mod, play, effects, count }; static const char* const name[count] = { "sound", "volume envelope", "mod", "play", "effects" }; }

namespace ids {
    // Knobs the mod envelope and the LFO can move.
    enum { vol, cutoff, spread, pd, drift, speed, chaos, drive, fold, bits, rate, chMix, chRate, flMix, flRate,
           gMix, gSize, gScatter, gPitch, dTime, dFeed, dMix, dCross, rSize, rMix, shimmer,
           chWidth, flWidth, gSpray, dSplit, material, reso, blur, targets };
    static const char* target[targets] = { "vol", "cutoff", "spread", "pd", "drift", "speed", "chaos", "drive", "fold", "bits", "rate",
           "chMix", "chRate", "flMix", "flRate", "gMix", "gSize", "gScatter", "gPitch", "dTime", "dFeed", "dMix", "dCross", "rSize", "rMix", "shimmer",
           "chWidth", "flWidth", "gSpray", "dSplit", "material", "reso", "blur" };
    static const char* title[targets] = { "Volume", "Cutoff", "Spread", "Bend", "Drift", "Drift rate", "Chaos", "Drive", "Fold", "Bits", "Rate",
           "Chorus", "Chorus speed", "Flanger", "Flanger speed", "Grain mix", "Grain size", "Grain scatter", "Grain pitch",
           "Echo time", "Echo feedback", "Echo mix", "Echo cross", "Space size", "Space mix", "Shimmer",
           "Chorus width", "Flanger width", "Grain spray", "Echo decouple", "Material", "Reso", "Blur" };
    // Starting positions, 0 to 1.
    static const float start[targets] = { 0.8f, 0.65f, 0.6f, 0, 0, 0.3f, 0, 0, 0, 0, 0, 0, 0.35f, 0, 0.25f,
           0, 0.3f, 0.3f, 0.5f, 0.7804735f, 0.4f, 0, 0.5f, 0.6f, 0.2f, 0,
           0, 0, 0, 0, 0, 0, 0 };
    inline int section (int t) {
        return t == cutoff || t == pd || t == material || t == reso || t == blur ? sec::sound
             : t == vol || t == spread || t == drift || t == speed || t == chaos ? sec::play : sec::effects;
    }
    static const char* env[8] = { "a", "d", "s", "r", "ma", "md", "ms", "mr" };
    static const float envStart[8] = { 0.03f, 0.14f, 0.7f, 0.245f, 0.03f, 0.316f, 0, 0.245f };
    enum { shape, lfoRate, lfoSync, lfoFade, lfos };
    static const char* lfo[lfos] = { "lfoShape", "lfoRate", "lfoSync", "lfoFade" };
    static const char* fx[engine::effects] = { "driveOn", "crushOn", "grainOn", "delayOn", "revOn", "chorusOn", "flangerOn", "eqOn" };
    static const char* lock[sec::count] = { "lockSound", "lockVolume", "lockMod", "lockPlay", "lockEffects" };
    inline juce::String amount (int t) { return juce::String (target[t]) + "Mod"; }       // how far the mod envelope moves it
    inline juce::String swing (int t) { return juce::String (target[t]) + "Lfo"; }        // and the LFO
    inline juce::String eq (int band, const char* what) { return "eq" + juce::String (band + 1) + what; }    // Hz Db Q Slope Cut
    // Voice 1 has the plain name. It's also the one that counts while a section is locked.
    inline juce::String slot (const juce::String& id, int voice) { return voice == 0 ? id : id + "_" + juce::String (voice + 1); }
    inline int voiceOf (const juce::String& id) { return id.length() > 2 && id[id.length() - 2] == '_' ? (int) (id.getLastCharacter() - '1') : 0; }
    inline juce::String baseOf (const juce::String& id) { return voiceOf (id) > 0 ? id.dropLastCharacters (2) : id; }
}

// Echo lengths used when Sync is on, in beats.
namespace division {
    constexpr int count = 11;
    static const double beats[count] = { 0.125, 1.0 / 6, 0.25, 1.0 / 3, 0.375, 0.5, 2.0 / 3, 0.75, 1.0, 1.5, 2.0 };
    static const char* name[count] = { "1/32", "1/16t", "1/16", "1/8t", "1/16d", "1/8", "1/4t", "1/8d", "1/4", "1/4d", "1/2" };
    inline int fromKnob (float position) { return juce::jlimit (0, count - 1, juce::roundToInt (position * (float) (count - 1))); }
    inline float seconds (float position, double bpm) {
        double s = beats[fromKnob (position)] * 60.0 / juce::jmax (20.0, bpm);
        while (s > 2.2) s *= 0.5;
        return (float) s;
    }
    // Decouple: voice 1 keeps the echo time, the others move towards shorter ones.
    static const float ratio[4] = { 1.0f, 0.75f, 0.5f, 1.0f / 3.0f };
    inline float split (int voice, float amount) { return amount <= 0.0f || voice == 0 ? 1.0f : std::pow (ratio[voice], amount); }
    // The same with Sync on, where every voice lands on a real note length.
    inline float seconds (float position, double bpm, int voice, float amount) {
        const double want = std::log (beats[fromKnob (position)] * split (voice, amount));
        int best = 0;
        for (int i = 1; i < count; ++i) if (std::abs (std::log (beats[i]) - want) < std::abs (std::log (beats[best]) - want)) best = i;
        return seconds ((float) best / (float) (count - 1), bpm);
    }
}

// Echo time: 1 ms to 1.5 s, with as much of the slider for each doubling. And with follow note on, the same slider picks an interval.
namespace echo {
    constexpr float shortest = 0.001f, longest = 1.5f;
    inline float seconds (float position) { return shortest * std::pow (longest / shortest, position); }
    inline float position (float seconds) { return std::log (juce::jlimit (shortest, longest, seconds) / shortest) / std::log (longest / shortest); }
    constexpr int count = 11;
    static const float semitones[count] = { -24, -12, -7, -4, -3, 0, 3, 4, 7, 12, 24 };
    static const char* name[count] = { "-2 oct", "-1 oct", "-5th", "-maj 3rd", "-min 3rd", "same note", "+min 3rd", "+maj 3rd", "+5th", "+1 oct", "+2 oct" };
    inline int fromKnob (float position) { return juce::jlimit (0, count - 1, juce::roundToInt (position * (float) (count - 1))); }
    inline float tuned (float position, float hz) { float s = 1.0f / (hz * std::exp2 (semitones[fromKnob (position)] / 12.0f)); while (s < shortest) s *= 2; return s; }   // too short to make: an octave down
}

// Strum: the gap between the notes of a chord.
namespace strum {
    constexpr int count = 7;
    static const double beats[count] = { 0, 0.125, 1.0 / 6, 0.25, 1.0 / 3, 0.5, 0.75 };
    static const char* name[count] = { "off", "1/32", "1/16t", "1/16", "1/8t", "1/8", "1/8d" };
    inline int fromKnob (float position) { return juce::jlimit (0, count - 1, juce::roundToInt (position * (float) (count - 1))); }
    inline float free (float position) { return 0.4f * position * position; }
    inline float seconds (float position, bool synced, double bpm) { return synced ? (float) (beats[fromKnob (position)] * 60.0 / juce::jmax (20.0, bpm)) : free (position); }
}

namespace lfo {
    constexpr int count = 9;
    static const double beats[count] = { 16, 8, 4, 2, 1, 0.5, 1.0 / 3, 0.25, 0.125 };
    static const char* name[count] = { "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/8t", "1/16", "1/32" };
    inline int fromKnob (float position) { return juce::jlimit (0, count - 1, juce::roundToInt (position * (float) (count - 1))); }
    inline float hertz (float position, bool synced, double bpm) { return synced ? (float) (juce::jmax (20.0, bpm) / 60.0 / beats[fromKnob (position)]) : 0.05f * std::pow (400.0f, position); }
    inline float fade (float position) { return 4.0f * position * position * position; }    // seconds
}

// Which voice plays the next note.
namespace order {
    enum { forward, backward, backForth, skip, random, byPitch, count };
    static const char* const name[count] = { "forward", "backward", "back/forth", "skip", "random", "by pitch" };
    static const char* const pattern[count] = { "1234", "4321", "123432", "1324", nullptr, "1234" };
}

// How often chaos may strike when its grid is on, in beats.
namespace grid { static const double beats[5] = { 0, 1, 0.5, 0.25, 0.125 }; static const char* const name[5] = { "off", "1/4", "1/8", "1/16", "1/32" }; }

struct Sound : juce::SynthesiserSound {
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

// What the voices share, and what the window wants to know about the playing.
struct Shared {
    float lastHz = 0, wheel = 0, bend = 0;       // bend: channel 1's, which moves every note
    juce::int64 clock = 0, chordAt = -1000000;   // samples since the start, and when the current chord began
    int at = 0, chordNotes = 0;                  // position in this block, and notes so far in the chord
    double bpm = 120; bool synced = false, follow = false;
    int channel = 1;                             // of the note being started
    bool locked[sec::count] { true, true, true, true, true };
    std::vector<float> lfo;                      // the one LFO everyone uses while mod is locked
    std::atomic<int> lastVoice { -1 }, lastStep { -1 }, lastNote { 60 }, notes { 0 };
};

// Lets lows through, then a peak at the cutoff as resonance goes up. At 0 it's the same filter v07 had.
struct Tone {
    float s1 = 0, s2 = 0;
    void reset() { s1 = s2 = 0; }
    float next (float x, float hz, float reso, double sr) {
        const float g = (float) std::tan (juce::MathConstants<double>::pi * hz / sr);
        float width = 1.41421356f, in = 1;
        if (reso > 0) { const float narrow = std::exp (-2.6f * reso); width *= narrow; in = std::sqrt (std::sqrt (narrow)); }
        const float h = 1.0f / (1.0f + width * g + g * g);
        const float high = h * (x * in - s1 * (g + width) - s2), band = high * g + s1;
        s1 = high * g + band; const float low = band * g + s2; s2 = band * g + low;
        // The peak leans into a soft ceiling, so it sings without jumping out.
        return reso > 0 ? low + (0.9f * std::tanh (low / 0.9f) - low) * juce::jmin (1.0f, reso * 5) : low;
    }
};

// One sounding note. A voice keeps a second one for a moment when it has to cut a note off, to fade it out.
struct Note {
    // Settings that are smoothed sample by sample: a knob, and how far the mod envelope and the LFO move it.
    struct Move { float k = 0, e = 0, l = 0, K = 0, E = 0, L = 0; void jump() { k = K; e = E; l = L; } void ease (float a) { k += a * (K - k); e += a * (E - e); l += a * (L - l); }
                  float at (float m, float w) const { return k + e * m + l * w; } float unit (float m, float w) const { return juce::jlimit (0.0f, 1.0f, at (m, w)); } };
    struct Settings { Move cut, warp, hard, reso, vol; float snap = 0, slide = 1; int wave = 0; void jump() { for (auto* x : { &cut, &warp, &hard, &reso, &vol }) x->jump(); } void ease (float a) { for (auto* x : { &cut, &warp, &hard, &reso, &vol }) x->ease (a); } };

    waves::Source source; squish::Material object; Tone filter; juce::ADSR env, modEnv;
    double phase = 0; float level = 0, hz = 220, goalHz = 220, bend = 0, goalBend = 0, age = 0, fadeIn = 1, pitch = 220, e = 0, m = 0;
    int wave = 0;

    float next (const Settings& s, float lfo, float shared, float ease, double rate) {    // shared: everyone's bend and vibrato, in semitones
        const float sr = (float) rate;
        m = modEnv.getNextSample();
        bend += ease * (goalBend - bend); hz += s.slide * (goalHz - hz);
        float semis = bend + shared;
        pitch = semis == 0.0f ? hz : hz * std::exp2 (semis / 12.0f);
        float now = pitch;
        if (s.snap != 0.0f && age < 0.6f) now = hz * std::exp2 ((semis + squish::snap (s.snap, age)) / 12.0f);
        age += 1.0f / sr;
        const float pd = s.warp.unit (m, lfo);
        float x;
        if (wave == waves::saw) {
            const float knee = 0.5f - 0.4f * pd, mid = 0.5f + 0.4f * pd, ph = (float) phase;
            const float bent = ph < knee ? ph * mid / knee : mid + (ph - knee) * (1.0f - mid) / (1.0f - knee);
            x = 2.0f * bent - 1.0f - (mid - knee);
            phase += now / sr; if (phase >= 1.0) phase -= 1.0;
        } else x = source.next (wave, now, pd, sr);
        if (fadeIn < 1.0f) { fadeIn = juce::jmin (1.0f, fadeIn + 1.0f / (0.003f * sr)); x *= fadeIn; }
        // Material: the wave steps back and the note rings like an object instead.
        const float solid = s.hard.unit (m, lfo), amount = solid > 0.002f ? juce::jmin (1.0f, solid * 6.0f) : 0.0f;
        float rung = 0;
        if (amount > 0) { x *= 1.0f - 0.75f * amount; rung = object.next (now, solid, sr) * 0.9f * amount; }
        // Like a real string, bowed gets brighter when you bend a note up.
        const float brighter = wave == waves::bowed ? 0.45f * juce::jlimit (-2.0f, 4.0f, semis) : 0.0f;
        const float cut = std::exp2 (s.cut.k + 6.0f * (s.cut.e * m + s.cut.l * lfo) + brighter);
        e = env.getNextSample();
        const float y = (filter.next (x, juce::jlimit (20.0f, sr * 0.45f, cut), s.reso.unit (m, lfo), rate) + rung) * e * level;
        const float up = 0.5f + 0.5f * lfo, a = s.vol.e, b = s.vol.l;      // the envelope and the LFO only ever turn volume down
        return y * s.vol.k * (a >= 0.0f ? 1.0f - a + a * m : 1.0f + a * m) * (b >= 0.0f ? 1.0f - b + b * up : 1.0f + b * up);
    }
};

// One voice = wave (with bend and snap) -> filter, plus the ring of its material -> envelope -> blur. The effects run afterwards
// in engine::Rack, which keeps going after the note so tails ring out.
struct Voice : juce::SynthesiserVoice {
    using Params = juce::AudioProcessorValueTreeState;
    // A setting as this voice sees it: voice 1's while the section is locked, its own when it isn't.
    struct Setting {
        std::atomic<float>*shared = nullptr, *own = nullptr; const bool* locked = nullptr;
        operator float() const { return (*locked ? shared : own)->load (std::memory_order_relaxed); }
    };
    Shared& shared; const int index;
    Setting raw[ids::targets], rawMod[ids::targets], rawLfo[ids::targets], rawEnv[8], rawShape[ids::lfos], rawOn[engine::effects], rawGlide, rawWave, rawSnap;
    struct { Setting hz, db, q, slope, cut; } rawEq[4];
    std::atomic<float>* rawStrum;
    juce::SmoothedValue<float> knob[ids::targets], mod[ids::targets], swing[ids::targets], on[engine::effects];
    juce::ADSR::Parameters envSet, modSet;
    std::vector<float> dry, modTrace, lfoTrace, hzTrace;
    Note note, ghost; Note::Settings now;
    int ghostFor = 0, ghostLength = 220; float ghostLast = 0;
    float vibrato = 0, wheel = 0, master = 0, last = 0, leftover = 0;  // leftover smooths over a wave changing mid-note
    float fxMod = 0, fxLfo = 0;                            // what the effects see: never jumps, so tails don't click
    squish::Blur blur; squish::Lfo wobble; float wobbleAge = 100, soft1 = 0, soft2 = 0;
    float echoAt = -1, echoSeconds = 0.3f;
    int delay = 0, startIn = 0, endIn = 0;                 // strum, in samples
    bool ended = true;
    std::atomic<float> envLevel { 0 }, modLevel { 0 }, lfoPhase { 0 };

    Voice (Params& state, int i, Shared& s) : shared (s), index (i) {
        auto find = [&] (const juce::String& id, int section) { return Setting { state.getRawParameterValue (id), state.getRawParameterValue (ids::slot (id, i)), &s.locked[section] }; };
        for (int t = 0; t < ids::targets; ++t) { const int w = ids::section (t); raw[t] = find (ids::target[t], w); rawMod[t] = find (ids::amount (t), w); rawLfo[t] = find (ids::swing (t), w); }
        for (int e = 0; e < 8; ++e) rawEnv[e] = find (ids::env[e], e < 4 ? sec::volume : sec::mod);
        for (int l = 0; l < ids::lfos; ++l) rawShape[l] = find (ids::lfo[l], sec::mod);
        for (int f = 0; f < engine::effects; ++f) rawOn[f] = find (ids::fx[f], sec::effects);
        for (int b = 0; b < 4; ++b) {
            auto& r = rawEq[b]; r.hz = find (ids::eq (b, "Hz"), sec::effects); r.db = find (ids::eq (b, "Db"), sec::effects); r.q = find (ids::eq (b, "Q"), sec::effects);
            if (b % 3 == 0) { r.slope = find (ids::eq (b, "Slope"), sec::effects); r.cut = find (ids::eq (b, "Cut"), sec::effects); }
        }
        rawGlide = find ("glide", sec::sound); rawWave = find ("wave", sec::sound); rawSnap = find ("snap", sec::sound);
        rawStrum = state.getRawParameterValue ("strum");
        note.source.seed += 977u * (uint32_t) i; wobble.seed += 7919u * (uint32_t) i;
    }
    void prepare (double sr, int block) {
        blur.prepare ((float) sr); ghostLength = juce::jmax (8, (int) (0.006 * sr));
        for (auto* n : { &note, &ghost }) { n->env.setSampleRate (sr); n->modEnv.setSampleRate (sr); }
        auto fix = [sr] (juce::SmoothedValue<float>& s, float v) { s.reset (sr, 0.02); s.setCurrentAndTargetValue (v); };
        for (int t = 0; t < ids::targets; ++t) { fix (knob[t], position (t)); fix (mod[t], rawMod[t]); fix (swing[t], rawLfo[t]); }
        for (int f = 0; f < engine::effects; ++f) fix (on[f], rawOn[f]);
        for (auto* v : { &dry, &modTrace, &lfoTrace, &hzTrace }) v->assign ((size_t) block, 0.0f);
        silence(); aim(); now.jump(); note.wave = now.wave; updateEnvelopes (true); blur.jump (raw[ids::blur]);
    }
    float position (int t) const { return t == ids::dTime ? echo::position (raw[t]) : (float) raw[t]; }
    void aim() {
        auto set = [this] (Note::Move& m, int t) { m.K = t == ids::cutoff ? std::log2 ((float) raw[t]) : (float) raw[t]; m.E = rawMod[t]; m.L = rawLfo[t]; };
        set (now.cut, ids::cutoff); set (now.warp, ids::pd); set (now.hard, ids::material); set (now.reso, ids::reso); set (now.vol, ids::vol);
        now.snap = rawSnap; now.wave = juce::roundToInt ((float) rawWave);
        const float glide = rawGlide; now.slide = glide > 0.0f ? 1.0f - std::exp (-1.0f / ((float) getSampleRate() * (0.005f + 0.25f * glide * glide))) : 1.0f;
    }
    void silence() { note.env.reset(); note.modEnv.reset(); note.filter.reset(); blur.clear(); last = leftover = ghostLast = 0; ghostFor = startIn = endIn = 0; ended = true; clearCurrentNote(); }
    void updateEnvelopes (bool force = false) {
        auto apply = [this, force] (juce::ADSR& e, juce::ADSR::Parameters& previous, int first) {
            const juce::ADSR::Parameters p { rawEnv[first], rawEnv[first + 1], rawEnv[first + 2], rawEnv[first + 3] };
            if (force || p.attack != previous.attack || p.decay != previous.decay || p.sustain != previous.sustain || p.release != previous.release)
                e.setParameters (previous = p);
        };
        apply (note.env, envSet, 0); apply (note.modEnv, modSet, 4);
    }
    bool canPlaySound (juce::SynthesiserSound*) override { return true; }
    // Held, by a key or the pedal. Not isKeyDown(): that stays true when the host ends every note at once.
    bool sustaining() const { return isVoiceActive() && ! ended && endIn == 0; }
    // Cutting a note off: what was sounding carries on for 6 ms underneath, fading, so there's never a click.
    void fadeOut() {
        if (ghostFor > 0) leftover += ghostLast;     // cut twice within 6 ms
        if (last != 0.0f || note.env.isActive()) { ghost = note; ghostFor = ghostLength; } else ghostFor = 0;
        last = ghostLast = 0;
    }
    static float bendRange (int channel) { return channel == 1 ? 2.0f : 48.0f; }    // MPE gives every note its own channel, from 2 up
    void startNote (int number, float velocity, juce::SynthesiserSound*, int wheelPosition) override {
        note.goalHz = (float) juce::MidiMessage::getMidiNoteInHertz (number);
        note.hz = rawGlide > 0.0f && shared.lastHz > 0.0f ? shared.lastHz : note.goalHz;
        shared.lastHz = note.goalHz;
        note.goalBend = note.bend = shared.channel == 1 ? 0.0f : (float) (wheelPosition - 8192) / 8192.0f * bendRange (shared.channel);
        note.level = velocity * 0.2f; last = 0;
        // Notes that arrive within 30 ms are one chord. Strum holds each one back a little longer.
        const auto at = shared.clock + shared.at;
        if (at - shared.chordAt > (juce::int64) (0.03 * getSampleRate())) { shared.chordAt = at; shared.chordNotes = 0; } else ++shared.chordNotes;
        delay = (int) ((double) ((shared.chordNotes % 4) * strum::seconds (rawStrum->load(), shared.synced, shared.bpm)) * getSampleRate());
        note.env.reset(); note.modEnv.reset(); endIn = 0; startIn = delay; ended = false;
        if (delay == 0) begin();
        shared.lastVoice = index; shared.lastNote = number; ++shared.notes;
    }
    void begin() {
        note.phase = 0.0; note.filter.reset(); aim(); now.jump(); note.wave = now.wave; note.fadeIn = 1;
        note.source.start(); note.object.start(); note.age = 0; wobble.start(); wobbleAge = 0;
        note.env.reset(); note.modEnv.reset(); updateEnvelopes (true);
        note.env.noteOn(); note.modEnv.noteOn();
    }
    void end() { note.env.noteOff(); note.modEnv.noteOff(); ended = true; }
    void stopNote (float, bool tail) override {
        if (tail) { if (! ended && delay > 0) { if (endIn == 0) endIn = delay; } else end(); return; }
        fadeOut(); startIn = endIn = 0; ended = true;
        note.env.reset(); note.modEnv.reset(); clearCurrentNote();
    }
    void pitchWheelMoved (int) override {}      // the synth hands bends out, see CyclingSynth
    void controllerMoved (int, int) override {}

    void beginBlock (int num) {
        for (auto* v : { &dry, &modTrace, &lfoTrace, &hzTrace }) if ((int) v->size() < num) v->resize ((size_t) num);
        std::fill (dry.begin(), dry.end(), 0.0f);
        updateEnvelopes(); aim();
        for (int t = 0; t < ids::targets; ++t) { knob[t].setTargetValue (position (t)); mod[t].setTargetValue (rawMod[t]); swing[t].setTargetValue (rawLfo[t]); }
        for (int f = 0; f < engine::effects; ++f) on[f].setTargetValue (rawOn[f]);
        if (! isVoiceActive()) { envLevel = 0; modLevel = 0; }
    }
    void readEq (eq::Bands& bands) const {
        for (int b = 0; b < 4; ++b) {
            const auto& r = rawEq[b]; auto& e = bands[b]; e.hz = r.hz; e.db = r.db; e.q = r.q;
            if (b % 3 == 0) { e.slope = juce::roundToInt ((float) r.slope); e.cut = r.cut > 0.5f; }
        }
    }

    void renderNextBlock (juce::AudioBuffer<float>&, int start, int num) override {
        const double rate = getSampleRate(); const float sr = (float) rate;
        shared.at = start + num;
        if (now.wave != note.wave) { note.wave = now.wave; if (isVoiceActive()) { leftover += last; note.fadeIn = 0; note.source.start(); } }
        if (leftover != 0.0f) {
            const float fade = std::exp (-1.0f / (0.0015f * sr));
            for (int i = start; i < start + num; ++i) { dry[(size_t) i] += leftover; leftover *= fade; }
            if (std::abs (leftover) < 1.0e-6f) leftover = 0;
        }
        const float ease = 1.0f - std::exp (-1.0f / (0.008f * sr)), round = 1.0f - std::exp (-1.0f / (0.0012f * sr));
        const bool together = shared.locked[sec::mod];
        const int shape = juce::roundToInt ((float) rawShape[ids::shape]);
        const float speed = lfo::hertz (rawShape[ids::lfoRate], rawShape[ids::lfoSync] > 0.5f, shared.bpm), fade = lfo::fade (rawShape[ids::lfoFade]);
        for (int i = start; i < start + num; ++i) {
            if (startIn > 0 && --startIn == 0) begin();
            if (endIn > 0 && --endIn == 0) end();
            const float own = wobble.next (shape, speed, sr); wobbleAge += 1.0f / sr;
            // Square, saw and random jump, so their corners are rounded over a couple of milliseconds.
            soft1 += round * ((together ? shared.lfo[(size_t) i] : own) * (fade > 0.0005f ? juce::jmin (1.0f, wobbleAge / fade) : 1.0f) - soft1); soft2 += round * (soft1 - soft2);
            const float w = lfoTrace[(size_t) i] = soft2;
            const bool sounding = isVoiceActive() && startIn == 0;
            if (sounding || ghostFor > 0) {
                now.ease (ease); wheel += ease * (shared.wheel - wheel); master += ease * (shared.bend - master);
                vibrato += 5.5f / sr; if (vibrato >= 1) vibrato -= 1;
                const float everyone = master + (wheel > 0.0001f ? 0.5f * wheel * std::sin (engine::twoPi * vibrato) : 0.0f);
                if (ghostFor > 0) {
                    const float x = (float) ghostFor-- / (float) ghostLength;
                    ghostLast = ghost.next (now, w, everyone, ease, rate) * x * x * (3 - 2 * x); dry[(size_t) i] += ghostLast;
                }
                if (sounding) {
                    last = note.next (now, w, everyone, ease, rate); dry[(size_t) i] += last;
                    if (! note.env.isActive()) { last = 0; clearCurrentNote(); }
                }
            }
            modTrace[(size_t) i] = sounding && isVoiceActive() ? note.m : 0.0f;
            hzTrace[(size_t) i] = note.pitch;
        }
        envLevel = isVoiceActive() ? note.e : 0.0f; modLevel = isVoiceActive() ? note.m : 0.0f; lfoPhase = wobble.phase;
    }

    // Effect settings for sample i, with the mod envelope and LFO applied. Also returns the dry signal.
    // syncedEcho is this voice's echo time in seconds when Sync is on, or 0.
    engine::Controls controls (int i, float& sample, float syncedEcho) {
        const float sr = (float) getSampleRate(), most = 1.0f / (0.002f * sr);
        fxMod += juce::jlimit (-most, most, modTrace[(size_t) i] - fxMod); fxLfo += juce::jlimit (-2 * most, 2 * most, lfoTrace[(size_t) i] - fxLfo);
        float v[ids::targets];
        for (int t = 0; t < ids::targets; ++t) v[t] = juce::jlimit (0.0f, 1.0f, knob[t].getNextValue() + mod[t].getNextValue() * fxMod + swing[t].getNextValue() * fxLfo);
        sample = blur.next (dry[(size_t) i], v[ids::blur], sr);
        engine::Controls c; c.tuned = shared.follow;
        if (shared.follow) { if (const float hz = hzTrace[(size_t) i]; i == 0 || hz != echoAt) { echoAt = hz; echoSeconds = echo::tuned (position (ids::dTime), hz); } }
        else if (v[ids::dTime] != echoAt || i == 0) { echoAt = v[ids::dTime]; echoSeconds = echo::seconds (echoAt); }
        float time = echoSeconds;
        if (syncedEcho > 0.0f) time = syncedEcho * std::pow (echo::longest / echo::shortest, mod[ids::dTime].getCurrentValue() * fxMod + swing[ids::dTime].getCurrentValue() * fxLfo);
        else if (v[ids::dSplit] > 0.0f) time *= division::split (index, v[ids::dSplit]);
        c.dTime = juce::jlimit (echo::shortest, 2.2f, time);
        c.spread = v[ids::spread]; c.drift = v[ids::drift]; c.speed = v[ids::speed]; c.chaos = v[ids::chaos];
        c.drive = v[ids::drive]; c.fold = v[ids::fold]; c.bits = v[ids::bits]; c.rate = v[ids::rate];
        c.chMix = v[ids::chMix]; c.chRate = v[ids::chRate]; c.flMix = v[ids::flMix]; c.flRate = v[ids::flRate];
        c.gMix = v[ids::gMix]; c.gSize = v[ids::gSize]; c.gScatter = v[ids::gScatter]; c.gPitch = v[ids::gPitch];
        c.dFeed = v[ids::dFeed]; c.dMix = v[ids::dMix]; c.dCross = v[ids::dCross];
        c.rSize = v[ids::rSize]; c.rMix = v[ids::rMix]; c.shimmer = v[ids::shimmer];
        c.chWidth = v[ids::chWidth]; c.flWidth = v[ids::flWidth]; c.gSpray = v[ids::gSpray];
        for (int f = 0; f < engine::effects; ++f) c.on[f] = on[f].getNextValue();
        return c;
    }
};

// Hands out voices in the chosen order. A voice whose key is still down is passed over while another is free; one that is
// only ringing out is cut off, so the order stays exact. Also deals with MPE, where every note has its own channel.
struct CyclingSynth : juce::Synthesiser {
    Shared shared;
    int order = order::forward;
    mutable int step = 0, last = -1; mutable juce::Random dice { 8081 };
    // By pitch: the note-ons of this block, grouped into chords.
    struct Planned { int rank = 0, size = 1; }; std::array<Planned, 256> plan {}; mutable int planned = 0, used = 0; mutable std::array<int, 4> chosen {};

    bool held (int v) const { return static_cast<Voice*> (voices.getUnchecked (v))->sustaining(); }
    void setOrder (int o) { if (o != order) { order = o; step = 0; last = -1; } }
    void preparePlan (const juce::MidiBuffer& midi, double sr) {
        planned = used = 0; if (order != order::byPitch) return;
        std::array<int, 256> note {}, at {};
        for (const auto m : midi) if (m.numBytes == 3 && (m.data[0] & 0xf0) == 0x90 && m.data[2] > 0 && planned < 256) { note[(size_t) planned] = m.data[1]; at[(size_t) planned++] = m.samplePosition; }
        for (int i = 0; i < planned;) {
            int j = i; while (j < planned && at[(size_t) j] - at[(size_t) i] <= (int) (0.03 * sr)) ++j;
            for (int a = i; a < j; ++a) { int rank = 0; for (int b = i; b < j; ++b) if (note[(size_t) b] < note[(size_t) a] || (note[(size_t) b] == note[(size_t) a] && b < a)) ++rank; plan[(size_t) a] = { rank, j - i }; }
            i = j;
        }
    }
    int pick (int note) const {
        if (order == order::random) {
            int open[4], n = 0; for (int v = 0; v < 4; ++v) if (v != last && ! held (v)) open[n++] = v;
            if (n > 0) return open[dice.nextInt (n)];
            if (last >= 0 && ! held (last)) return last;
            return (last + 1 + dice.nextInt (3)) % 4;
        }
        if (order == order::byPitch) {
            const auto p = used < planned ? plan[(size_t) used] : Planned(); const bool first = used == 0 || chordLeft <= 0; if (used < planned) ++used;
            if (p.size > 1) {
                if (first) {    // the lowest-numbered voices that are free, or failing that the rest
                    chordLeft = p.size; int n = 0; const int want = juce::jmin (4, p.size);
                    for (bool taken : { false, true }) for (int v = 0; v < 4 && n < want; ++v) if (held (v) == taken) chosen[(size_t) n++] = v;
                    std::sort (chosen.begin(), chosen.begin() + want); step = p.size % 4;
                }
                --chordLeft;
                return chosen[(size_t) (p.rank % juce::jmin (4, p.size))];
            }
            // Played by hand, a chord's notes come one by one: fit this one in between the others.
            if (shared.clock + shared.at - shared.chordAt <= (juce::int64) (0.03 * getSampleRate())) {
                int best = -1, wrong = 99;
                for (int v = 0; v < 4; ++v) if (! held (v)) { int w = 0; for (int o = 0; o < 4; ++o) if (held (o)) w += (o < v) != (voices.getUnchecked (o)->getCurrentlyPlayingNote() < note) ? 1 : 0; if (w < wrong) { wrong = w; best = v; } }
                if (best >= 0) return best;
            }
        }
        const char* const path = order::pattern[order]; const int n = (int) std::strlen (path);
        for (int i = 0; i < n; ++i) { const int v = path[(step + i) % n] - '1'; if (! held (v)) { placed = (step + i) % n; step = (placed + 1) % n; return v; } }
        placed = step % n; step = (placed + 1) % n; return path[placed] - '1';
    }
    mutable int chordLeft = 0, placed = -1;
    juce::SynthesiserVoice* findFreeVoice (juce::SynthesiserSound*, int, int note, bool) const override { last = pick (note); return voices[last]; }
    void noteOn (int channel, int note, float velocity) override { shared.channel = channel; juce::Synthesiser::noteOn (channel, note, velocity); shared.lastStep = placed; }

    void handlePitchWheel (int channel, int value) override {
        const float amount = (float) (value - 8192) / 8192.0f * Voice::bendRange (channel);
        if (channel == 1) { shared.bend = amount; return; }
        // Once a note is let go its channel belongs to the next one.
        for (auto* v : voices) if (auto* mine = static_cast<Voice*> (v); mine->isPlayingChannel (channel) && mine->sustaining()) mine->note.goalBend = amount;
    }
    // In MPE, channel 1 speaks for every note.
    void handleSustainPedal (int channel, bool down) override { for (int c = channel == 1 ? 16 : channel; c >= channel; --c) juce::Synthesiser::handleSustainPedal (c, down); }
    void allNotesOff (int channel, bool tail) override { juce::Synthesiser::allNotesOff (channel == 1 ? 0 : channel, tail); }
    void handleController (int channel, int number, int value) override {
        if (number == 1) shared.wheel = (float) value / 127.0f;
        juce::Synthesiser::handleController (channel, number, value);
    }
};

struct Processor : juce::AudioProcessor {
    std::map<juce::String, int> sections;     // which section each setting belongs to (voice 1's names). Filled in while state is made
    juce::AudioProcessorValueTreeState state;
    CyclingSynth synth;
    engine::Rack rack;
    std::atomic<float> *rawRoute = nullptr, *rawSync = nullptr, *rawGrid = nullptr, *rawOrder = nullptr, *rawFollow = nullptr, *rawKill = nullptr, *rawLock[sec::count] {};
    bool wasKill = false, settled = false;    // settled: the echoes have taken their first times
     squish::Lfo wobble;     // the LFO everyone shares while mod is locked
    std::atomic<bool> killRequested { false };
    // For the window: recent output of each voice, its pan, and what is being played.
    static constexpr int scopeSize = 2048;
    std::array<std::array<std::atomic<float>, scopeSize>, 4> scope {};
    std::array<std::atomic<float>, 4> pans {};
    std::atomic<int> scopeWrite { 0 }, held { 0 }, lasers { 0 }; std::atomic<float> sharedPhase { 0 };

    // A whole sound: every parameter's position, plus the preset it came from. Used by Undo.
    struct Snapshot { std::vector<float> values; juce::var preset, user; };
    std::vector<Snapshot> history;
    int page[sec::count] {};     // the voice you're looking at in each unlocked section

    static juce::AudioProcessorValueTreeState::ParameterLayout layout (std::map<juce::String, int>& sections) {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        using Range = juce::NormalisableRange<float>;
        using Text = std::function<juce::String (float)>;
        const Text percent = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
        const Text time = [] (float v) { return v < 0.00995f ? juce::String (v * 1000.0f, 1) + " ms" : v < 0.9995f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 2) + " s"; };
        const Text stage = [] (float v) { return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 1) + " s"; };
        const Text semis = [] (float v) { return juce::String (juce::roundToInt (v * 24.0f - 12.0f)) + " st"; };
        const Text hertz = [] (float v) { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 1) + " kHz"; };
        auto log = [] (float low, float high) { return Range (low, high, [] (float a, float b, float p) { return a * std::pow (b / a, p); }, [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); }); };
        const Range unit (0.0f, 1.0f), amount (-1.0f, 1.0f), seconds (0.001f, 5.0f, 0.0f, 0.5f), freq = log (100.0f, 10000.0f), delay = log (echo::shortest, echo::longest);
        // Voice 1 first, so a host that only lists some of the settings lists the ones that matter.
        for (int v = 0; v < 4; ++v) {
            int section = 0; const juce::String whose = v == 0 ? juce::String() : " voice " + juce::String (v + 1);
            auto id = [&] (const juce::String& s) { sections[s] = section; return juce::ParameterID { ids::slot (s, v), 1 }; };
            auto add = [&] (const juce::String& s, const juce::String& name, Range range, float position, Text text) {
                l.add (std::make_unique<juce::AudioParameterFloat> (id (s), name + whose, range, range.convertFrom0to1 (position),
                       juce::AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float x, int) { return text (x); })));
            };
            auto choice = [&] (const juce::String& s, const juce::String& name, juce::StringArray names, int start) { l.add (std::make_unique<juce::AudioParameterChoice> (id (s), name + whose, names, start)); };
            auto flag = [&] (const juce::String& s, const juce::String& name, bool start) { l.add (std::make_unique<juce::AudioParameterBool> (id (s), name + whose, start)); };
            for (int t = 0; t < ids::targets; ++t) {
                section = ids::section (t); const auto lower = juce::String (ids::title[t]).toLowerCase();
                add (ids::target[t], ids::title[t], t == ids::cutoff ? freq : t == ids::dTime ? delay : unit, ids::start[t],
                     t == ids::cutoff ? Text ([] (float x) { return juce::String (juce::roundToInt (x)) + " Hz"; }) : t == ids::dTime ? time : t == ids::gPitch ? semis : percent);
                add (ids::amount (t), "Mod to " + lower, amount, 0.5f, percent);
                add (ids::swing (t), "LFO to " + lower, amount, 0.5f, percent);
            }
            section = sec::sound;
            add ("glide", "Glide", unit, 0.0f, percent);
            add ("snap", "Snap", amount, 0.5f, [] (float x) { const int p = juce::roundToInt (x * 100.0f); return p == 0 ? juce::String ("off") : (p > 0 ? "drop " : "pop ") + juce::String (std::abs (p)) + "%"; });
            juce::StringArray waveNames; for (auto* n : waves::name) waveNames.add (n);
            choice ("wave", "Wave", waveNames, 0);
            const char* envNames[] = { "Attack", "Decay", "Sustain", "Release", "Mod attack", "Mod decay", "Mod sustain", "Mod release" };
            for (int e = 0; e < 8; ++e) { section = e < 4 ? sec::volume : sec::mod; add (ids::env[e], envNames[e], e % 4 == 2 ? unit : seconds, ids::envStart[e], e % 4 == 2 ? percent : stage); }
            juce::StringArray shapeNames; for (auto* n : squish::shapeName) shapeNames.add (n);
            choice ("lfoShape", "LFO shape", shapeNames, 0);
            add ("lfoRate", "LFO rate", unit, 0.5f, [] (float x) { return juce::String (lfo::hertz (x, false, 120), 2) + " Hz"; });
            flag ("lfoSync", "LFO sync", true);
            add ("lfoFade", "LFO fade in", unit, 0.0f, [stage] (float x) { const float s = lfo::fade (x); return s <= 0.0005f ? juce::String ("off") : stage (s); });
            section = sec::effects;
            const char* fxNames[] = { "Drive", "Crush", "Grain", "Echo", "Space", "Chorus", "Flanger", "EQ" };
            for (int f = 0; f < engine::effects; ++f) flag (ids::fx[f], juce::String (fxNames[f]) + " on", true);
            const float hz[] = { 20, 280, 1800, 8000 }; const Range pitch = log (20.0f, 20000.0f), gain (-15.0f, 15.0f);
            for (int e = 0; e < 4; ++e) {
                const auto name = "EQ " + juce::String (e + 1); const bool end = e % 3 == 0; const Range q = log (0.3f, end ? 2.0f : 6.0f);
                add (ids::eq (e, "Hz"), name + " frequency", pitch, pitch.convertTo0to1 (hz[e]), hertz);
                add (ids::eq (e, "Db"), name + " gain", gain, 0.5f, [] (float x) { return (x > 0 ? "+" : "") + juce::String (x, 1) + " dB"; });
                add (ids::eq (e, "Q"), name + " q", q, q.convertTo0to1 (1.0f), [] (float x) { return juce::String (x, 1); });
                if (end) { choice (ids::eq (e, "Slope"), name + " slope", { "12 dB", "24 dB", "48 dB" }, 0); flag (ids::eq (e, "Cut"), name + " cut", e == 0); }
            }
            if (v > 0) continue;
            auto plain = [] (const char* s) { return juce::ParameterID { s, 1 }; };
            l.add (std::make_unique<juce::AudioParameterFloat> (plain ("strum"), "Strum", unit, 0.0f, juce::AudioParameterFloatAttributes().withStringFromValueFunction ([stage] (float x, int) { return x < 0.005f ? juce::String ("off") : stage (strum::free (x)); })));
            juce::StringArray orders, grids; for (auto* n : order::name) orders.add (n); for (auto* n : grid::name) grids.add (n);
            l.add (std::make_unique<juce::AudioParameterChoice> (plain ("order"), "Voice order", orders, 0));
            l.add (std::make_unique<juce::AudioParameterChoice> (plain ("grid"), "Chaos grid", grids, 0));
            l.add (std::make_unique<juce::AudioParameterChoice> (plain ("route"), "Echo route", juce::StringArray { "Next", "Across", "Back" }, 0));
            l.add (std::make_unique<juce::AudioParameterBool> (plain ("sync"), "Tempo sync", false));
            l.add (std::make_unique<juce::AudioParameterBool> (plain ("follow"), "Echo follows note", false));
            l.add (std::make_unique<juce::AudioParameterBool> (plain ("kill"), "Kill tails", false));
            // Not for automation: locking copies settings about, which should only happen when you ask.
            for (int s = 0; s < sec::count; ++s) l.add (std::make_unique<juce::AudioParameterBool> (plain (ids::lock[s]), "Lock " + juce::String (sec::name[s]), true, juce::AudioParameterBoolAttributes().withAutomatable (false)));
        }
        return l;
    }
    Processor() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
                  state (*this, nullptr, "state08", layout (sections)) {
        rawRoute = state.getRawParameterValue ("route"); rawSync = state.getRawParameterValue ("sync"); rawGrid = state.getRawParameterValue ("grid");
        rawOrder = state.getRawParameterValue ("order"); rawFollow = state.getRawParameterValue ("follow"); rawKill = state.getRawParameterValue ("kill");
        for (int s = 0; s < sec::count; ++s) rawLock[s] = state.getRawParameterValue (ids::lock[s]);
        for (auto& p : pans) p = 0.5f;
        for (int v = 0; v < 4; ++v) synth.addVoice (new Voice (state, v, synth.shared));
        synth.addSound (new Sound());
    }
    Voice& voice (int i) { return *static_cast<Voice*> (synth.getVoice (i)); }
    bool isBusesLayoutSupported (const BusesLayout& b) const override { return b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void prepareToPlay (double sr, int block) override {
        readLocks(); synth.setCurrentPlaybackSampleRate (sr); synth.shared.clock = 0; synth.shared.chordAt = -1000000;
        for (int v = 0; v < 4; ++v) voice (v).prepare (sr, block);
        rack.prepare (sr); synth.shared.lfo.assign ((size_t) block, 0.0f); wasKill = rawKill->load() > 0.5f; settled = false;
        for (int v = 0; v < 4; ++v) { auto& e = rack.lanes[(size_t) v].eq; voice (v).readEq (e.want); e.jump(); }
    }
    void releaseResources() override {}

    void readLocks() { for (int s = 0; s < sec::count; ++s) synth.shared.locked[s] = rawLock[s]->load() > 0.5f; }

    // Follows the host's tempo: the echoes (echo[v] is 0 when Sync is off), stutters, strum and the chaos grid.
    void followTempo (float echo[4], int num) {
        double bpm = 120.0; juce::Optional<double> beat;
        if (auto* head = getPlayHead()) if (const auto p = head->getPosition()) {
            if (const auto b = p->getBpm()) if (*b > 0) bpm = *b;
            if (p->getIsPlaying()) beat = p->getPpqPosition();
        }
        auto follow = [&] (float& length, float& position, double beats) {
            length = (float) (getSampleRate() * beats * 60.0 / juce::jmax (20.0, bpm));
            if (! beat || beats <= 0) return;
            double within = std::fmod (*beat / beats, 1.0); if (within < 0) within += 1.0;
            const float now = (float) within * length;
            // If the grid line fell exactly between two blocks, let it count.
            position = now < position - 0.5f * length ? length : now;
        };
        const bool synced = rawSync->load() > 0.5f;
        synth.shared.bpm = bpm; synth.shared.synced = synced;
        follow (rack.gridLength, rack.gridPosition, synced ? 0.25 : 0.0);   // a sixteenth
        follow (rack.chaosLength, rack.chaosPosition, grid::beats[juce::jlimit (0, 4, juce::roundToInt (rawGrid->load()))]);
        const bool tuned = synth.shared.follow = rawFollow->load() > 0.5f;
        for (int v = 0; v < 4; ++v) echo[v] = synced && ! tuned ? division::seconds (voice (v).position (ids::dTime), bpm, v, voice (v).raw[ids::dSplit]) : 0.0f;
        // The shared LFO. Synced, it keeps its place in the bar while the host plays.
        auto& first = voice (0); const bool locked = first.rawShape[ids::lfoSync] > 0.5f;
        const float hz = lfo::hertz (first.rawShape[ids::lfoRate], locked, bpm);
        if (beat && locked) {
            const double beats = lfo::beats[lfo::fromKnob (first.rawShape[ids::lfoRate])]; double place = std::fmod (*beat / beats, 1.0); if (place < 0) place += 1.0;
            if (std::abs (place - wobble.phase) > 0.0005) wobble.phase = (float) place;
        }
        auto& out = synth.shared.lfo; if ((int) out.size() < num) out.resize ((size_t) num);
        for (int i = 0; i < num; ++i) out[(size_t) i] = wobble.next (juce::roundToInt ((float) first.rawShape[ids::shape]), hz, (float) getSampleRate());
        sharedPhase = wobble.phase;
    }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        audio.clear();
        const int num = audio.getNumSamples();
        if (num == 0) return;
        readLocks();
        for (int v = 0; v < 4; ++v) { voice (v).beginBlock (num); voice (v).readEq (rack.lanes[(size_t) v].eq.want); }
        float echoTime[4]; followTempo (echoTime, num);
        synth.setOrder (juce::jlimit (0, (int) order::count - 1, juce::roundToInt (rawOrder->load()))); synth.preparePlan (midi, getSampleRate());
        synth.shared.at = 0; synth.renderNextBlock (audio, midi, 0, num); synth.shared.clock += num;
        rack.route = juce::roundToInt (rawRoute->load());
        auto* outL = audio.getWritePointer (0); auto* outR = audio.getWritePointer (1);
        int w = scopeWrite.load();
        for (int i = 0; i < num; ++i) {
            float in[4], out[4];
            engine::Controls c[4];
            for (int v = 0; v < 4; ++v) c[v] = voice (v).controls (i, in[v], echoTime[v]);
            if (! settled) { settled = true; for (int v = 0; v < 4; ++v) rack.lanes[(size_t) v].echoTime = c[v].dTime; }
            rack.process (in, c, outL[i], outR[i], out);
            for (int v = 0; v < 4; ++v) scope[(size_t) v][(size_t) w].store (out[v], std::memory_order_relaxed);
            w = (w + 1) % scopeSize;
        }
        scopeWrite = w;
        int down = 0;
        for (int v = 0; v < 4; ++v) { pans[(size_t) v] = rack.lanes[(size_t) v].pan; if (voice (v).sustaining()) ++down; }
        held = down; lasers = rack.lasers;
        // Safety soft clip: only touches peaks above 0.8, so stacked feedback can't blast out.
        for (int c = 0; c < audio.getNumChannels(); ++c)
            for (auto* x = audio.getWritePointer (c), *end = x + num; x != end; ++x)
                if (std::abs (*x) > 0.8f) *x = std::copysign (0.8f + 0.18f * std::tanh ((std::abs (*x) - 0.8f) / 0.18f), *x);
        // The button, or the automation switching on. Either way it cuts once.
        const bool killOn = rawKill->load() > 0.5f, struck = killOn && ! wasKill; wasKill = killOn;
        if (killRequested.exchange (false) || struck) {
            audio.applyGainRamp (0, num, 1.0f, 0.0f);
            synth.allNotesOff (0, false);
            for (int v = 0; v < 4; ++v) voice (v).silence();
            rack.clear();
        }
    }

    // ---- whole sounds (message thread only) ----
    void set (const juce::String& id, float position) {
        if (auto* p = state.getParameter (id)) {
            position = juce::jlimit (0.0f, 1.0f, position);
            if (std::abs (p->getValue() - position) < 1.0e-6f) return;
            p->beginChangeGesture(); p->setValueNotifyingHost (position); p->endChangeGesture();
        }
    }
    // ---- sections and voices ----
    bool isLocked (int section) const { return rawLock[section]->load() > 0.5f; }
    int sectionOf (const juce::String& id) const { const auto found = sections.find (ids::baseOf (id)); return found == sections.end() ? -1 : found->second; }
    // The setting you see: everyone's, or the chosen voice's.
    juce::String shown (const juce::String& id) const { const int s = sectionOf (id); return s < 0 || isLocked (s) ? id : ids::slot (id, page[s]); }
    void copyVoice (int section, int from) {
        for (const auto& [id, s] : sections) if (s == section) { const float x = state.getParameter (ids::slot (id, from))->getValue(); for (int v = 0; v < 4; ++v) if (v != from) set (ids::slot (id, v), x); }
    }
    // Unlocking starts all four from the shared settings. Locking copies the voice you're looking at to the others.
    void setLocked (int section, bool on) {
        if (on == isLocked (section)) return;
        remember(); copyVoice (section, on ? page[section] : 0); page[section] = 0; set (ids::lock[section], on ? 1.0f : 0.0f);
    }
    // Settings that are part of a sound. Kill tails is a switch you throw, and a locked section only has voice 1's.
    bool counts (const juce::String& id) const { const int s = sectionOf (id); return id != "kill" && ! (s >= 0 && ids::voiceOf (id) > 0 && isLocked (s)); }

    Snapshot snapshot() const {
        Snapshot s;
        for (auto* p : getParameters()) s.values.push_back (p->getValue());
        s.preset = state.state["preset"]; s.user = state.state["presetUser"];
        return s;
    }
    void remember() { history.push_back (snapshot()); if (history.size() > 50) history.erase (history.begin()); }
    bool undo() {
        if (history.empty()) return false;
        const auto s = history.back(); history.pop_back();
        const auto& all = getParameters();
        for (int i = 0; i < all.size(); ++i)
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (all[i]); p != nullptr && p->getParameterID() != "kill") set (p->getParameterID(), s.values[(size_t) i]);
        state.state.setProperty ("preset", s.preset, nullptr); state.state.setProperty ("presetUser", s.user, nullptr);
        return true;
    }
    // New sound within safe ranges. Volume, chaos, the EQ and the locks are left alone. Unlocked sections get a different roll for each voice.
    void randomise() {
        auto& rng = juce::Random::getSystemRandom();
        auto any = [&rng] { return rng.nextFloat(); };
        auto between = [&] (float a, float b) { return a + (b - a) * any(); };
        auto maybe = [&] (float chance, float a, float b) { return any() < chance ? between (a, b) : 0.0f; };
        const float pitches[] = { 0.0f, 5.0f / 24.0f, 0.5f, 19.0f / 24.0f, 1.0f };
        for (int voice = 0; voice < 4; ++voice) {
            auto put = [&] (const juce::String& id, float x) { const int s = sectionOf (id); if (voice == 0 || ! isLocked (s)) set (ids::slot (id, voice), x); };
            const std::pair<int, float> values[] = {
                { ids::cutoff, between (0.24f, 0.89f) }, { ids::spread, between (0.2f, 1.0f) }, { ids::pd, any() },
                { ids::drift, maybe (0.5f, 0.1f, 0.7f) }, { ids::speed, any() },
                { ids::drive, maybe (0.35f, 0.1f, 0.8f) }, { ids::fold, maybe (0.2f, 0.1f, 0.7f) },
                { ids::bits, maybe (0.2f, 0.1f, 0.7f) }, { ids::rate, maybe (0.2f, 0.1f, 0.6f) },
                { ids::chMix, maybe (0.3f, 0.2f, 0.8f) }, { ids::chRate, any() }, { ids::flMix, maybe (0.2f, 0.2f, 0.8f) }, { ids::flRate, between (0, 0.7f) },
                { ids::gMix, maybe (0.4f, 0.2f, 0.9f) }, { ids::gSize, any() }, { ids::gScatter, any() }, { ids::gPitch, pitches[rng.nextInt (5)] },
                { ids::dTime, any() < 0.15f ? between (0.05f, 0.4f) : between (0.52f, 0.92f) }, { ids::dFeed, between (0.1f, 0.7f) }, { ids::dMix, maybe (0.6f, 0.1f, 0.6f) }, { ids::dCross, any() },
                { ids::rSize, between (0.3f, 0.9f) }, { ids::rMix, maybe (0.65f, 0.1f, 0.6f) }, { ids::shimmer, maybe (0.3f, 0.2f, 0.8f) },
                { ids::chWidth, any() }, { ids::flWidth, any() }, { ids::gSpray, maybe (0.6f, 0.2f, 1.0f) }, { ids::dSplit, maybe (0.3f, 0.2f, 1.0f) },
                { ids::material, maybe (0.25f, 0.1f, 1.0f) }, { ids::reso, maybe (0.35f, 0.1f, 0.7f) }, { ids::blur, maybe (0.2f, 0.15f, 0.9f) } };
            for (const auto& [t, v] : values) {
                put (ids::target[t], v);
                put (ids::amount (t), any() < 0.18f ? 0.5f + 0.5f * between (-0.4f, 0.5f) : 0.5f);
                put (ids::swing (t), any() < 0.1f ? 0.5f + 0.5f * between (-0.3f, 0.3f) : 0.5f);
            }
            const float envelopes[] = { between (0, 0.4f), between (0.1f, 0.45f), between (0.3f, 1.0f), between (0.1f, 0.55f),
                                        between (0, 0.4f), between (0.1f, 0.55f), between (0, 0.5f), between (0.1f, 0.45f) };
            for (int e = 0; e < 8; ++e) put (ids::env[e], envelopes[e]);
            put ("lfoShape", (float) rng.nextInt (squish::shapes) / (float) (squish::shapes - 1)); put ("lfoRate", between (0.2f, 0.9f)); put ("lfoFade", maybe (0.3f, 0.2f, 0.7f));
            for (int f = 0; f < engine::eqFx; ++f) put (ids::fx[f], 1.0f);
            put ("wave", (float) rng.nextInt (waves::count) / (float) (waves::count - 1));
            put ("snap", 0.5f + 0.5f * (any() < 0.5f ? -1.0f : 1.0f) * maybe (0.25f, 0.2f, 0.8f));
        }
        set ("route", (float) rng.nextInt (3) * 0.5f); set ("strum", maybe (0.25f, 0.2f, 0.7f));
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Four Voice v08"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool supportsMPE() const override { return true; }
    double getTailLengthSeconds() const override { return 12.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary (*x, d); }
    void setStateInformation (const void* d, int n) override {
        if (auto x = getXmlFromBinary (d, n)) if (x->hasTagName (state.state.getType())) state.replaceState (juce::ValueTree::fromXml (*x));
    }
};

#include "Presets.h"
#include "Editor.h"
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
