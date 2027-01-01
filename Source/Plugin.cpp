#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "Engine.h"

// One set of controls for the whole synth. The four voices stay hidden underneath:
// they fan out with Spread, each has its own effects, and each follows its own mod envelope.
namespace ids {
    // Knobs the mod envelope can move.
    enum { vol, cutoff, spread, pd, drift, speed, chaos, drive, fold, bits, rate, chMix, chRate, flMix, flRate,
           gMix, gSize, gScatter, gPitch, dTime, dFeed, dMix, dCross, rSize, rMix, shimmer, targets };
    static const char* target[targets] = { "vol", "cutoff", "spread", "pd", "drift", "speed", "chaos", "drive", "fold", "bits", "rate",
           "chMix", "chRate", "flMix", "flRate", "gMix", "gSize", "gScatter", "gPitch", "dTime", "dFeed", "dMix", "dCross", "rSize", "rMix", "shimmer" };
    static const char* title[targets] = { "Volume", "Cutoff", "Spread", "Bend", "Drift", "Drift speed", "Chaos", "Drive", "Fold", "Bits", "Rate",
           "Chorus", "Chorus speed", "Flanger", "Flanger speed", "Grain mix", "Grain size", "Grain scatter", "Grain pitch",
           "Echo time", "Echo feedback", "Echo mix", "Echo cross", "Space size", "Space mix", "Shimmer" };
    // Starting positions, 0 to 1.
    static const float start[targets] = { 0.8f, 0.65f, 0.6f, 0, 0, 0.3f, 0, 0, 0, 0, 0, 0, 0.35f, 0, 0.25f,
           0, 0.3f, 0.3f, 0.5f, 0.19f, 0.4f, 0, 0.5f, 0.6f, 0.2f, 0 };
    static const char* env[8] = { "a", "d", "s", "r", "ma", "md", "ms", "mr" };
    static const float envStart[8] = { 0.03f, 0.14f, 0.7f, 0.245f, 0.03f, 0.316f, 0, 0.245f };
    static const char* fx[engine::effects] = { "driveOn", "crushOn", "grainOn", "delayOn", "revOn", "chorusOn", "flangerOn" };
    inline juce::String amount (int t) { return juce::String (target[t]) + "Mod"; }
    inline juce::String on (int effect, int voice) { return fx[effect] + juce::String (voice + 1); }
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
}

struct Sound : juce::SynthesiserSound {
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

// What the voices share, and what the window wants to know about the playing.
struct Shared {
    float lastHz = 0, wheel = 0;
    std::atomic<int> lastVoice { -1 }, lastNote { 60 }, notes { 0 };
};

// One voice = saw -> bend -> filter -> envelope. The effects run afterwards in engine::Rack,
// which keeps going after the note so tails ring out.
struct Voice : juce::SynthesiserVoice {
    using Params = juce::AudioProcessorValueTreeState;
    Shared& shared; const int index;
    std::atomic<float>* raw[ids::targets]; std::atomic<float>* rawMod[ids::targets];
    std::atomic<float>* rawEnv[8]; std::atomic<float>* rawOn[engine::effects]; std::atomic<float>* rawGlide;
    juce::SmoothedValue<float> knob[ids::targets], mod[ids::targets], on[engine::effects];
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::ADSR env, modEnv;
    juce::ADSR::Parameters envSet, modSet;
    std::vector<float> dry, modTrace;
    double phase = 0.0;
    float level = 0, hz = 220, goalHz = 220, bend = 0, goalBend = 0, vibrato = 0, wheel = 0;
    float last = 0, leftover = 0;                        // fades out a stolen note instead of cutting it
    float cut = 11, cutMod = 0, warp = 0, warpMod = 0;   // smoothed here, sample by sample
    std::atomic<float> envLevel { 0 }, modLevel { 0 };

