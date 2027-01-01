// The Four Voice window, in an minimal black and white style. Drag the "Mod" pill onto any knob.
#pragma once

namespace look {
    const juce::Colour page (0xff000000), white (0xffffffff), line (0xff262626), text (0xfff4f4f4), dim (0xff808080);
    // Helvetica Neue ships with macOS; elsewhere fall back to the system sans-serif.
    inline const juce::String& face() {
        static const juce::String name = [] {
            const auto installed = juce::Font::findAllTypefaceNames();
            for (auto* wanted : { "Helvetica Neue", "Helvetica" })
                if (installed.contains (wanted)) return juce::String (wanted);
            return juce::Font::getDefaultSansSerifFontName();
        }();
        return name;
    }
    inline juce::Font font (float size) { return juce::Font (juce::FontOptions (face(), size, juce::Font::plain)); }
    inline juce::Font spaced (float size) { return font (size).withExtraKerningFactor (0.18f); }
    inline void card (juce::Graphics& g, juce::Rectangle<int> b) {
        g.setColour (line); g.drawRect (b, 1);
    }
}

struct Style : juce::LookAndFeel_V4 {
    juce::Font getLabelFont (juce::Label& l) override { return look::font (l.getFont().getHeight()); }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool) override {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        if (b.getToggleState()) { g.setColour (look::white); g.fillRect (r); return; }
        g.setColour (over ? look::dim : look::line.brighter (0.3f)); g.drawRect (r, 1.0f);
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        g.setColour (b.getToggleState() ? look::page : look::text);
        g.setFont (look::spaced (11.0f));
        g.drawText (b.getButtonText().toUpperCase(), b.getLocalBounds(), juce::Justification::centred);
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float from, float to, juce::Slider&) override {
        const float radius = (float) juce::jmin (w, h) * 0.5f - 5.0f;
        const juce::Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
        const float angle = from + pos * (to - from);
        juce::Path track, arc;
        track.addCentredArc (c.x, c.y, radius, radius, 0, from, to, true);
        arc.addCentredArc (c.x, c.y, radius, radius, 0, from, angle, true);
        g.setColour (look::line); g.strokePath (track, juce::PathStrokeType (1.5f));
        g.setColour (look::white); g.strokePath (arc, juce::PathStrokeType (1.5f));
        g.drawLine ({ c.getPointOnCircumference (radius * 0.55f, angle), c.getPointOnCircumference (radius, angle) }, 1.5f);
    }
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override {
        const float cy = (float) y + (float) h * 0.5f, cx = (float) x + (float) w * 0.5f;
        g.setColour (look::line); g.fillRect ((float) x, cy, (float) w, 1.0f);
        g.setColour (look::white);
        g.fillRect (juce::jmin (cx, pos), cy - 0.5f, std::abs (pos - cx), 2.0f);
        g.fillEllipse (pos - 3.5f, cy - 3.5f, 7, 7);
    }
};

// A live trace of the output. It starts on a rising zero crossing so the wave holds still.
struct Scope : juce::Component, private juce::Timer {
    Processor& processor;
    float gain = 4.0f;
    explicit Scope (Processor& p) : processor (p) { startTimerHz (30); }
    void timerCallback() override { repaint(); }
    void paint (juce::Graphics& g) override {
        constexpr int size = Processor::scopeSize, shown = 1024;
        std::array<float, size> data;
        const int w = processor.scopeWrite.load();
        float peak = 0.0f;
        for (int i = 0; i < size; ++i) {
            data[(size_t) i] = processor.scope[(size_t) ((w + i) % size)].load (std::memory_order_relaxed);
            peak = juce::jmax (peak, std::abs (data[(size_t) i]));
        }
        int start = size - shown;
        for (int i = size - shown; i > size - 2 * shown; --i)
            if (data[(size_t) i - 1] <= 0.0f && data[(size_t) i] > 0.0f) { start = i; break; }
        gain += 0.15f * (juce::jmin (12.0f, 0.9f / juce::jmax (peak, 0.001f)) - gain);
        const auto r = getLocalBounds().toFloat();
        juce::Path wave;
        for (int i = 0; i < shown; ++i) {
            const float x = r.getX() + r.getWidth() * (float) i / (float) (shown - 1);
            const float y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, data[(size_t) (start + i)] * gain) * r.getHeight() * 0.46f;
            if (i == 0) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
        }
        g.setColour (look::white.withAlpha (0.12f)); g.strokePath (wave, juce::PathStrokeType (5.0f));
        g.setColour (look::white); g.strokePath (wave, juce::PathStrokeType (1.2f));
    }
};

