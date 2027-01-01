// The Four Voice window: one tab per voice, drag the "Mod" tag onto a knob to map the mod envelope.
#pragma once

namespace look {
    const juce::Colour back (0xff1d1b2e), panel (0xff29263f), text (0xfff2efff), dim (0xff9d97bd), mod (0xffffffff);
    const juce::Colour voice[] = { juce::Colour (0xffff6b9a), juce::Colour (0xffffb84d), juce::Colour (0xff5fe0b0), juce::Colour (0xff6fa8ff) };
}

// Draws the mod amount bar out from the middle, so zero looks empty.
struct Style : juce::LookAndFeel_V4 {
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override {
        const float cy = (float) y + (float) h * 0.5f, cx = (float) x + (float) w * 0.5f;
        g.setColour (look::panel.brighter (0.2f)); g.fillRoundedRectangle ((float) x, cy - 3, (float) w, 6, 3);
        g.setColour (look::mod);
        g.fillRect (juce::jmin (cx, pos), cy - 3, std::abs (pos - cx), 6.0f);
        g.fillEllipse (pos - 6, cy - 6, 12, 12);
    }
};

// A knob with its mod amount underneath. Accepts the Mod tag when dropped on it.
struct Knob : juce::Component, juce::DragAndDropTarget {
    juce::Slider main { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Slider amount { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label name;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mainLink, amountLink;
    bool hover = false;

    Knob (juce::AudioProcessorValueTreeState& state, int voice, int param, int modParam, const juce::String& title) {
        const auto colour = look::voice[voice];
        name.setText (title, juce::dontSendNotification);
        name.setJustificationType (juce::Justification::centred);
        main.setColour (juce::Slider::rotarySliderFillColourId, colour);
        main.setColour (juce::Slider::thumbColourId, colour);
        main.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        amount.setTooltip ("Mod envelope amount. Double-click to clear.");
        for (auto* c : std::initializer_list<juce::Component*> { &name, &main, &amount }) addAndMakeVisible (c);
        mainLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::of (param, voice), main);
        amountLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::of (modParam, voice), amount);
        amount.setDoubleClickReturnValue (true, 0.0);
        main.textFromValueFunction = [param] (double v) {
            if (param == ids::cutoff) return juce::String (juce::roundToInt (v)) + " Hz";
            if (param == ids::pan) {
                const int p = juce::roundToInt ((v - 0.5) * 200.0);
                return p == 0 ? juce::String ("Centre") : juce::String (std::abs (p)) + (p < 0 ? " L" : " R");
            }
            return juce::String (juce::roundToInt (v * 100.0)) + "%";
        };
        main.updateText();
    }
    void resized() override {
        auto r = getLocalBounds().reduced (6, 0);
        name.setBounds (r.removeFromTop (22));
        amount.setBounds (r.removeFromBottom (22));
        main.setBounds (r);
    }
    void paintOverChildren (juce::Graphics& g) override {
        if (hover) { g.setColour (look::mod); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2), 8.0f, 2.0f); }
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

    EnvelopeView (juce::AudioProcessorValueTreeState& state, int voice, int first, juce::Colour c, juce::String t)
        : colour (c), title (std::move (t)) {
        for (int i = 0; i < 4; ++i) {
            params[i] = state.getParameter (ids::of (first + i, voice));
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
        g.setColour (look::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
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

// Drag this onto a knob to map the mod envelope to it.
struct ModTag : juce::Component {
    ModTag() { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics& g) override {
        g.setColour (look::mod); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        g.setColour (look::back); g.drawText ("Drag to a knob", getLocalBounds(), juce::Justification::centred);
    }
    void mouseDrag (const juce::MouseEvent&) override {
        if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! c->isDragAndDropActive()) c->startDragging ("mod", this);
    }
};

struct VoicePage : juce::Component {
    Knob volume, cutoff, pan, pd;
    EnvelopeView amp, mod;
    ModTag tag;

    VoicePage (juce::AudioProcessorValueTreeState& s, int v)
        : volume (s, v, ids::vol, ids::toVol, "Volume"), cutoff (s, v, ids::cutoff, ids::toCutoff, "Cutoff"),
          pan (s, v, ids::pan, ids::toPan, "Pan"), pd (s, v, ids::pd, ids::toPd, "Phase distortion"),
          amp (s, v, ids::attack, look::voice[v], "Volume envelope"), mod (s, v, ids::mAttack, look::mod, "Mod envelope") {
        for (auto* c : std::initializer_list<juce::Component*> { &volume, &cutoff, &pan, &pd, &amp, &mod, &tag }) addAndMakeVisible (c);
    }
    void resized() override {
        auto r = getLocalBounds();
        auto knobs = r.removeFromTop (170);
        const int w = knobs.getWidth() / 4;
        for (auto* k : { &volume, &cutoff, &pan, &pd }) k->setBounds (knobs.removeFromLeft (w));
        r.removeFromTop (12);
        amp.setBounds (r.removeFromLeft (r.getWidth() / 2 - 6));
        r.removeFromLeft (12);
        mod.setBounds (r);
        tag.setBounds (r.getRight() - 120, r.getY() + 6, 112, 22);
    }
};

struct Editor : juce::AudioProcessorEditor, juce::DragAndDropContainer {
    Style style;
    juce::OwnedArray<juce::TextButton> tabs;
    juce::OwnedArray<VoicePage> pages;
    juce::TooltipWindow tips { this };

    explicit Editor (Processor& p) : juce::AudioProcessorEditor (p) {
        style.setColour (juce::Label::textColourId, look::text);
        style.setColour (juce::Slider::textBoxTextColourId, look::dim);
        style.setColour (juce::Slider::rotarySliderOutlineColourId, look::panel.brighter (0.2f));
        style.setColour (juce::TextButton::buttonColourId, look::panel);
        style.setColour (juce::TextButton::textColourOffId, look::text);
        style.setColour (juce::TextButton::textColourOnId, look::back);
        setLookAndFeel (&style);
        for (int v = 0; v < 4; ++v) {
            auto* tab = tabs.add (new juce::TextButton ("Voice " + juce::String (v + 1)));
            tab->setColour (juce::TextButton::buttonOnColourId, look::voice[v]);
            tab->setClickingTogglesState (true);
            tab->setRadioGroupId (1);
            tab->onClick = [this] { for (int i = 0; i < 4; ++i) pages[i]->setVisible (tabs[i]->getToggleState()); };
            addAndMakeVisible (tab);
            addChildComponent (pages.add (new VoicePage (p.state, v)));
        }
        setSize (660, 460);
        tabs[0]->setToggleState (true, juce::sendNotificationSync);
    }
    ~Editor() override { setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override { g.fillAll (look::back); }
    void resized() override {
        auto r = getLocalBounds().reduced (14);
        auto top = r.removeFromTop (32);
        const int w = top.getWidth() / 4;
        for (auto* t : tabs) t->setBounds (top.removeFromLeft (w).reduced (3, 0));
        r.removeFromTop (10);
        for (auto* page : pages) page->setBounds (r);
    }
};