    Voice (Params& state, int i, Shared& s) : shared (s), index (i) {
        for (int t = 0; t < ids::targets; ++t) { raw[t] = state.getRawParameterValue (ids::target[t]); rawMod[t] = state.getRawParameterValue (ids::amount (t)); }
        for (int e = 0; e < 8; ++e) rawEnv[e] = state.getRawParameterValue (ids::env[e]);
        for (int f = 0; f < engine::effects; ++f) rawOn[f] = state.getRawParameterValue (ids::on (f, i));
        rawGlide = state.getRawParameterValue ("glide");
    }
    void prepare (double sr, int block) {
        filter.prepare ({ sr, (juce::uint32) block, 1 });
        env.setSampleRate (sr); modEnv.setSampleRate (sr);
        for (int t = 0; t < ids::targets; ++t) {
            knob[t].reset (sr, 0.02); knob[t].setCurrentAndTargetValue (raw[t]->load());
            mod[t].reset (sr, 0.02);  mod[t].setCurrentAndTargetValue (rawMod[t]->load());
        }
        for (int f = 0; f < engine::effects; ++f) { on[f].reset (sr, 0.02); on[f].setCurrentAndTargetValue (rawOn[f]->load()); }
        dry.assign ((size_t) block, 0.0f); modTrace.assign ((size_t) block, 0.0f);
        silence(); snap(); updateEnvelopes (true);
    }
    void snap() { cut = std::log2 (raw[ids::cutoff]->load()); cutMod = rawMod[ids::cutoff]->load(); warp = raw[ids::pd]->load(); warpMod = rawMod[ids::pd]->load(); }
    void silence() { env.reset(); modEnv.reset(); filter.reset(); last = leftover = 0; clearCurrentNote(); }
    void updateEnvelopes (bool force = false) {
        auto apply = [this, force] (juce::ADSR& e, juce::ADSR::Parameters& previous, int first) {
            const juce::ADSR::Parameters p { rawEnv[first]->load(), rawEnv[first + 1]->load(), rawEnv[first + 2]->load(), rawEnv[first + 3]->load() };
            if (force || p.attack != previous.attack || p.decay != previous.decay || p.sustain != previous.sustain || p.release != previous.release)
                e.setParameters (previous = p);
        };
        apply (env, envSet, 0); apply (modEnv, modSet, 4);
    }
    bool canPlaySound (juce::SynthesiserSound*) override { return true; }
    void startNote (int note, float velocity, juce::SynthesiserSound*, int wheelPosition) override {
        leftover += last;
        goalHz = (float) juce::MidiMessage::getMidiNoteInHertz (note);
        hz = rawGlide->load() > 0.0f && shared.lastHz > 0.0f ? shared.lastHz : goalHz;
        shared.lastHz = goalHz;
        pitchWheelMoved (wheelPosition); bend = goalBend;
        phase = 0.0; level = velocity * 0.2f; last = 0; filter.reset(); snap();
        env.reset(); modEnv.reset(); updateEnvelopes (true);
        env.noteOn(); modEnv.noteOn();
        shared.lastVoice = index; shared.lastNote = note; ++shared.notes;
    }
    void stopNote (float, bool tail) override {
        if (tail) { env.noteOff(); modEnv.noteOff(); return; }
        leftover += last; last = 0;
        env.reset(); modEnv.reset(); clearCurrentNote();
    }
    void pitchWheelMoved (int value) override { goalBend = (float) (value - 8192) / 8192.0f * 2.0f; }   // two semitones each way
    void controllerMoved (int, int) override {}

    void beginBlock (int num) {
        if ((int) dry.size() < num) { dry.resize ((size_t) num); modTrace.resize ((size_t) num); }
        std::fill (dry.begin(), dry.end(), 0.0f); std::fill (modTrace.begin(), modTrace.end(), 0.0f);
        updateEnvelopes();
        for (int t = 0; t < ids::targets; ++t) { knob[t].setTargetValue (raw[t]->load()); mod[t].setTargetValue (rawMod[t]->load()); }
        for (int f = 0; f < engine::effects; ++f) on[f].setTargetValue (rawOn[f]->load());
        if (! isVoiceActive()) { envLevel = 0; modLevel = 0; }
    }

