#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

// One set of controls for the whole synth. The four voices stay hidden underneath:
// they fan out with Spread, each has its own effects, and each follows its own mod envelope.
namespace ids {
    // Knobs the mod envelope can be dragged onto, then the two envelopes.
    enum { vol, cutoff, spread, pd, drive, dTime, dFeed, dMix, rSize, rMix, targets };
    static const char* target[targets] = { "vol", "cutoff", "spread", "pd", "drive", "dTime", "dFeed", "dMix", "rSize", "rMix" };
    static const char* env[8] = { "a", "d", "s", "r", "ma", "md", "ms", "mr" };
    static const char* fx[3] = { "driveOn", "delayOn", "revOn" };
    inline juce::String amount (int t) { return juce::String (target[t]) + "Mod"; }
    inline juce::String on (int effect, int voice) { return fx[effect] + juce::String (voice + 1); }
}

struct Sound : juce::SynthesiserSound {
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

// One voice = saw -> phase distortion -> filter -> envelope -> drive -> pan -> delay -> reverb.
// Each voice writes to its own buffer, and keeps its effects running after the note so tails ring out.
struct Voice : juce::SynthesiserVoice {
    using Params = juce::AudioProcessorValueTreeState;
    const int index;
    std::atomic<float>* raw[ids::targets]; std::atomic<float>* rawMod[ids::targets];
    std::atomic<float>* rawEnv[8]; std::atomic<float>* rawOn[3];
    juce::SmoothedValue<float> knob[ids::targets], mod[ids::targets], on[3];
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delay[2];
    juce::Reverb reverb;
    juce::ADSR env, modEnv;
    juce::ADSR::Parameters envSet, modSet;
    juce::AudioBuffer<float> dry;
    std::vector<float> modTrace;
    double phase = 0.0, step = 0.0;
    float level = 0.0f, glideTime = 0.3f, lastMod = 0.0f;

    Voice (Params& state, int i) : index (i) {
        for (int t = 0; t < ids::targets; ++t) { raw[t] = state.getRawParameterValue (ids::target[t]); rawMod[t] = state.getRawParameterValue (ids::amount (t)); }
        for (int e = 0; e < 8; ++e) rawEnv[e] = state.getRawParameterValue (ids::env[e]);
        for (int f = 0; f < 3; ++f) rawOn[f] = state.getRawParameterValue (ids::on (f, i));
    }
    void prepare (double sr, int block) {
        filter.prepare ({ sr, (juce::uint32) block, 1 });
        env.setSampleRate (sr); modEnv.setSampleRate (sr);
        for (int t = 0; t < ids::targets; ++t) {
            knob[t].reset (sr, 0.02); knob[t].setCurrentAndTargetValue (raw[t]->load());
            mod[t].reset (sr, 0.02);  mod[t].setCurrentAndTargetValue (rawMod[t]->load());
        }
        for (int f = 0; f < 3; ++f) { on[f].reset (sr, 0.02); on[f].setCurrentAndTargetValue (rawOn[f]->load()); }
        for (auto& d : delay) { d.setMaximumDelayInSamples ((int) (sr * 1.1)); d.prepare ({ sr, (juce::uint32) block, 1 }); d.reset(); }
        reverb.setSampleRate (sr); reverb.reset();
        dry.setSize (2, block); modTrace.assign ((size_t) block, 0.0f);
        glideTime = raw[ids::dTime]->load(); lastMod = 0.0f;
        updateEnvelopes (true);
    }
    void updateEnvelopes (bool force = false) {
        auto apply = [this, force] (juce::ADSR& e, juce::ADSR::Parameters& last, int first) {
            const juce::ADSR::Parameters p { rawEnv[first]->load(), rawEnv[first + 1]->load(), rawEnv[first + 2]->load(), rawEnv[first + 3]->load() };
            if (force || p.attack != last.attack || p.decay != last.decay || p.sustain != last.sustain || p.release != last.release)
                e.setParameters (last = p);
        };
        apply (env, envSet, 0); apply (modEnv, modSet, 4);
    }
    bool canPlaySound (juce::SynthesiserSound*) override { return true; }
    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override {
        step = juce::MidiMessage::getMidiNoteInHertz (note) / getSampleRate();
        phase = 0.0; level = velocity * 0.2f; filter.reset();
        env.reset(); modEnv.reset(); updateEnvelopes (true);
        env.noteOn(); modEnv.noteOn();
    }
    void stopNote (float, bool tail) override {
        if (tail) { env.noteOff(); modEnv.noteOff(); }
        else { env.reset(); modEnv.reset(); clearCurrentNote(); }
    }
    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    void beginBlock (int num) {
        dry.setSize (2, num, false, false, true); dry.clear();
        modTrace.assign ((size_t) num, 0.0f);
        updateEnvelopes();
        for (int t = 0; t < ids::targets; ++t) { knob[t].setTargetValue (raw[t]->load()); mod[t].setTargetValue (rawMod[t]->load()); }
        for (int f = 0; f < 3; ++f) on[f].setTargetValue (rawOn[f]->load());
    }

