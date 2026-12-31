#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

struct Sound : juce::SynthesiserSound {
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

// One voice = one complete signal chain: saw -> filter -> envelope -> pan
struct Voice : juce::SynthesiserVoice {
    std::atomic<float>* cutoff; std::atomic<float>* pan;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::ADSR env;
    double phase = 0.0, step = 0.0;
    float level = 0.0f;

    Voice (std::atomic<float>* c, std::atomic<float>* p) : cutoff (c), pan (p) {}
    void prepare (double sr, int block) {
        filter.prepare ({ sr, (juce::uint32) block, 1 });
        env.setSampleRate (sr);
        env.setParameters ({ 0.005f, 0.1f, 0.7f, 0.3f });
    }
    bool canPlaySound (juce::SynthesiserSound*) override { return true; }
    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override {
        step = juce::MidiMessage::getMidiNoteInHertz (note) / getSampleRate();
        phase = 0.0; level = velocity * 0.2f; filter.reset(); env.noteOn();
    }
    void stopNote (float, bool tail) override {
        if (tail) env.noteOff(); else { env.reset(); clearCurrentNote(); }
    }
    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}
    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override {
        if (! isVoiceActive()) return;
        filter.setCutoffFrequency (juce::jmin (cutoff->load(), (float) getSampleRate() * 0.45f));
        const float p = pan->load(), l = std::sqrt (1.0f - p), r = std::sqrt (p);
        for (int i = start; i < start + num; ++i) {
            const float saw = (float) (2.0 * phase - 1.0);
            phase += step; if (phase >= 1.0) phase -= 1.0;
            const float s = filter.processSample (0, saw) * env.getNextSample() * level;
            if (out.getNumChannels() > 1) { out.addSample (0, i, s * l); out.addSample (1, i, s * r); }
            else out.addSample (0, i, s);
            if (! env.isActive()) { clearCurrentNote(); break; }
        }
    }
};

struct Processor : juce::AudioProcessor {
    juce::AudioProcessorValueTreeState state;
    juce::Synthesiser synth;

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        const float pans[] = { 0.2f, 0.4f, 0.6f, 0.8f };
        for (int v = 0; v < 4; ++v) {
            const juce::String n (v + 1);
            juce::NormalisableRange<float> freq (100.0f, 10000.0f); freq.setSkewForCentre (1000.0f);
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "cutoff" + n, 1 }, "Voice " + n + " cutoff", freq, 2000.0f));
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "pan" + n, 1 }, "Voice " + n + " pan", juce::NormalisableRange<float> (0.0f, 1.0f), pans[v]));
        }
        return l;
    }
    Processor() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
                  state (*this, nullptr, "state", layout()) {
        for (int v = 1; v <= 4; ++v)
            synth.addVoice (new Voice (state.getRawParameterValue ("cutoff" + juce::String (v)),
                                       state.getRawParameterValue ("pan" + juce::String (v))));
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
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Four Voice"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.3; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary (*x, d); }
    void setStateInformation (const void* d, int n) override { if (auto x = getXmlFromBinary (d, n)) state.replaceState (juce::ValueTree::fromXml (*x)); }
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