// A knob with its mod amount underneath. Accepts the Mod pill when dropped on it.
struct Knob : juce::Component, juce::DragAndDropTarget {
    juce::Slider main { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Slider amount { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label name;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mainLink, amountLink;
    bool hover = false;

    Knob (juce::AudioProcessorValueTreeState& state, int param, const juce::String& title) {
        name.setText (title, juce::dontSendNotification);
        name.setJustificationType (juce::Justification::centred);
        main.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        main.setColour (juce::Slider::textBoxTextColourId, look::dim);
        amount.setTooltip ("Mod envelope amount. Double-click to clear.");
        for (auto* c : std::initializer_list<juce::Component*> { &name, &main, &amount }) addAndMakeVisible (c);
        mainLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::target[param], main);
        amountLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::amount (param), amount);
        amount.setDoubleClickReturnValue (true, 0.0);
        main.textFromValueFunction = [param] (double v) {
            if (param == ids::cutoff) return juce::String (juce::roundToInt (v)) + " Hz";
            if (param == ids::dTime) return juce::String (juce::roundToInt (v * 1000.0)) + " ms";
            return juce::String (juce::roundToInt (v * 100.0)) + "%";
        };
        main.updateText();
    }
    void resized() override {
        auto r = getLocalBounds().reduced (4);
        name.setBounds (r.removeFromTop (20));
        amount.setBounds (r.removeFromBottom (18));
        main.setBounds (r);
    }
    void paintOverChildren (juce::Graphics& g) override {
        if (hover) { g.setColour (look::white); g.drawRect (getLocalBounds().reduced (2), 1); }
    }
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description == "mod"; }
    void itemDragEnter (const SourceDetails&) override { hover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { hover = false; repaint(); }
    void itemDropped (const SourceDetails&) override {
        hover = false; repaint();
        if (std::abs (amount.getValue()) < 0.001) amount.setValue (0.5, juce::sendNotificationSync);
    }
};

// A drawn ADSR with three draggable points: attack, decay/sustain and release.
struct EnvelopeView : juce::Component {
    juce::OwnedArray<juce::ParameterAttachment> links;
    juce::RangedAudioParameter* params[4];
    float value[4] {};
    juce::Colour colour;
    juce::String title;
    int dragging = -1;
    static constexpr float maxTime = 5.0f;