    void renderNextBlock (juce::AudioBuffer<float>&, int start, int num) override {
        const float sr = (float) getSampleRate();
        if (leftover != 0.0f) {
            const float fade = std::exp (-1.0f / (0.0015f * sr));
            for (int i = start; i < start + num; ++i) { dry[(size_t) i] += leftover; leftover *= fade; }
            if (std::abs (leftover) < 1.0e-6f) leftover = 0;
        }
        if (! isVoiceActive()) return;
        const float maxCutoff = sr * 0.45f, ease = 1.0f - std::exp (-1.0f / (0.008f * sr)), glide = rawGlide->load();
        const float slide = glide > 0.0f ? 1.0f - std::exp (-1.0f / (sr * (0.005f + 0.25f * glide * glide))) : 1.0f;
        const float cutGoal = std::log2 (raw[ids::cutoff]->load()), cutModGoal = rawMod[ids::cutoff]->load();
        const float warpGoal = raw[ids::pd]->load(), warpModGoal = rawMod[ids::pd]->load();
        float e = 0, m = 0;
        for (int i = start; i < start + num; ++i) {
            m = modEnv.getNextSample();
            modTrace[(size_t) i] = m;
            cut += ease * (cutGoal - cut); cutMod += ease * (cutModGoal - cutMod);
            warp += ease * (warpGoal - warp); warpMod += ease * (warpModGoal - warpMod);
            bend += ease * (goalBend - bend); wheel += ease * (shared.wheel - wheel); hz += slide * (goalHz - hz);
            vibrato += 5.5f / sr; if (vibrato >= 1) vibrato -= 1;
            const float semis = bend + 0.5f * wheel * std::sin (engine::twoPi * vibrato);
            const float pitch = semis == 0.0f ? hz : hz * std::exp2 (semis / 12.0f);
            const float pd = juce::jlimit (0.0f, 1.0f, warp + warpMod * m);
            const float knee = 0.5f - 0.4f * pd, mid = 0.5f + 0.4f * pd, ph = (float) phase;
            const float bent = ph < knee ? ph * mid / knee : mid + (ph - knee) * (1.0f - mid) / (1.0f - knee);
            const float wave = 2.0f * bent - 1.0f - (mid - knee);
            phase += pitch / sr; if (phase >= 1.0) phase -= 1.0;
            filter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, std::exp2 (cut + 6.0f * cutMod * m)));
            e = env.getNextSample();
            last = filter.processSample (0, wave) * e * level;
            dry[(size_t) i] += last;
            if (! env.isActive()) { last = 0; clearCurrentNote(); break; }
        }
        envLevel = e; modLevel = m;
    }

    // Knob values for sample i, with the mod envelope applied. Also returns the volume-scaled dry signal.
    // syncedEcho is the echo time in seconds when Sync is on, or 0.
    engine::Controls controls (int i, float& sample, float syncedEcho) {
        const float m = modTrace[(size_t) i];
        float v[ids::targets];
        for (int t = 0; t < ids::targets; ++t) {
            const float k = knob[t].getNextValue(), a = mod[t].getNextValue();
            if (t == ids::vol)        v[t] = k * (a >= 0.0f ? 1.0f - a + a * m : 1.0f + a * m);
            else if (t == ids::dTime) v[t] = juce::jlimit (0.02f, 2.2f, (syncedEcho > 0.0f ? syncedEcho : k) + a * m * 0.5f);
            else                      v[t] = juce::jlimit (0.0f, 1.0f, k + a * m);
        }
        sample = dry[(size_t) i] * v[ids::vol];
        engine::Controls c;
        c.spread = v[ids::spread]; c.drift = v[ids::drift]; c.speed = v[ids::speed]; c.chaos = v[ids::chaos];
        c.drive = v[ids::drive]; c.fold = v[ids::fold]; c.bits = v[ids::bits]; c.rate = v[ids::rate];
        c.chMix = v[ids::chMix]; c.chRate = v[ids::chRate]; c.flMix = v[ids::flMix]; c.flRate = v[ids::flRate];
        c.gMix = v[ids::gMix]; c.gSize = v[ids::gSize]; c.gScatter = v[ids::gScatter]; c.gPitch = v[ids::gPitch];
        c.dTime = v[ids::dTime]; c.dFeed = v[ids::dFeed]; c.dMix = v[ids::dMix]; c.dCross = v[ids::dCross];
        c.rSize = v[ids::rSize]; c.rMix = v[ids::rMix]; c.shimmer = v[ids::shimmer];
        for (int f = 0; f < engine::effects; ++f) c.on[f] = on[f].getNextValue();
        return c;
    }
};

