// The Four Voice window: flat black, hardware style, one colour per voice. Drag "mod" onto any knob.
#pragma once

namespace look {
    const juce::Colour page (0xff000000), white (0xffffffff), line (0xff242424), text (0xffeeeeee), dim (0xff707070);
    const juce::Colour voice[4] = { juce::Colour (0xff3d7bff), juce::Colour (0xff2fd07a), juce::Colour (0xfff2f2f2), juce::Colour (0xffff6a2b) };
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
    inline void card (juce::Graphics& g, juce::Rectangle<int> b) {
        g.setColour (line); g.drawRoundedRectangle (b.toFloat().reduced (0.5f), 6.0f, 1.0f);
    }
}

struct Style : juce::LookAndFeel_V4 {
    juce::Font getLabelFont (juce::Label& l) override { return look::font (l.getFont().getHeight()); }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool) override {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        if (b.getToggleState()) { g.setColour (b.findColour (juce::TextButton::buttonOnColourId)); g.fillRoundedRectangle (r, 4.0f); return; }
        g.setColour (over ? look::dim : look::line.brighter (0.4f)); g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        g.setColour (b.getToggleState() ? look::page : look::text);
        g.setFont (look::font (12.0f));
        g.drawText (b.getButtonText().toLowerCase(), b.getLocalBounds(), juce::Justification::centred);
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float from, float to, juce::Slider&) override {
        const float radius = juce::jmin (22.0f, (float) juce::jmin (w, h) * 0.5f - 2.0f);
        const juce::Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
        const float angle = from + pos * (to - from);
        g.setColour (juce::Colour (0xff161616)); g.fillEllipse (juce::Rectangle<float> (radius * 2, radius * 2).withCentre (c));
        g.setColour (look::white); g.drawLine ({ c.getPointOnCircumference (radius * 0.35f, angle), c.getPointOnCircumference (radius - 2.0f, angle) }, 2.0f);
    }
    void drawLinearSlider (juce::Graphics& g, int x, int, int w, int, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider& s) override {
        const float cy = (float) s.getHeight() * 0.5f, cx = (float) x + (float) w * 0.5f;
        g.setColour (look::line); g.fillRect ((float) x, cy, (float) w, 1.0f);
        g.setColour (look::voice[3]);
        g.fillRect (juce::jmin (cx, pos), cy - 0.5f, std::abs (pos - cx), 2.0f);
        g.fillEllipse (pos - 3.0f, cy - 3.0f, 6, 6);
    }
};

// One trace per voice, each sitting where that voice is panned.
struct Scope : juce::Component, private juce::Timer {
    Processor& processor;
    std::array<float, 4> gain { 4, 4, 4, 4 };
    explicit Scope (Processor& p) : processor (p) { startTimerHz (30); }
    void timerCallback() override { repaint(); }
    void paint (juce::Graphics& g) override {
        look::card (g, getLocalBounds());
        constexpr int size = Processor::scopeSize, shown = 700;
        const auto area = getLocalBounds().toFloat().reduced (10, 6);
        const float rowHeight = area.getHeight() / 4.0f, width = area.getWidth() * 0.28f;
        const int w = processor.scopeWrite.load();
        for (int v = 0; v < 4; ++v) {
            std::array<float, size> data;
            float peak = 0.0f;
            for (int i = 0; i < size; ++i) {
                data[(size_t) i] = processor.scope[(size_t) v][(size_t) ((w + i) % size)].load (std::memory_order_relaxed);
                peak = juce::jmax (peak, std::abs (data[(size_t) i]));
            }
            int start = size - shown;
            for (int i = size - shown; i > size - 2 * shown; --i)
                if (data[(size_t) i - 1] <= 0.0f && data[(size_t) i] > 0.0f) { start = i; break; }
            auto& z = gain[(size_t) v];
            z += 0.15f * (juce::jmin (12.0f, 0.9f / juce::jmax (peak, 0.001f)) - z);
            const float left = area.getX() + (area.getWidth() - width) * processor.pans[(size_t) v].load();
            const float mid = area.getY() + rowHeight * ((float) v + 0.5f);
            juce::Path wave;
            for (int i = 0; i < shown; ++i) {
                const float x = left + width * (float) i / (float) (shown - 1);
                const float y = mid - juce::jlimit (-1.0f, 1.0f, data[(size_t) (start + i)] * z) * rowHeight * 0.48f;
                if (i == 0) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
            }
            g.setColour (look::voice[v]); g.strokePath (wave, juce::PathStrokeType (1.2f));
        }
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
        name.setText (title.toLowerCase(), juce::dontSendNotification);
        name.setJustificationType (juce::Justification::centred);
        main.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
        main.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        main.setColour (juce::Slider::textBoxTextColourId, look::dim);
        amount.setTooltip ("Mod envelope amount. Double-click to clear.");
        for (auto* c : std::initializer_list<juce::Component*> { &name, &main, &amount }) addAndMakeVisible (c);
        mainLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::target[param], main);
        amountLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::amount (param), amount);
        amount.setDoubleClickReturnValue (true, 0.0);
        main.textFromValueFunction = [param] (double v) {
            if (param == ids::gPitch) return juce::String (juce::roundToInt (v * 24.0 - 12.0)) + " st";
            if (param == ids::cutoff) return juce::String (juce::roundToInt (v)) + " Hz";
            if (param == ids::dTime) return juce::String (juce::roundToInt (v * 1000.0)) + " ms";
            return juce::String (juce::roundToInt (v * 100.0)) + "%";
        };
        main.updateText();
    }
    void resized() override {
        auto r = getLocalBounds().reduced (2);
        name.setBounds (r.removeFromTop (16));
        amount.setBounds (r.removeFromBottom (12));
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
        g.setColour (look::text); g.setFont (look::font (12.0f));
        g.drawText ("drag mod", getLocalBounds(), juce::Justification::centred);
    }
    void mouseDrag (const juce::MouseEvent&) override {
        if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! c->isDragAndDropActive()) c->startDragging ("mod", this);
    }
};