    // The synth calls this only for the oscillator part; effects happen in finishBlock.
    void renderNextBlock (juce::AudioBuffer<float>&, int start, int num) override {
        if (! isVoiceActive()) return;
        const float maxCutoff = (float) getSampleRate() * 0.45f;
        for (int i = start; i < start + num; ++i) {
            const float m = modEnv.getNextSample();
            modTrace[(size_t) i] = m;
            // Knobs are advanced in finishBlock, so read their current values here.
            const float cut = juce::jlimit (20.0f, maxCutoff, knob[ids::cutoff].getCurrentValue()
                                            * std::exp2 (6.0f * mod[ids::cutoff].getCurrentValue() * m));
            const float pd = juce::jlimit (0.0f, 1.0f, knob[ids::pd].getCurrentValue() + mod[ids::pd].getCurrentValue() * m);
            const float knee = 0.5f - 0.4f * pd, mid = 0.5f + 0.4f * pd, ph = (float) phase;
            const float bent = ph < knee ? ph * mid / knee : mid + (ph - knee) * (1.0f - mid) / (1.0f - knee);
            const float wave = 2.0f * bent - 1.0f - (mid - knee);
            phase += step; if (phase >= 1.0) phase -= 1.0;
            filter.setCutoffFrequency (cut);
            dry.setSample (0, i, filter.processSample (0, wave) * env.getNextSample() * level);
            if (! env.isActive()) { clearCurrentNote(); break; }
        }
    }

    void finishBlock (juce::AudioBuffer<float>& out) {
        const int num = dry.getNumSamples();
        const float sr = (float) getSampleRate();
        static const float position[] = { -1.0f, -0.33f, 0.33f, 1.0f };
        auto* l = dry.getWritePointer (0); auto* r = dry.getWritePointer (1);
        float reverbMix = 0.0f, reverbSize = 0.0f;

        for (int i = 0; i < num; ++i) {
            const float m = modTrace[(size_t) i];
            float v[ids::targets];
            for (int t = 0; t < ids::targets; ++t) {
                const float k = knob[t].getNextValue(), a = mod[t].getNextValue();
                if (t == ids::vol)         v[t] = k * (a >= 0.0f ? 1.0f - a + a * m : 1.0f + a * m);
                else if (t == ids::cutoff) v[t] = k;
                else if (t == ids::dTime)  v[t] = juce::jlimit (0.02f, 1.0f, k + a * m * 0.5f);
                else                       v[t] = juce::jlimit (0.0f, 1.0f, k + a * m);
            }
            float s = l[i] * v[ids::vol];
            // Drive: soft clipping, on the voice's own signal before it is scaled down.
            const float amountOn = on[0].getNextValue() * v[ids::drive];
            if (amountOn > 0.0f) {
                const float gain = 1.0f + 30.0f * amountOn;
                const float wet = 0.13f * std::tanh (s * 5.0f * gain);
                const float blend = juce::jmin (1.0f, amountOn * 4.0f);
                s += (wet - s) * blend;
            }
            const float pan = juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * v[ids::spread] * position[index]);
            float left = s * std::sqrt (1.0f - pan), right = s * std::sqrt (pan);

            glideTime += 0.0008f * (v[ids::dTime] - glideTime);
            const float send = on[1].getNextValue(), feed = 0.9f * v[ids::dFeed];
            float* ch[] = { &left, &right };
            for (int c = 0; c < 2; ++c) {
                const float echo = delay[c].popSample (0, glideTime * sr);
                delay[c].pushSample (0, *ch[c] * send + echo * feed);
                *ch[c] += echo * v[ids::dMix];
            }
            l[i] = left; r[i] = right;
            on[2].getNextValue();
            reverbMix = v[ids::rMix]; reverbSize = v[ids::rSize];
            out.addSample (0, i, left); out.addSample (1, i, right);
        }