// Hands out voices in turn (1, 2, 3, 4, 1 ...).
struct CyclingSynth : juce::Synthesiser {
    Shared shared;
    mutable int next = 0;
    juce::SynthesiserVoice* findFreeVoice (juce::SynthesiserSound*, int, int, bool steal) const override {
        const int n = voices.size();
        for (int i = 0; i < n; ++i) {
            const int v = (next + i) % n;
            if (! voices[v]->isVoiceActive()) { next = (v + 1) % n; return voices[v]; }
        }
        if (! steal) return nullptr;
        const int v = next; next = (v + 1) % n; return voices[v];
    }
    void handleController (int channel, int number, int value) override {
        if (number == 1) shared.wheel = (float) value / 127.0f;
        juce::Synthesiser::handleController (channel, number, value);
    }
};

struct Processor : juce::AudioProcessor {
    juce::AudioProcessorValueTreeState state;
    CyclingSynth synth;
    engine::Rack rack;
    std::atomic<float> *rawRoute = nullptr, *rawSync = nullptr;
    std::atomic<bool> killRequested { false };
    // For the window: recent output of each voice, its pan, and what is being played.
    static constexpr int scopeSize = 2048;
    std::array<std::array<std::atomic<float>, scopeSize>, 4> scope {};
    std::array<std::atomic<float>, 4> pans {};
    std::atomic<int> scopeWrite { 0 }, held { 0 }, lasers { 0 };

