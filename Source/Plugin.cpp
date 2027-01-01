#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

struct Sound : juce::SynthesiserSound {
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

// Parameter names. Each exists once per voice, e.g. "cutoff1" .. "cutoff4".
// The Mod knobs are in the same order as the targets: volume, cutoff, pan, phase distortion.
namespace ids {
    enum { vol, cutoff, pan, pd, attack, decay, sustain, release,
           mAttack, mDecay, mSustain, mRelease, toVol, toCutoff, toPan, toPd, count };
    static const char* names[count] = { "vol", "cutoff", "pan", "pd", "a", "d", "s", "r",
           "ma", "md", "ms", "mr", "toVol", "toCutoff", "toPan", "toPd" };
    inline juce::String of (int param, int voice) { return names[param] + juce::String (voice + 1); }
}

// One voice = saw -> phase distortion -> filter -> volume envelope -> pan,
// plus a second envelope that can move volume, cutoff, pan and phase distortion.
struct Voice : juce::SynthesiserVoice {
    std::atomic<float>* raw[ids::count];
    juce::SmoothedValue<float> smooth[ids::count];
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::ADSR env, modEnv;
    juce::ADSR::Parameters envSet, modSet;
    double phase = 0.0, step = 0.0;
    float level = 0.0f;

    Voice (juce::AudioProcessorValueTreeState& state, int index) {
        for (int i = 0; i < ids::count; ++i) raw[i] = state.getRawParameterValue (ids::of (i, index));
    }
    void prepare (double sr, int block) {
        filter.prepare ({ sr, (juce::uint32) block, 1 });
        env.setSampleRate (sr); modEnv.setSampleRate (sr);
        for (int i = 0; i < ids::count; ++i) { smooth[i].reset (sr, 0.02); smooth[i].setCurrentAndTargetValue (raw[i]->load()); }
        updateEnvelopes (true);
    }
    // Only touch the envelopes when a knob moved: resetting them every block can cut off a release.
    void updateEnvelopes (bool force = false) {
        auto apply = [this, force] (juce::ADSR& e, juce::ADSR::Parameters& last, int first) {
            const juce::ADSR::Parameters p { raw[first]->load(), raw[first + 1]->load(), raw[first + 2]->load(), raw[first + 3]->load() };
            if (force || p.attack != last.attack || p.decay != last.decay || p.sustain != last.sustain || p.release != last.release)
                e.setParameters (last = p);
        };
        apply (env, envSet, ids::attack);
        apply (modEnv, modSet, ids::mAttack);
    }
    bool canPlaySound (juce::SynthesiserSound*) override { return true; }
    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override {
        step = juce::MidiMessage::getMidiNoteInHertz (note) / getSampleRate();
        phase = 0.0; level = velocity * 0.2f; filter.reset();
        for (int i = 0; i < ids::count; ++i) smooth[i].setCurrentAndTargetValue (raw[i]->load());
        env.reset(); modEnv.reset(); updateEnvelopes (true);
        env.noteOn(); modEnv.noteOn();
    }
    void stopNote (float, bool tail) override {
        if (tail) { env.noteOff(); modEnv.noteOff(); }
        else { env.reset(); modEnv.reset(); clearCurrentNote(); }
    }
    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}
    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override {
        if (! isVoiceActive()) return;
        updateEnvelopes();
        for (int i = 0; i < ids::count; ++i) smooth[i].setTargetValue (raw[i]->load());
        const float maxCutoff = (float) getSampleRate() * 0.45f;

        for (int i = start; i < start + num; ++i) {
            const float m = modEnv.getNextSample();
            const float toVol = smooth[ids::toVol].getNextValue();
            // Positive: the envelope shapes the volume. Negative: the envelope ducks it.
            const float volume = smooth[ids::vol].getNextValue()
                                 * (toVol >= 0.0f ? 1.0f - toVol + toVol * m : 1.0f + toVol * m);
            // Full cutoff amount = 6 octaves.
            const float cut = juce::jlimit (20.0f, maxCutoff, smooth[ids::cutoff].getNextValue()
                                            * std::exp2 (6.0f * smooth[ids::toCutoff].getNextValue() * m));
            const float pan = juce::jlimit (0.0f, 1.0f, smooth[ids::pan].getNextValue() + smooth[ids::toPan].getNextValue() * m);
            const float pd  = juce::jlimit (0.0f, 1.0f, smooth[ids::pd].getNextValue() + smooth[ids::toPd].getNextValue() * m);

            // Phase distortion: move the midpoint of the saw's cycle earlier in time and higher in level.
            const float knee = 0.5f - 0.4f * pd, mid = 0.5f + 0.4f * pd, ph = (float) phase;
            const float bent = ph < knee ? ph * mid / knee : mid + (ph - knee) * (1.0f - mid) / (1.0f - knee);
            const float wave = 2.0f * bent - 1.0f - (mid - knee);   // last term removes the DC offset
            phase += step; if (phase >= 1.0) phase -= 1.0;

            filter.setCutoffFrequency (cut);
            const float s = filter.processSample (0, wave) * env.getNextSample() * level * volume;
            if (out.getNumChannels() > 1) { out.addSample (0, i, s * std::sqrt (1.0f - pan)); out.addSample (1, i, s * std::sqrt (pan)); }
            else out.addSample (0, i, s);
            if (! env.isActive()) { clearCurrentNote(); break; }
        }
    }
};