struct SynthPage : juce::Component {
    juce::OwnedArray<Knob> knobs;
    EnvelopeView amp, mod;

    explicit SynthPage (juce::AudioProcessorValueTreeState& s)
        : amp (s, 0, look::white, "volume envelope"), mod (s, 4, look::voice[3], "mod envelope") {
        for (int k : { ids::vol, ids::cutoff, ids::pd, ids::spread, ids::drift, ids::speed, ids::chaos })
            addAndMakeVisible (knobs.add (new Knob (s, k, ids::title[k])));
        addAndMakeVisible (amp); addAndMakeVisible (mod);
    }
    void paint (juce::Graphics& g) override { look::card (g, getLocalBounds().removeFromTop (130)); }
    void resized() override {
        auto r = getLocalBounds();
        auto row = r.removeFromTop (130).reduced (8, 8);
        const int w = row.getWidth() / knobs.size();
        for (auto* k : knobs) k->setBounds (row.removeFromLeft (w));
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
            b->setColour (juce::TextButton::buttonOnColourId, look::voice[v]);
            addAndMakeVisible (b);
            links.add (new juce::AudioProcessorValueTreeState::ButtonAttachment (s, ids::on (effect, v), *b));
        }
    }
    void paint (juce::Graphics& g) override {
        look::card (g, getLocalBounds());
        g.setColour (look::text); g.setFont (look::font (15.0f));
        g.drawText (title, getLocalBounds().reduced (12, 8).removeFromTop (22), juce::Justification::centredLeft);
    }
    void resized() override {
        auto r = getLocalBounds().reduced (8);
        r.removeFromTop (28);
        auto row = r.removeFromBottom (26);
        const int bw = row.getWidth() / 4;
        for (auto* b : voices) b->setBounds (row.removeFromLeft (bw).reduced (2, 0));
        r.removeFromBottom (30);   // room for the echo route button
        const int h = r.getHeight() / 4;
        for (auto* k : knobs) k->setBounds (r.removeFromTop (h));
    }
};

struct EffectsPage : juce::Component, private juce::Timer {
    juce::OwnedArray<EffectCard> cards;
    juce::TextButton route;
    juce::RangedAudioParameter* routeParam;

    explicit EffectsPage (juce::AudioProcessorValueTreeState& s) : routeParam (s.getParameter ("route")) {
        cards.add (new EffectCard (s, engine::driveFx, "drive", { { ids::drive, "amount" }, { ids::fold, "fold" } }));
        cards.add (new EffectCard (s, engine::crushFx, "crush", { { ids::bits, "bits" }, { ids::rate, "rate" } }));
        cards.add (new EffectCard (s, engine::grainFx, "grain", { { ids::gMix, "mix" }, { ids::gSize, "size" }, { ids::gScatter, "scatter" }, { ids::gPitch, "pitch" } }));
        cards.add (new EffectCard (s, engine::echoFx, "echo", { { ids::dTime, "time" }, { ids::dFeed, "feedback" }, { ids::dMix, "mix" }, { ids::dCross, "cross" } }));
        cards.add (new EffectCard (s, engine::spaceFx, "space", { { ids::rSize, "size" }, { ids::rMix, "mix" }, { ids::shimmer, "shimmer" } }));
        for (auto* c : cards) addAndMakeVisible (c);
        addAndMakeVisible (route);
        route.onClick = [this] {
            const int next = (juce::roundToInt (routeParam->convertFrom0to1 (routeParam->getValue())) + 1) % 3;
            routeParam->beginChangeGesture(); routeParam->setValueNotifyingHost (routeParam->convertTo0to1 ((float) next)); routeParam->endChangeGesture();
        };
        timerCallback(); startTimerHz (10);
    }
    void timerCallback() override { route.setButtonText ("cross to: " + routeParam->getCurrentValueAsText()); }
    void resized() override {
        auto r = getLocalBounds();
        const int w = (r.getWidth() - 32) / 5;
        for (auto* c : cards) { c->setBounds (r.removeFromLeft (w)); r.removeFromLeft (8); }
        const auto echo = cards[3]->getBounds().reduced (10);
        route.setBounds (echo.getX(), echo.getBottom() - 54, echo.getWidth(), 22);
    }
};