    EnvelopeView (juce::AudioProcessorValueTreeState& state, int first, juce::Colour c, juce::String t)
        : colour (c), title (std::move (t)) {
        for (int i = 0; i < 4; ++i) {
            params[i] = state.getParameter (ids::env[first + i]);
            links.add (new juce::ParameterAttachment (*params[i], [this, i] (float v) { value[i] = v; repaint(); }));
            links[i]->sendInitialUpdate();
        }
    }
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (10).withTrimmedTop (22).withTrimmedBottom (18); }
    // Square-root time scale, so short attacks are still easy to grab.
    float width (float seconds) const { return std::sqrt (seconds / maxTime) * plot().getWidth() * 0.3f; }
    float seconds (float pixels) const {
        const float t = juce::jlimit (0.0f, 1.0f, pixels / (plot().getWidth() * 0.3f));
        return juce::jmax (0.001f, t * t * maxTime);
    }
    juce::Point<float> point (int i) const {
        const auto p = plot();
        const float ax = p.getX() + width (value[0]), dx = ax + width (value[1]), sy = p.getBottom() - value[2] * p.getHeight();
        if (i == 0) return { ax, p.getY() };
        if (i == 1) return { dx, sy };
        return { dx + p.getWidth() * 0.1f + width (value[3]), p.getBottom() };
    }
    void paint (juce::Graphics& g) override {
        look::card (g, getLocalBounds());
        const auto p = plot();
        const auto hold = juce::Point<float> (point (1).x + p.getWidth() * 0.1f, point (1).y);
        juce::Path line;
        line.startNewSubPath (p.getBottomLeft());
        line.lineTo (point (0)); line.lineTo (point (1)); line.lineTo (hold); line.lineTo (point (2));
        auto fill = line; fill.closeSubPath();
        g.setColour (colour.withAlpha (0.18f)); g.fillPath (fill);
        g.setColour (colour); g.strokePath (line, juce::PathStrokeType (2.0f));
        for (int i = 0; i < 3; ++i) g.fillEllipse (juce::Rectangle<float> (11, 11).withCentre (point (i)));
        g.setColour (look::text); g.drawText (title, getLocalBounds().reduced (10, 6), juce::Justification::topLeft);
        g.setColour (look::dim);
        g.drawText ("A " + juce::String (value[0], 3) + " s   D " + juce::String (value[1], 3) + " s   S "
                    + juce::String (juce::roundToInt (value[2] * 100)) + "%   R " + juce::String (value[3], 3) + " s",
                    getLocalBounds().reduced (10, 5), juce::Justification::bottomLeft);
    }
    void mouseDown (const juce::MouseEvent& e) override {
        dragging = 0;
        for (int i = 1; i < 3; ++i)
            if (point (i).getDistanceFrom (e.position) < point (dragging).getDistanceFrom (e.position)) dragging = i;
        if (point (dragging).getDistanceFrom (e.position) > 24.0f) { dragging = -1; return; }
        for (auto* l : links) l->beginGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override {
        const auto p = plot();
        if (dragging == 0) links[0]->setValueAsPartOfGesture (seconds (e.position.x - p.getX()));
        if (dragging == 1) {
            links[1]->setValueAsPartOfGesture (seconds (e.position.x - point (0).x));
            links[2]->setValueAsPartOfGesture (juce::jlimit (0.0f, 1.0f, (p.getBottom() - e.position.y) / p.getHeight()));
        }
        if (dragging == 2) links[3]->setValueAsPartOfGesture (seconds (e.position.x - point (1).x - p.getWidth() * 0.1f));
    }
    void mouseUp (const juce::MouseEvent&) override {
        if (dragging >= 0) for (auto* l : links) l->endGesture();
        dragging = -1;
    }
};

struct ModTag : juce::Component {
    ModTag() { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics& g) override {
        g.setColour (look::dim); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 10.0f, 1.0f);
        g.setColour (look::text); g.setFont (look::spaced (10.0f));
        g.drawText ("DRAG MOD", getLocalBounds(), juce::Justification::centred);
    }
    void mouseDrag (const juce::MouseEvent&) override {
        if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! c->isDragAndDropActive()) c->startDragging ("mod", this);
    }
};

struct SynthPage : juce::Component {
    Knob volume, cutoff, spread, pd;
    EnvelopeView amp, mod;

    explicit SynthPage (juce::AudioProcessorValueTreeState& s)
        : volume (s, ids::vol, "Volume"), cutoff (s, ids::cutoff, "Cutoff"), spread (s, ids::spread, "Spread"),
          pd (s, ids::pd, "Phase distortion"), amp (s, 0, look::white, "Volume envelope"), mod (s, 4, look::dim, "Mod envelope") {
        for (auto* c : std::initializer_list<juce::Component*> { &volume, &cutoff, &spread, &pd, &amp, &mod }) addAndMakeVisible (c);
    }
    juce::Rectangle<int> top() const { return getLocalBounds().removeFromTop (160); }
    void paint (juce::Graphics& g) override { look::card (g, top()); }
    void resized() override {
        auto r = getLocalBounds();
        auto knobs = r.removeFromTop (160).reduced (8, 6);
        const int w = knobs.getWidth() / 4;
        for (auto* k : { &volume, &cutoff, &spread, &pd }) k->setBounds (knobs.removeFromLeft (w));
        r.removeFromTop (10);
        amp.setBounds (r.removeFromLeft (r.getWidth() / 2 - 5));
        r.removeFromLeft (10);
        mod.setBounds (r);
    }
};