// Hands out voices in turn (1, 2, 3, 4, 1 ...) so each voice's settings get heard.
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

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        const float pans[] = { 0.2f, 0.4f, 0.6f, 0.8f };
        juce::NormalisableRange<float> unit (0.0f, 1.0f), amount (-1.0f, 1.0f);
        juce::NormalisableRange<float> freq (100.0f, 10000.0f); freq.setSkewForCentre (1000.0f);
        juce::NormalisableRange<float> time (0.001f, 5.0f); time.setSkewForCentre (0.5f);
        for (int v = 0; v < 4; ++v) {
            auto add = [&l, v] (int p, const char* name, juce::NormalisableRange<float> range, float def) {
                l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ids::of (p, v), 1 },
                       "Voice " + juce::String (v + 1) + " " + name, range, def));
            };
            add (ids::cutoff, "cutoff", freq, 2000.0f);       add (ids::pan, "pan", unit, pans[v]);
            add (ids::vol, "volume", unit, 1.0f);             add (ids::pd, "phase distortion", unit, 0.0f);
            add (ids::attack, "attack", time, 0.005f);        add (ids::decay, "decay", time, 0.1f);
            add (ids::sustain, "sustain", unit, 0.7f);        add (ids::release, "release", time, 0.3f);
            add (ids::mAttack, "mod attack", time, 0.005f);   add (ids::mDecay, "mod decay", time, 0.5f);
            add (ids::mSustain, "mod sustain", unit, 0.0f);   add (ids::mRelease, "mod release", time, 0.3f);
            add (ids::toVol, "mod to volume", amount, 0.0f);  add (ids::toCutoff, "mod to cutoff", amount, 0.0f);
            add (ids::toPan, "mod to pan", amount, 0.0f);     add (ids::toPd, "mod to phase distortion", amount, 0.0f);
        }
        return l;
    }
    Processor() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
                  state (*this, nullptr, "state", layout()) {
        for (int v = 0; v < 4; ++v) synth.addVoice (new Voice (state, v));
        synth.addSound (new Sound());
    }
    void prepareToPlay (double sr, int block) override {
        synth.setCurrentPlaybackSampleRate (sr);
        for (int i = 0; i < synth.getNumVoices(); ++i) static_cast<Voice*> (synth.getVoice (i))->prepare (sr, block);
    }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        audio.clear();
        synth.renderNextBlock (audio, midi, 0, audio.getNumSamples());
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Four Voice"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary (*x, d); }
    void setStateInformation (const void* d, int n) override { if (auto x = getXmlFromBinary (d, n)) state.replaceState (juce::ValueTree::fromXml (*x)); }
};

#include "Editor.h"
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }