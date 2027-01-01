// The Four Voice window, in an early-2010s web style. Drag the "Mod" pill onto any knob.
#pragma once

namespace look {
    const juce::Colour page (0xffe9ebee), white (0xffffffff), line (0xffc4c9d1), text (0xff333333), dim (0xff6f7782),
                       blue (0xff3b7dd8), blueTop (0xff6aaaf0), blueBottom (0xff2a62b8), orange (0xfff08a24);
    inline void card (juce::Graphics& g, juce::Rectangle<int> b) {
        const auto r = b.toFloat().reduced (1.5f);
        g.setColour (juce::Colours::black.withAlpha (0.10f)); g.fillRoundedRectangle (r.translated (0, 1.5f), 6.0f);
        g.setColour (white); g.fillRoundedRectangle (r, 6.0f);
        g.setColour (line);  g.drawRoundedRectangle (r, 6.0f, 1.0f);
    }
    inline void gloss (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour top, juce::Colour bottom, float corner) {
        g.setGradientFill ({ top, 0, r.getY(), bottom, 0, r.getBottom(), false }); g.fillRoundedRectangle (r, corner);
        g.setColour (juce::Colours::white.withAlpha (0.28f)); g.fillRoundedRectangle (r.reduced (1.5f).withHeight (r.getHeight() * 0.45f), corner);
        g.setColour (bottom.darker (0.3f)); g.drawRoundedRectangle (r, corner, 1.0f);
    }
}

struct Style : juce::LookAndFeel_V4 {
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override {
        const bool lit = b.getToggleState() || ! b.getClickingTogglesState();
        auto top = lit ? look::blueTop : look::white, bottom = lit ? look::blueBottom : juce::Colour (0xffd5d9df);
        if (over) top = top.brighter (0.15f);
        if (down) std::swap (top, bottom);
        look::gloss (g, b.getLocalBounds().toFloat().reduced (1), top, bottom, 8.0f);
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        const bool lit = b.getToggleState() || ! b.getClickingTogglesState();
        g.setColour (lit ? look::white : look::text);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float from, float to, juce::Slider&) override {
        const float size = (float) juce::jmin (w, h) - 8.0f, radius = size * 0.5f;
        const juce::Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
        const auto face = juce::Rectangle<float> (size, size).withCentre (c);
        const float angle = from + pos * (to - from);
        juce::Path arc; arc.addCentredArc (c.x, c.y, radius + 2, radius + 2, 0, from, angle, true);
        g.setColour (look::blue); g.strokePath (arc, juce::PathStrokeType (3.0f));
        look::gloss (g, face.reduced (3), look::white, juce::Colour (0xffc9ced6), radius);
        g.setColour (look::text); g.drawLine ({ c.getPointOnCircumference (radius * 0.25f, angle), c.getPointOnCircumference (radius - 6, angle) }, 3.0f);
    }
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override {
        const float cy = (float) y + (float) h * 0.5f, cx = (float) x + (float) w * 0.5f;
        g.setColour (look::page); g.fillRoundedRectangle ((float) x, cy - 3, (float) w, 6, 3);
        g.setColour (look::orange);
        g.fillRect (juce::jmin (cx, pos), cy - 3, std::abs (pos - cx), 6.0f);
        g.fillEllipse (pos - 5, cy - 5, 10, 10);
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
        if (hover) { g.setColour (look::orange); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2), 8.0f, 2.0f); }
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
        look::gloss (g, getLocalBounds().toFloat().reduced (1), look::orange.brighter (0.4f), look::orange.darker (0.1f), 11.0f);
        g.setColour (look::white); g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("Mod: drag me", getLocalBounds(), juce::Justification::centred);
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
          pd (s, ids::pd, "Phase distortion"), amp (s, 0, look::blue, "Volume envelope"), mod (s, 4, look::orange, "Mod envelope") {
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
        g.setColour (look::blueBottom); g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText (title, getLocalBounds().reduced (12, 8).removeFromTop (22), juce::Justification::centredLeft);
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
    SynthPage synthPage;
    EffectsPage effectsPage;
    ModTag tag;
    juce::TooltipWindow tips { this };
    int shownVoice = 0;

    explicit Editor (Processor& p) : juce::AudioProcessorEditor (p), processor (p), synthPage (p.state), effectsPage (p.state) {
        style.setColour (juce::Label::textColourId, look::text);
        style.setColour (juce::Slider::textBoxTextColourId, look::dim);
        setLookAndFeel (&style);
        for (auto* b : { &synthTab, &fxTab }) { b->setClickingTogglesState (true); b->setRadioGroupId (1); addAndMakeVisible (b); }
        synthTab.onClick = fxTab.onClick = [this] { synthPage.setVisible (synthTab.getToggleState()); effectsPage.setVisible (fxTab.getToggleState()); };
        random.onClick = [this] { randomise(); };
        addAndMakeVisible (random); addChildComponent (synthPage); addChildComponent (effectsPage); addAndMakeVisible (tag);
        setSize (660, 570);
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
        g.setGradientFill ({ look::blueTop, 0, 0, look::blueBottom, 0, 44, false }); g.fillRect (0, 0, getWidth(), 44);
        g.setColour (look::blueBottom.darker (0.3f)); g.fillRect (0, 44, getWidth(), 1);
        g.setColour (look::white); g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
        g.drawText ("four voice", 14, 0, 200, 44, juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (shownVoice == 0 ? juce::String ("play something") : "voice " + juce::String (shownVoice) + " just played",
                    getWidth() - 214, 0, 200, 44, juce::Justification::centredRight);
    }
    void resized() override {
        auto r = getLocalBounds().withTrimmedTop (45).reduced (12, 10);
        auto bar = r.removeFromTop (30);
        synthTab.setBounds (bar.removeFromLeft (100));  bar.removeFromLeft (4);
        fxTab.setBounds (bar.removeFromLeft (100));
        random.setBounds (bar.removeFromRight (130));   bar.removeFromRight (10);
        tag.setBounds (bar.removeFromRight (120).reduced (0, 4));
        r.removeFromTop (10);
        synthPage.setBounds (r); effectsPage.setBounds (r);
    }
};