// One effect: a title, its knobs and the 1 2 3 4 buttons that pick which voices it hits.
struct EffectCard : juce::Component {
    juce::String title;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<juce::TextButton> voices;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> links;

    EffectCard (juce::AudioProcessorValueTreeState& s, int effect, juce::String t,
                std::initializer_list<std::pair<int, const char*>> list) : title (std::move (t)) {
        for (auto& k : list) addAndMakeVisible (knobs.add (new Knob (s, k.first, k.second)));
        for (int v = 0; v < 4; ++v) {
            auto* b = voices.add (new juce::TextButton (juce::String (v + 1)));
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
            links.add (new juce::AudioProcessorValueTreeState::ButtonAttachment (s, ids::on (effect, v), *b));
        }
    }
    void paint (juce::Graphics& g) override {
        look::card (g, getLocalBounds());
        g.setColour (look::text); g.setFont (look::spaced (12.0f));
        g.drawText (title.toUpperCase(), getLocalBounds().reduced (12, 8).removeFromTop (22), juce::Justification::centredLeft);
    }
    void resized() override {
        auto r = getLocalBounds().reduced (10);
        r.removeFromTop (28);
        auto row = r.removeFromBottom (30);
        const int bw = row.getWidth() / 4;
        for (auto* b : voices) b->setBounds (row.removeFromLeft (bw).reduced (2, 0));
        const int h = r.getHeight() / 3;
        for (auto* k : knobs) k->setBounds (r.removeFromTop (h));
    }
};

struct EffectsPage : juce::Component {
    EffectCard drive, delay, reverb;
    explicit EffectsPage (juce::AudioProcessorValueTreeState& s)
        : drive (s, 0, "Drive", { { ids::drive, "Amount" } }),
          delay (s, 1, "Delay", { { ids::dTime, "Time" }, { ids::dFeed, "Feedback" }, { ids::dMix, "Mix" } }),
          reverb (s, 2, "Reverb", { { ids::rSize, "Size" }, { ids::rMix, "Mix" } }) {
        for (auto* c : std::initializer_list<juce::Component*> { &drive, &delay, &reverb }) addAndMakeVisible (c);
    }
    void resized() override {
        auto r = getLocalBounds();
        const int w = (r.getWidth() - 20) / 3;
        drive.setBounds (r.removeFromLeft (w)); r.removeFromLeft (10);
        delay.setBounds (r.removeFromLeft (w)); r.removeFromLeft (10);
        reverb.setBounds (r);
    }
};

struct Editor : juce::AudioProcessorEditor, juce::DragAndDropContainer, private juce::Timer {
    Style style;
    Processor& processor;
    juce::TextButton synthTab { "Synth" }, fxTab { "Effects" }, random { "Randomise" };
    Scope scope;
    SynthPage synthPage;
    EffectsPage effectsPage;
    ModTag tag;
    juce::TooltipWindow tips { this };
    int shownVoice = 0;