        // Reverb is processed per block on a copy, then mixed in.
        juce::Reverb::Parameters p;
        p.roomSize = reverbSize; p.damping = 0.4f; p.wetLevel = 0.33f; p.dryLevel = 0.0f; p.width = 1.0f;
        reverb.setParameters (p);
        const float send = on[2].getCurrentValue();
        for (int i = 0; i < num; ++i) { l[i] *= send; r[i] *= send; }
        reverb.processStereo (l, r, num);
        out.addFromWithRamp (0, 0, l, num, lastMod, reverbMix);
        out.addFromWithRamp (1, 0, r, num, lastMod, reverbMix);
        lastMod = reverbMix;
    }
};

// Hands out voices in turn (1, 2, 3, 4, 1 ...).
struct CyclingSynth : juce::Synthesiser {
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
};

struct Processor : juce::AudioProcessor {
    juce::AudioProcessorValueTreeState state;
    CyclingSynth synth;
    std::atomic<int> lastVoice { 0 };
    // Recent output for the visualiser: written by the audio thread, read by the window.
    static constexpr int scopeSize = 4096;
    std::array<std::atomic<float>, scopeSize> scope {};
    std::atomic<int> scopeWrite { 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        using Range = juce::NormalisableRange<float>;
        auto add = [&l] (const juce::String& id, const juce::String& name, Range range, float def) {
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 2 }, name, range, def));
        };
        const Range unit (0.0f, 1.0f), amount (-1.0f, 1.0f);
        Range freq (100.0f, 10000.0f); freq.setSkewForCentre (1000.0f);
        Range time (0.001f, 5.0f); time.setSkewForCentre (0.5f);
        const char* names[] = { "Volume", "Cutoff", "Spread", "Phase distortion", "Drive", "Delay time", "Delay feedback", "Delay mix", "Reverb size", "Reverb mix" };
        const float defs[] = { 0.8f, 2000.0f, 0.6f, 0.0f, 0.0f, 0.3f, 0.35f, 0.0f, 0.6f, 0.2f };
        for (int t = 0; t < ids::targets; ++t) {
            add (ids::target[t], names[t], t == ids::cutoff ? freq : t == ids::dTime ? Range (0.02f, 1.0f) : unit, defs[t]);
            add (ids::amount (t), "Mod to " + juce::String (names[t]).toLowerCase(), amount, 0.0f);
        }
        const char* envNames[] = { "Attack", "Decay", "Sustain", "Release", "Mod attack", "Mod decay", "Mod sustain", "Mod release" };
        const float envDefs[] = { 0.005f, 0.1f, 0.7f, 0.3f, 0.005f, 0.5f, 0.0f, 0.3f };
        for (int e = 0; e < 8; ++e) add (ids::env[e], envNames[e], e % 4 == 2 ? unit : time, envDefs[e]);
        const char* fxNames[] = { "Drive", "Delay", "Reverb" };
        for (int f = 0; f < 3; ++f)
            for (int v = 0; v < 4; ++v)
                l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { ids::on (f, v), 2 },
                       juce::String (fxNames[f]) + " on voice " + juce::String (v + 1), true));
        return l;
    }
    Processor() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
                  state (*this, nullptr, "state2", layout()) {
        for (int v = 0; v < 4; ++v) synth.addVoice (new Voice (state, v));
        synth.addSound (new Sound());
    }
    Voice& voice (int i) { return *static_cast<Voice*> (synth.getVoice (i)); }
    bool isBusesLayoutSupported (const BusesLayout& b) const override { return b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void prepareToPlay (double sr, int block) override {
        synth.setCurrentPlaybackSampleRate (sr);
        for (int v = 0; v < 4; ++v) voice (v).prepare (sr, block);
    }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        audio.clear();
        const int num = audio.getNumSamples();
        if (num == 0) return;
        for (int v = 0; v < 4; ++v) voice (v).beginBlock (num);
        synth.renderNextBlock (audio, midi, 0, num);
        for (const auto meta : midi) if (meta.getMessage().isNoteOn()) lastVoice = (synth.next + 3) % 4 + 1;
        for (int v = 0; v < 4; ++v) voice (v).finishBlock (audio);
        // Safety soft clip: only touches peaks above 0.8, so stacked feedback can't blast out.
        for (int c = 0; c < audio.getNumChannels(); ++c)
            for (auto* x = audio.getWritePointer (c), *end = x + num; x != end; ++x)
                if (std::abs (*x) > 0.8f) *x = std::copysign (0.8f + 0.18f * std::tanh ((std::abs (*x) - 0.8f) / 0.18f), *x);
        int w = scopeWrite.load();
        for (int i = 0; i < num; ++i) {
            scope[(size_t) w].store (0.5f * (audio.getSample (0, i) + audio.getSample (1, i)), std::memory_order_relaxed);
            w = (w + 1) % scopeSize;
        }
        scopeWrite = w;
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Four Voice"; }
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

#include "Editor.h"
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