struct Editor : juce::AudioProcessorEditor, juce::DragAndDropContainer, private juce::Timer {
    Style style;
    Processor& processor;
    juce::TextButton synthTab { "synth" }, fxTab { "effects" }, random { "randomise" };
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
        for (auto* b : { &synthTab, &fxTab }) b->setColour (juce::TextButton::buttonOnColourId, look::white);
        setSize (860, 760);
        synthTab.setToggleState (true, juce::sendNotificationSync);
        startTimerHz (15);
    }
    ~Editor() override { setLookAndFeel (nullptr); }

    void set (const juce::String& id, float value) {
        if (auto* p = processor.state.getParameter (id)) {
            p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (value)); p->endChangeGesture();
        }
    }
    // New sound within safe ranges. Volume and Chaos are left alone.
    void randomise() {
        auto& rng = juce::Random::getSystemRandom();
        auto between = [&rng] (float a, float b) { return a + (b - a) * rng.nextFloat(); };
        auto maybe = [&] (float chance, float a, float b) { return rng.nextFloat() < chance ? between (a, b) : 0.0f; };
        set ("cutoff", 300.0f * std::pow (20.0f, rng.nextFloat()));
        set ("spread", between (0.2f, 1.0f));      set ("pd", rng.nextFloat());
        set ("drift", maybe (0.5f, 0.1f, 0.7f));   set ("speed", rng.nextFloat());
        set ("drive", maybe (0.4f, 0.1f, 0.8f));   set ("fold", maybe (0.25f, 0.1f, 0.7f));
        set ("bits", maybe (0.25f, 0.1f, 0.7f));   set ("rate", maybe (0.25f, 0.1f, 0.6f));
        set ("gMix", maybe (0.5f, 0.2f, 0.9f));    set ("gSize", rng.nextFloat());
        set ("gScatter", rng.nextFloat());
        const float pitches[] = { 0.0f, 5.0f / 24.0f, 0.5f, 19.0f / 24.0f, 1.0f };
        set ("gPitch", pitches[rng.nextInt (5)]);
        set ("dTime", between (0.05f, 0.8f));      set ("dFeed", between (0.1f, 0.7f));
        set ("dMix", maybe (0.7f, 0.1f, 0.6f));    set ("dCross", rng.nextFloat());
        set ("route", (float) rng.nextInt (3));
        set ("rSize", between (0.3f, 0.9f));       set ("rMix", maybe (0.7f, 0.1f, 0.6f));
        set ("shimmer", maybe (0.35f, 0.2f, 0.8f));
        set ("a", std::pow (rng.nextFloat(), 3.0f) + 0.002f);  set ("d", between (0.05f, 1.0f));
        set ("s", between (0.3f, 1.0f));                        set ("r", between (0.05f, 1.5f));
        set ("ma", std::pow (rng.nextFloat(), 3.0f) + 0.002f); set ("md", between (0.05f, 1.5f));
        set ("ms", between (0.0f, 0.5f));                       set ("mr", between (0.05f, 1.0f));
        for (int t = 1; t < ids::targets; ++t)
            if (t != ids::chaos) set (ids::amount (t), rng.nextFloat() < 0.2f ? between (-0.4f, 0.5f) : 0.0f);
        for (int f = 0; f < engine::effects; ++f)
            for (int v = 0; v < 4; ++v) set (ids::on (f, v), rng.nextFloat() < 0.65f ? 1.0f : 0.0f);
    }
    void timerCallback() override {
        const int v = processor.lastVoice.load();
        if (v != shownVoice) { shownVoice = v; repaint (0, 0, getWidth(), 44); }
    }
    void paint (juce::Graphics& g) override {
        g.fillAll (look::page);
        g.setColour (look::text); g.setFont (look::font (20.0f));
        g.drawText ("four voice  v05", 14, 0, 240, 44, juce::Justification::centredLeft);
        g.setColour (look::dim); g.setFont (look::font (12.0f));
        g.drawText (shownVoice == 0 ? juce::String ("play something") : "voice " + juce::String (shownVoice),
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
        scope.setBounds (r.removeFromTop (160));
        r.removeFromTop (10);
        synthPage.setBounds (r); effectsPage.setBounds (r);
    }
};