    explicit Editor (Processor& p) : juce::AudioProcessorEditor (p), processor (p), scope (p), synthPage (p.state), effectsPage (p.state) {
        style.setColour (juce::Label::textColourId, look::text);
        style.setColour (juce::Slider::textBoxTextColourId, look::dim);
        setLookAndFeel (&style);
        for (auto* b : { &synthTab, &fxTab }) { b->setClickingTogglesState (true); b->setRadioGroupId (1); addAndMakeVisible (b); }
        synthTab.onClick = fxTab.onClick = [this] { synthPage.setVisible (synthTab.getToggleState()); effectsPage.setVisible (fxTab.getToggleState()); };
        random.onClick = [this] { randomise(); };
        addAndMakeVisible (scope); addAndMakeVisible (random); addChildComponent (synthPage); addChildComponent (effectsPage); addAndMakeVisible (tag);
        setSize (660, 670);
        synthTab.setToggleState (true, juce::sendNotificationSync);
        startTimerHz (15);
    }
    ~Editor() override { setLookAndFeel (nullptr); }

    void set (const juce::String& id, float value) {
        if (auto* p = processor.state.getParameter (id)) {
            p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (value)); p->endChangeGesture();
        }
    }
    // New sound within safe ranges. Volume is left alone.
    void randomise() {
        auto& rng = juce::Random::getSystemRandom();
        auto between = [&rng] (float a, float b) { return a + (b - a) * rng.nextFloat(); };
        set ("cutoff", 300.0f * std::pow (20.0f, rng.nextFloat()));
        set ("spread", between (0.2f, 1.0f));        set ("pd", rng.nextFloat());
        set ("drive", rng.nextBool() ? between (0.0f, 0.7f) : 0.0f);
        set ("dTime", between (0.05f, 0.6f));        set ("dFeed", between (0.1f, 0.65f));
        set ("dMix", between (0.0f, 0.5f));          set ("rSize", between (0.3f, 0.85f));
        set ("rMix", between (0.0f, 0.5f));
        set ("a", std::pow (rng.nextFloat(), 3.0f) + 0.002f);  set ("d", between (0.05f, 1.0f));
        set ("s", between (0.3f, 1.0f));                        set ("r", between (0.05f, 1.5f));
        set ("ma", std::pow (rng.nextFloat(), 3.0f) + 0.002f); set ("md", between (0.05f, 1.5f));
        set ("ms", between (0.0f, 0.5f));                       set ("mr", between (0.05f, 1.0f));
        for (int t = 1; t < ids::targets; ++t)
            set (ids::amount (t), rng.nextFloat() < 0.3f ? between (-0.5f, 0.6f) : 0.0f);
        for (int f = 0; f < 3; ++f)
            for (int v = 0; v < 4; ++v) set (ids::on (f, v), rng.nextFloat() < 0.65f ? 1.0f : 0.0f);
    }
    void timerCallback() override {
        const int v = processor.lastVoice.load();
        if (v != shownVoice) { shownVoice = v; repaint (0, 0, getWidth(), 44); }
    }
    void paint (juce::Graphics& g) override {
        g.fillAll (look::page);
        g.setColour (look::text); g.setFont (look::spaced (17.0f));
        g.drawText ("FOUR VOICE", 14, 0, 240, 44, juce::Justification::centredLeft);
        g.setColour (look::dim); g.setFont (look::spaced (10.0f));
        g.drawText (shownVoice == 0 ? juce::String ("PLAY SOMETHING") : "VOICE " + juce::String (shownVoice),
                    getWidth() - 214, 0, 200, 44, juce::Justification::centredRight);
        g.setColour (look::line); g.fillRect (14, 44, getWidth() - 28, 1);
    }
    void resized() override {
        auto r = getLocalBounds().withTrimmedTop (45).reduced (12, 10);
        auto bar = r.removeFromTop (30);
        synthTab.setBounds (bar.removeFromLeft (100));  bar.removeFromLeft (4);
        fxTab.setBounds (bar.removeFromLeft (100));
        random.setBounds (bar.removeFromRight (130));   bar.removeFromRight (10);
        tag.setBounds (bar.removeFromRight (120).reduced (0, 4));
        r.removeFromTop (10);
        scope.setBounds (r.removeFromTop (90));
        r.removeFromTop (10);
        synthPage.setBounds (r); effectsPage.setBounds (r);
    }
};