    // A whole sound: every parameter's position, plus the preset it came from. Used by Undo.
    struct Snapshot { std::vector<float> values; juce::var preset, user; };
    std::vector<Snapshot> history;

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        using Range = juce::NormalisableRange<float>;
        using Text = std::function<juce::String (float)>;
        auto add = [&l] (const juce::String& id, const juce::String& name, Range range, float position, Text text) {
            const float def = range.convertFrom0to1 (position);
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def,
                   juce::AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
        };
        const Text percent = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
        const Text hertz = [] (float v) { return juce::String (juce::roundToInt (v)) + " Hz"; };
        const Text time = [] (float v) { return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 1) + " s"; };
        const Text semis = [] (float v) { return juce::String (juce::roundToInt (v * 24.0f - 12.0f)) + " st"; };
        const Range unit (0.0f, 1.0f), amount (-1.0f, 1.0f), seconds (0.001f, 5.0f, 0.0f, 0.5f);
        const Range freq (100.0f, 10000.0f,
                          [] (float a, float b, float p) { return a * std::pow (b / a, p); },
                          [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); });
        for (int t = 0; t < ids::targets; ++t) {
            add (ids::target[t], ids::title[t], t == ids::cutoff ? freq : t == ids::dTime ? Range (0.02f, 1.5f) : unit, ids::start[t],
                 t == ids::cutoff ? hertz : t == ids::dTime ? time : t == ids::gPitch ? semis : percent);
            add (ids::amount (t), "Mod to " + juce::String (ids::title[t]).toLowerCase(), amount, 0.5f, percent);
        }
        add ("glide", "Glide", unit, 0.0f, percent);
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "route", 1 }, "Echo route",
               juce::StringArray { "Next", "Across", "Back" }, 0));
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "sync", 1 }, "Tempo sync", false));
        const char* envNames[] = { "Attack", "Decay", "Sustain", "Release", "Mod attack", "Mod decay", "Mod sustain", "Mod release" };
        for (int e = 0; e < 8; ++e) add (ids::env[e], envNames[e], e % 4 == 2 ? unit : seconds, ids::envStart[e], e % 4 == 2 ? percent : time);
        const char* fxNames[] = { "Drive", "Crush", "Grain", "Echo", "Space", "Chorus", "Flanger" };
        for (int f = 0; f < engine::effects; ++f)
            for (int v = 0; v < 4; ++v)
                l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { ids::on (f, v), 1 },
                       juce::String (fxNames[f]) + " on voice " + juce::String (v + 1), true));
        return l;
    }
    Processor() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
                  state (*this, nullptr, "state06", layout()) {
        rawRoute = state.getRawParameterValue ("route"); rawSync = state.getRawParameterValue ("sync");
        for (auto& p : pans) p = 0.5f;
        for (int v = 0; v < 4; ++v) synth.addVoice (new Voice (state, v, synth.shared));
        synth.addSound (new Sound());
    }
    Voice& voice (int i) { return *static_cast<Voice*> (synth.getVoice (i)); }
    bool isBusesLayoutSupported (const BusesLayout& b) const override { return b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void prepareToPlay (double sr, int block) override {
        synth.setCurrentPlaybackSampleRate (sr);
        for (int v = 0; v < 4; ++v) voice (v).prepare (sr, block);
        rack.prepare (sr);
    }
    void releaseResources() override {}

    // Follows the host's tempo. Returns the synced echo time, or 0 when Sync is off.
    float followTempo() {
        if (rawSync->load() < 0.5f) { rack.gridLength = 0; return 0; }
        double bpm = 120.0; juce::Optional<double> beat;
        if (auto* head = getPlayHead()) if (const auto p = head->getPosition()) {
            if (const auto b = p->getBpm()) if (*b > 0) bpm = *b;
            if (p->getIsPlaying()) beat = p->getPpqPosition();
        }
        rack.gridLength = (float) (getSampleRate() * 15.0 / juce::jmax (20.0, bpm));   // a sixteenth
        if (beat) {
            double within = std::fmod (*beat * 4.0, 1.0); if (within < 0) within += 1.0;
            const float position = (float) within * rack.gridLength;
            // If the grid line fell exactly between two blocks, let it count.
            rack.gridPosition = position < rack.gridPosition - 0.5f * rack.gridLength ? rack.gridLength : position;
        }
        auto* time = state.getParameter ("dTime");
        return division::seconds (time->getValue(), bpm);
    }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        audio.clear();
        const int num = audio.getNumSamples();
        if (num == 0) return;
        for (int v = 0; v < 4; ++v) voice (v).beginBlock (num);
        synth.renderNextBlock (audio, midi, 0, num);
        rack.route = juce::roundToInt (rawRoute->load());
        const float echoTime = followTempo();
        auto* outL = audio.getWritePointer (0); auto* outR = audio.getWritePointer (1);
        int w = scopeWrite.load();
        for (int i = 0; i < num; ++i) {
            float in[4], out[4];
            engine::Controls c[4];
            for (int v = 0; v < 4; ++v) c[v] = voice (v).controls (i, in[v], echoTime);
            rack.process (in, c, outL[i], outR[i], out);
            for (int v = 0; v < 4; ++v) scope[(size_t) v][(size_t) w].store (out[v], std::memory_order_relaxed);
            w = (w + 1) % scopeSize;
        }
        scopeWrite = w;
        int down = 0;
        for (int v = 0; v < 4; ++v) { pans[(size_t) v] = rack.lanes[(size_t) v].pan; if (voice (v).isVoiceActive() && voice (v).isKeyDown()) ++down; }
        held = down; lasers = rack.lasers;
        // Safety soft clip: only touches peaks above 0.8, so stacked feedback can't blast out.
        for (int c = 0; c < audio.getNumChannels(); ++c)
            for (auto* x = audio.getWritePointer (c), *end = x + num; x != end; ++x)
                if (std::abs (*x) > 0.8f) *x = std::copysign (0.8f + 0.18f * std::tanh ((std::abs (*x) - 0.8f) / 0.18f), *x);
        if (killRequested.exchange (false)) {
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
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (all[i])) set (p->getParameterID(), s.values[(size_t) i]);
        state.state.setProperty ("preset", s.preset, nullptr); state.state.setProperty ("presetUser", s.user, nullptr);
        return true;
    }
    // New sound within safe ranges. Volume and Chaos are left alone.
    void randomise() {
        auto& rng = juce::Random::getSystemRandom();
        auto any = [&rng] { return rng.nextFloat(); };
        auto between = [&] (float a, float b) { return a + (b - a) * any(); };
        auto maybe = [&] (float chance, float a, float b) { return any() < chance ? between (a, b) : 0.0f; };
        const float pitches[] = { 0.0f, 5.0f / 24.0f, 0.5f, 19.0f / 24.0f, 1.0f };
        const std::pair<int, float> values[] = {
            { ids::cutoff, between (0.24f, 0.89f) }, { ids::spread, between (0.2f, 1.0f) }, { ids::pd, any() },
            { ids::drift, maybe (0.5f, 0.1f, 0.7f) }, { ids::speed, any() },
            { ids::drive, maybe (0.4f, 0.1f, 0.8f) }, { ids::fold, maybe (0.25f, 0.1f, 0.7f) },
            { ids::bits, maybe (0.25f, 0.1f, 0.7f) }, { ids::rate, maybe (0.25f, 0.1f, 0.6f) },
            { ids::chMix, maybe (0.35f, 0.2f, 0.8f) }, { ids::chRate, any() }, { ids::flMix, maybe (0.25f, 0.2f, 0.8f) }, { ids::flRate, between (0, 0.7f) },
            { ids::gMix, maybe (0.5f, 0.2f, 0.9f) }, { ids::gSize, any() }, { ids::gScatter, any() }, { ids::gPitch, pitches[rng.nextInt (5)] },
            { ids::dTime, between (0.02f, 0.53f) }, { ids::dFeed, between (0.1f, 0.7f) }, { ids::dMix, maybe (0.7f, 0.1f, 0.6f) }, { ids::dCross, any() },
            { ids::rSize, between (0.3f, 0.9f) }, { ids::rMix, maybe (0.7f, 0.1f, 0.6f) }, { ids::shimmer, maybe (0.35f, 0.2f, 0.8f) } };
        for (const auto& [t, v] : values) {
            set (ids::target[t], v);
            set (ids::amount (t), any() < 0.2f ? 0.5f + 0.5f * between (-0.4f, 0.5f) : 0.5f);
        }
        const float envelopes[] = { between (0, 0.4f), between (0.1f, 0.45f), between (0.3f, 1.0f), between (0.1f, 0.55f),
                                    between (0, 0.4f), between (0.1f, 0.55f), between (0, 0.5f), between (0.1f, 0.45f) };
        for (int e = 0; e < 8; ++e) set (ids::env[e], envelopes[e]);
        for (int f = 0; f < engine::effects; ++f)
            for (int v = 0; v < 4; ++v) set (ids::on (f, v), any() < 0.65f ? 1.0f : 0.0f);
        set ("route", (float) rng.nextInt (3) * 0.5f);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Four Voice v06"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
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
