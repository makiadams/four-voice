// The Four Voice window: a one-colour terminal. Bars instead of knobs, four rings for the four voices,
// one effect open at a time, a prompt at the bottom, and a little guy in the corner who reacts to what you play.
#pragma once
#include "Quips.h"

constexpr int deskWidth = 1000, deskHeight = 710;
static const juce::Colour paper (0xff050505);

// Every part of the window talks to the others through this.
struct Desk {
    Processor& processor;
    juce::Colour ink { 0xffdcd8cf };
    bool modUsed = false;    // has Shift-drag been used since the window opened?
    int drags = 0;
    explicit Desk (Processor& p) : processor (p) {}
    virtual ~Desk() = default;
    juce::Colour mid() const { return paper.interpolatedWith (ink, 0.62f); }
    juce::Colour dim() const { return paper.interpolatedWith (ink, 0.46f); }    // names of things that are off
    juce::Colour low() const { return paper.interpolatedWith (ink, 0.24f); }
    virtual void log (const juce::String&) = 0;
    virtual bool say (const juce::String& about, int quietFor = 1200) = 0;
    virtual bool hint() = 0;
    virtual void comment (const juce::String& param, float position) = 0;
};

namespace type {
    inline juce::Font font (float size = 13.0f) {
        static const juce::String face = [] {
            const auto installed = juce::Font::findAllTypefaceNames();
            for (auto* name : { "Menlo", "Consolas" }) if (installed.contains (name)) return juce::String (name);
            return juce::Font::getDefaultMonospacedFontName();
        }();
        auto make = [] (float points) { return juce::Font (juce::FontOptions().withName (face).withStyle ("Regular").withPointHeight (points)); };
        // The layout is drawn for Menlo, so other fonts are scaled until their characters are as wide.
        static const float scale = face == "Menlo" ? 1.0f : juce::jlimit (0.8f, 1.25f, 60.2f / juce::jmax (1.0f, juce::GlyphArrangement::getStringWidth (make (100.0f), "0")));
        return make (size * scale);
    }
    inline float width (float size = 13.0f) { return juce::GlyphArrangement::getStringWidth (font (size), "0000000000") / 10.0f; }
    inline void draw (juce::Graphics& g, const juce::String& text, float x, float y, float h = 18.0f, float size = 13.0f) {
        g.setFont (font (size));
        g.drawText (text, juce::Rectangle<float> (x, y, 1200, h), juce::Justification::centredLeft, false);
    }
    inline void right (juce::Graphics& g, const juce::String& text, float edge, float y, float h = 18.0f) {
        g.setFont (font());
        g.drawText (text, juce::Rectangle<float> (edge - 400, y, 400, h), juce::Justification::centredRight, false);
    }
}

// Dotted lines on a fixed grid, like a dot-matrix display.
struct Dots {
    juce::RectangleList<float> list;
    void line (float x0, float y0, float x1, float y1, float step) {
        const int n = juce::jmax (1, (int) std::ceil (juce::jmax (std::abs (x1 - x0), std::abs (y1 - y0)) / step));
        for (int i = 0; i <= n; ++i) {
            const float t = (float) i / (float) n;
            list.addWithoutMerging ({ std::round ((x0 + (x1 - x0) * t) / step) * step - 1, std::round ((y0 + (y1 - y0) * t) / step) * step - 1, 2, 2 });
        }
    }
    void fill (juce::Graphics& g, juce::Colour c) { g.setColour (c); g.fillRectList (list); list.clear(); }
};

struct TextButton : juce::Button {
    Desk& desk;
    bool lit = true, framed = false, invert = true;
    TextButton (Desk& d, const juce::String& text, const juce::String& description = {}) : juce::Button (text), desk (d) {
        setButtonText (text); setTitle (description.isEmpty() ? text : description);
        setMouseCursor (juce::MouseCursor::PointingHandCursor); setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false);
    }
    int idealWidth() const { return juce::roundToInt ((float) getButtonText().length() * type::width()) + 4; }
    void paintButton (juce::Graphics& g, bool over, bool) override {
        const auto r = getLocalBounds().toFloat();
        const bool flip = over && invert;
        if (flip) { g.setColour (desk.ink); g.fillRect (r); }
        if (framed) { g.setColour (over ? desk.ink : desk.low()); g.drawRect (r, 1.0f); }
        g.setColour (flip ? paper : lit || over ? desk.ink : desk.mid());
        type::draw (g, getButtonText(), framed ? 7.0f : 2.0f, 0, r.getHeight());
    }
};

// A parameter drawn as ####----. Drag to set it. Hold Shift at any point in a drag to set its mod amount instead.
// A tab is an effect's main control: dragging sets it like any other bar, and clicking opens the rest of the effect.
struct Bar : juce::Component, juce::SettableTooltipClient {
    enum Style { row, big, card, tab };
    Desk& desk; const Style style; const juce::String label; juce::String name;
    juce::RangedAudioParameter *param, *modParam;
    juce::ParameterAttachment link; std::unique_ptr<juce::ParameterAttachment> modLink;
    std::function<juce::String()> readout;
    std::function<void()> onClick; std::function<bool()> running;    // tabs only
    bool centred = false;    // off in the middle, like snap
    bool open = false, pressed = false, wasRunning = false;
    bool dropping = false, dragging = false, modding = false, usedMod = false;
    float startX = 0, lastX = 0, startValue = 0;

    Bar (Desk& d, const juce::String& id, const juce::String& shown, Style s, const juce::String& group = {})
        : desk (d), style (s), label (shown), name (group.isEmpty() ? shown : group + " " + shown),
          param (d.processor.state.getParameter (id)), modParam (d.processor.state.getParameter (id + "Mod")),
          link (*param, [this] (float) { repaint(); }) {
        if (modParam != nullptr) modLink = std::make_unique<juce::ParameterAttachment> (*modParam, [this] (float) { repaint(); });
        setTitle (name); setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        setMouseClickGrabsKeyboardFocus (false);
    }
    float value() const { return param->getValue(); }
    float mod() const { return modParam != nullptr ? modParam->getValue() * 2.0f - 1.0f : 0.0f; }
    juce::String text() const { return readout ? readout() : param->getCurrentValueAsText(); }
    // At zero most controls do nothing, so they dim and say "off". A speed or a size of zero still means something.
    bool isOff() const {
        static const juce::StringArray never { "speed", "chRate", "flRate", "gSize", "rSize" };
        const auto t = text();
        return std::abs (mod()) < 0.004f && (t == "off" || (t == "0%" && ! never.contains (param->getParameterID())));
    }
    juce::String shown() const { const auto t = text(); return t == "0%" && isOff() ? juce::String ("off") : t; }
    static juce::String percent (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }

    void paint (juce::Graphics& g) override {
        const float size = style == big ? 18.0f : 13.0f, cw = type::width (size);
        const float h = style == card || style == tab ? 17.0f : (float) getHeight();
        const bool dull = style == tab ? ! running() : isOff();
        if (style == tab) {
            const auto r = getLocalBounds().toFloat();
            if (open) { g.setColour (paper); g.fillRect (r); g.setColour (desk.low()); g.drawRect (r.withTrimmedBottom (-2.0f), 1.0f); }
            else if (isMouseOver()) { g.setColour (desk.low()); g.drawRect (r.withTrimmedBottom (3.0f), 1.0f); }
            if (dropping) { g.setColour (desk.ink); g.drawRect (r.withTrimmedBottom (3.0f), 1.0f); }
            g.setColour (dull ? desk.dim() : desk.ink);
            if (dull) g.drawRect (9.0f, 9.0f, 7.0f, 7.0f, 1.0f); else g.fillRect (9.0f, 9.0f, 7.0f, 7.0f);
            type::draw (g, label, 23, 4, h);
            g.setColour (dull ? desk.dim() : desk.mid()); type::right (g, isOff() && ! dull ? "on" : shown(), (float) getWidth() - 9, 4, h);
        } else {
            if (dropping || isMouseOver()) {
                g.setColour (desk.ink); g.fillRect (0.0f, (h - 17.0f) * 0.5f, (float) label.length() * type::width() + 1, 17.0f); g.setColour (paper);
            } else g.setColour (dull ? desk.dim() : style == card ? desk.mid() : desk.ink);
            type::draw (g, label, 0, 0, h);
            g.setColour (dull ? desk.dim() : desk.mid()); type::right (g, shown(), (float) getWidth(), 0, h);
        }
        const int n = style == big || style == tab ? 14 : 20;
        const float x = style == card ? 0.0f : style == tab ? 9.0f : 9.0f * type::width(), y = style == card ? 16.0f : style == tab ? 23.0f : 0.0f;
        const int a = juce::roundToInt (value() * (float) n), m = juce::roundToInt (juce::jlimit (0.0f, 1.0f, value() + mod()) * (float) n);
        const bool modded = std::abs (mod()) > 0.004f;
        juce::String on, off, moved;
        for (int i = 0; i < n; ++i) {
            const bool inMod = modded && i >= juce::jmin (a, m) && i < juce::jmax (a, m);
            const bool filled = centred ? i >= juce::jmin (a, n / 2) && i < juce::jmax (a, n / 2) : i < a;
            on << (! inMod && filled ? "#" : " "); off << (! inMod && ! filled ? "-" : " "); moved << (inMod ? "=" : " ");
        }
        auto part = [&] (const juce::String& s, juce::Colour c) {
            g.setColour (c); g.setFont (type::font (size));
            for (int i = 0; i < n; ++i) if (s[i] != ' ')
                g.drawText (s.substring (i, i + 1), juce::Rectangle<float> (x + (float) i * cw, y, cw + 2, h), juce::Justification::centredLeft, false);
        };
        part (off, desk.low()); part (on, desk.ink); part (moved, desk.mid());
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    void grab (float x, bool mods) {
        modding = mods; usedMod = usedMod || mods;
        startX = lastX = x; startValue = mods ? mod() : value();
    }
    bool wantsMod (const juce::MouseEvent& e) const { return e.mods.isShiftDown() && modParam != nullptr; }
    void begin (float x, bool mods) {
        desk.processor.remember();
        dragging = true; usedMod = false;
        link.beginGesture(); if (modLink) modLink->beginGesture();
        grab (x, mods);
    }
    void mouseMove (const juce::MouseEvent& e) override {
        if (style == tab) setMouseCursor (e.position.y > 20 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        if (style == tab) { pressed = true; startX = e.position.x; return; }    // not a drag until it moves
        begin (e.position.x, wantsMod (e));
    }
    void mouseDrag (const juce::MouseEvent& e) override {
        if (pressed && ! dragging && std::abs (e.position.x - startX) > 2) begin (startX, wantsMod (e));
        if (! dragging) return;
        // Pressing or releasing Shift mid-drag carries on from where the pointer is.
        if (wantsMod (e) != modding) grab (lastX, wantsMod (e));
        lastX = e.position.x;
        if (lastX == startX && ! modding) return;
        const float v = startValue + (lastX - startX) / 170.0f;
        if (modding) {
            if (lastX != startX) desk.modUsed = true;
            modLink->setValueAsPartOfGesture (juce::jlimit (-1.0f, 1.0f, v));
            desk.log (name + " mod = " + percent (mod()));
        } else {
            link.setValueAsPartOfGesture (param->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, v)));
            desk.log (name + " = " + text());
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override {
        const bool clicked = pressed && ! dragging; pressed = false;
        if (clicked && onClick) onClick();
        if (! dragging) return;
        dragging = false;
        link.endGesture(); if (modLink) modLink->endGesture();
        const bool modded = std::abs (mod()) > 0.004f;
        desk.log (name + " = " + text() + (modded ? "   mod " + percent (mod()) : juce::String()));
        if (usedMod) { if (modded) desk.say ("mod"); return; }
        ++desk.drags;
        if (desk.drags < 3 || ! desk.hint()) desk.comment (param->getParameterID(), value());
    }
    void mouseDoubleClick (const juce::MouseEvent&) override {
        if (style == tab) return;
        link.setValueAsCompleteGesture (param->convertFrom0to1 (param->getDefaultValue()));
        if (modLink) modLink->setValueAsCompleteGesture (0.0f);
    }
    void dropMod() {
        desk.processor.remember();
        if (std::abs (mod()) < 0.004f) modLink->setValueAsCompleteGesture (value() > 0.7f ? -0.5f : 0.5f);
        desk.log ("mod envelope now moves " + name); desk.say ("mod");
    }

    struct Accessible : juce::AccessibilityValueInterface {
        Bar& bar; explicit Accessible (Bar& b) : bar (b) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return bar.value(); }
        juce::String getCurrentValueAsString() const override { return bar.text(); }
        void setValue (double v) override { bar.link.setValueAsCompleteGesture (bar.param->convertFrom0to1 ((float) v)); }
        void setValueAsString (const juce::String& s) override { bar.link.setValueAsCompleteGesture (s.getFloatValue() * (s.containsChar (0x25) ? 0.01f : 1.0f)); }
        AccessibleValueRange getRange() const override { return { { 0.0, 1.0 }, 0.01 }; }
    };
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        juce::AccessibilityActions actions; if (style == tab) actions.addAction (juce::AccessibilityActionType::press, [this] { if (onClick) onClick(); });
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, std::move (actions),
                                                             juce::AccessibilityHandler::Interfaces { std::make_unique<Accessible> (*this) });
    }
};

// A dotted ADSR with three draggable points: attack, decay/sustain and release.
struct EnvelopeView : juce::Component {
    Desk& desk; const int first; const juce::String title;
    juce::RangedAudioParameter* params[4]; juce::OwnedArray<juce::ParameterAttachment> links;
    int dragging = -1, hover = -1; float level = 0;
    static constexpr float x0 = 8, y0 = 12, y1 = 72;

    EnvelopeView (Desk& d, int firstParam, const juce::String& t) : desk (d), first (firstParam), title (t) {
        for (int i = 0; i < 4; ++i) {
            params[i] = d.processor.state.getParameter (ids::env[first + i]);
            links.add (new juce::ParameterAttachment (*params[i], [this] (float) { repaint(); }));
        }
        setTitle (title); setMouseClickGrabsKeyboardFocus (false);
    }
    float span() const { return (float) getWidth() - 16.0f; }
    float segment() const { return span() * 0.28f; }
    float v (int i) const { return params[i]->getValue(); }
    juce::Point<float> point (int i) const {
        const float ax = x0 + v (0) * segment(), dx = ax + v (1) * segment();
        if (i == 0) return { ax, y0 };
        if (i == 1) return { dx, y1 - v (2) * (y1 - y0) };
        return { dx + span() * 0.12f + v (3) * segment(), y1 };
    }
    int nearest (juce::Point<float> p) const {
        int best = -1; float distance = 25;
        for (int i = 0; i < 3; ++i) if (const float d = point (i).getDistanceFrom (p); d < distance) { distance = d; best = i; }
        return best;
    }
    juce::String text() const {
        static const char* names[] = { "a ", "d ", "s ", "r " };
        juce::String s;
        for (int i = 0; i < 4; ++i) s << (names[i] + params[i]->getCurrentValueAsText().removeCharacters (" ")).paddedRight (' ', 10);
        return s.trimEnd();
    }
    void paint (juce::Graphics& g) override {
        Dots dots;
        dots.line (x0, y1, x0 + span(), y1, 6); dots.fill (g, desk.low());
        if (level > 0.01f) { dots.line (2, y1, 2, y1 - level * (y1 - y0), 3); dots.fill (g, desk.mid()); }
        const auto p = point (0), q = point (1), r = point (2); const float hold = q.x + span() * 0.12f;
        dots.line (x0, y1, p.x, p.y, 3); dots.line (p.x, p.y, q.x, q.y, 3); dots.line (q.x, q.y, hold, q.y, 3); dots.line (hold, q.y, r.x, r.y, 3);
        dots.fill (g, desk.ink);
        for (int i = 0; i < 3; ++i) {
            const float s = i == dragging || i == hover ? 11.0f : 8.0f;
            const auto box = juce::Rectangle<float> (s, s).withCentre (point (i));
            g.setColour (desk.ink); g.fillRect (box);
            if (i != dragging) { g.setColour (paper); g.fillRect (box.reduced (2)); }
        }
        g.setColour (desk.mid()); type::draw (g, text(), 0, (float) getHeight() - 18);
    }
    void mouseMove (const juce::MouseEvent& e) override {
        const int h = nearest (e.position);
        if (h != hover) { hover = h; setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor); repaint(); }
    }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override {
        dragging = nearest (e.position);
        if (dragging < 0) return;
        desk.processor.remember();
        for (auto* l : links) l->beginGesture();
    }
    void put (int i, float position) { links[i]->setValueAsPartOfGesture (params[i]->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, position))); }
    void mouseDrag (const juce::MouseEvent& e) override {
        if (dragging == 0) put (0, (e.position.x - x0) / segment());
        if (dragging == 1) { put (1, (e.position.x - point (0).x) / segment()); put (2, (y1 - e.position.y) / (y1 - y0)); }
        if (dragging == 2) put (3, (e.position.x - point (1).x - span() * 0.12f) / segment());
        if (dragging >= 0) { desk.log (title + "   " + text()); repaint(); }
    }
    void mouseUp (const juce::MouseEvent&) override {
        if (dragging < 0) return;
        for (auto* l : links) l->endGesture();
        dragging = -1; repaint();
        if (first == 0) { if (v (0) > 0.3f) desk.say ("attack"); else if (v (3) > 0.55f) desk.say ("pad"); else if (v (2) < 0.15f) desk.say ("pluck"); }
    }
    void mouseDoubleClick (const juce::MouseEvent&) override {
        for (int i = 0; i < 4; ++i) links[i]->setValueAsCompleteGesture (params[i]->convertFrom0to1 (params[i]->getDefaultValue()));
    }
};

// Each voice is a ring made of its own waveform. The rings share a centre, then fan out to where each voice sits in stereo.
struct Rings : juce::Component {
    Desk& desk;
    float gain[4] { 4, 4, 4, 4 }, offset[4] {}, loudness = 0;
    std::array<std::array<float, Processor::scopeSize>, 4> data {};
    explicit Rings (Desk& d) : desk (d) { setInterceptsMouseClicks (false, false); }

    void update() {
        constexpr int size = Processor::scopeSize;
        auto& p = desk.processor; const int w = p.scopeWrite.load();
        loudness = 0;
        for (size_t v = 0; v < 4; ++v) {
            float peak = 0;
            for (int i = 0; i < size; ++i) {
                data[v][(size_t) i] = p.scope[v][(size_t) ((w + i) % size)].load (std::memory_order_relaxed);
                if (i >= 648) peak = juce::jmax (peak, std::abs (data[v][(size_t) i]));
            }
            loudness = juce::jmax (loudness, peak);
            gain[v] += 0.25f * (juce::jmin (14.0f, 0.9f / juce::jmax (peak, 0.001f)) - gain[v]);
            offset[v] += 0.4f * ((p.pans[v].load() - 0.5f) * (float) getWidth() * 0.67f - offset[v]);
        }
        repaint();
    }
    void paint (juce::Graphics& g) override {
        static const float brightness[] = { 1.0f, 0.72f, 0.52f, 0.38f };
        constexpr int shown = 700, points = 360;
        const float cx = (float) getWidth() * 0.5f, cy = (float) getHeight() * 0.5f + 6;
        for (int v = 3; v >= 0; --v) {
            const auto& d = data[(size_t) v];
            auto at = [&d] (float i) { const int a = (int) i; const float f = i - (float) a; return d[(size_t) a] + f * (d[(size_t) juce::jmin (a + 1, (int) d.size() - 1)] - d[(size_t) a]); };
            int start = (int) d.size() - 1 - shown; float peak = 0;
            for (float x : d) peak = juce::jmax (peak, std::abs (x));
            for (int i = start; i > start - shown + 110; --i) if (d[(size_t) i - 1] <= 0 && d[(size_t) i] > 0) { start = i; break; }
            Dots dots; float px = 0, py = 0;
            for (int i = 0; i <= points; ++i) {
                const float u = (float) i / points, x = u * shown;
                // The last stretch fades into what came before the start, so the ring closes.
                const float w = juce::jlimit (0.0f, 1.0f, (u - 0.86f) / 0.14f);
                float y = at ((float) start + x) * (1 - w); if (w > 0) y += at ((float) start + x - shown) * w;
                const float radius = 49 + juce::jlimit (-1.0f, 1.0f, y * gain[v]) * 24, angle = u * juce::MathConstants<float>::twoPi - juce::MathConstants<float>::halfPi;
                const float nx = cx + offset[v] + std::cos (angle) * radius, ny = cy + std::sin (angle) * radius;
                if (i > 0) dots.line (px, py, nx, ny, 3);
                px = nx; py = ny;
            }
            dots.fill (g, desk.ink.withAlpha (peak < 0.0005f ? 0.2f : brightness[v]));
        }
    }
};

// The little guy: a horned head, drawn dot by dot. He nods at every note, looks towards the voice that
// played it, and dozes off when you stop.
// Click him to hush him.
struct Guy : juce::Component {
    Desk& desk; std::function<void()> onClick;
    bool asleep = false, shut = false; float nod = 0; int drop = 0, gaze = 0, snore = 1;
    explicit Guy (Desk& d) : desk (d) { setMouseCursor (juce::MouseCursor::PointingHandCursor); setTitle ("The guy. Click to mute or unmute him"); setMouseClickGrabsKeyboardFocus (false); }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick(); }
    // struck is true for a moment after each note: his head drops, then comes back up more slowly.
    void update (bool struck, int voice, bool sleeping) {
        const auto t = juce::Time::getMillisecondCounter();
        const auto before = std::make_tuple (asleep, shut, drop, gaze, snore);
        asleep = sleeping; shut = sleeping || (nod < 0.3f && t % 3700 < 130);
        nod += struck ? 0.6f * (1 - nod) : -0.28f * nod; if (! struck && nod < 0.02f) nod = 0;
        drop = juce::roundToInt (nod * 2);
        gaze = sleeping || voice < 0 ? 0 : voice < 2 ? -1 : 1;
        snore = sleeping ? (int) (t / 700 % 3) + 1 : 1;
        if (before != std::make_tuple (asleep, shut, drop, gaze, snore)) repaint();
    }
    // The left half and the middle; the right half mirrors it. # is him, e an eye, p a pupil, which hangs from the lid.
    static char dot (int x, int y) {
        static const char* rows[] = { "..#........", ".##........", ".###.......", "#####......", "###########", "###########", "###########", "##e########", "##eeepp####",
                                      "##eeeppe###", "##eeeeeee##", "###eeeee###", ".##########", ".##########", "..#########", "....#######", "......#####" };
        return x < 0 || x > 20 || y < 0 || y > 16 ? '.' : rows[y][x > 10 ? 20 - x : x];
    }
    // His eyes when they're shut, asleep or blinking: narrow slits.
    static bool resting (int x, int y) { const int c = x > 10 ? 20 - x : x; return (y == 8 && (c == 2 || c == 3)) || (y == 9 && c >= 4 && c <= 6) || (y == 10 && (c == 7 || c == 8)); }
    void paint (juce::Graphics& g) override {
        juce::RectangleList<float> dots;
        // He lives on a fixed grid, like a low-res screen: dots switch on and off but never slide. In a nod his face
        // moves down whole rows, and the row under his eyes folds away so his chin moves less.
        for (int y = 0; y < 17; ++y) {
            if (drop > 0 && y == 13) continue;
            const int row = y + (y < 13 ? drop : juce::jmax (0, drop - 1));
            for (int x = 0; x < 21; ++x)
                if (dot (x, y) != '.' && ! (shut ? resting (x - gaze, y) : dot (x - gaze, y) == 'e'))
                    dots.addWithoutMerging ({ 6.0f + (float) x * 3, 9.0f + (float) row * 3, 2.3f, 2.3f });
        }
        g.setColour (asleep ? desk.mid() : desk.ink); g.fillRectList (dots);
        if (asleep) type::draw (g, juce::String::repeatedString ("z", snore), 28, 5, 12, 10);
    }
};

struct Bubble : juce::Component {
    Desk& desk; juce::String text;
    explicit Bubble (Desk& d) : desk (d) { setInterceptsMouseClicks (false, false); }
    void show (const juce::String& t, int right, int y) {
        text = t; const int w = juce::roundToInt ((float) t.length() * type::width()) + 28;
        setBounds (right - w, y, w, 20); setVisible (true); repaint();
    }
    void paint (juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat().withTrimmedRight (9);
        g.setColour (paper); g.fillAll();
        g.setColour (desk.mid()); g.drawRect (box, 1.0f);
        g.setColour (desk.ink); type::draw (g, text, 9, 0, 20); type::draw (g, ">", box.getRight() + 1, 0, 20);
    }
};

// Pick it up and drop it on a bar.
struct ModTag : juce::Component {
    Desk& desk; std::function<Bar* (juce::Point<int>)> find; Bar* over = nullptr;
    explicit ModTag (Desk& d) : desk (d) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); setTitle ("Drag onto a bar to modulate it"); setMouseClickGrabsKeyboardFocus (false); }
    void paint (juce::Graphics& g) override {
        g.fillAll (isMouseOverOrDragging() ? desk.ink : paper); g.setColour (isMouseOverOrDragging() ? paper : desk.ink);
        type::draw (g, "[drag mod]", 2, 0, (float) getHeight());
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void aim (Bar* b) { if (b == over) return; if (over) { over->dropping = false; over->repaint(); } over = b; if (over) { over->dropping = true; over->repaint(); } }
    void mouseDrag (const juce::MouseEvent& e) override { aim (find (e.getEventRelativeTo (getParentComponent()).getPosition())); }
    void mouseUp (const juce::MouseEvent&) override {
        auto* target = over; aim (nullptr); repaint();
        if (target) target->dropMod(); else desk.log ("drop [drag mod] on any bar");
    }
};

// One-line text input in the terminal's own style. It only accepts the keyboard once it has been clicked (or opened
// for naming a preset) and gives it straight back, so the host's musical typing keeps working.
struct Input : juce::TextEditor {
    Input() {
        setFont (type::font()); setBorder ({}); setIndents (0, 1); setScrollbarsShown (false);
        setSelectAllWhenFocused (false); setEscapeAndReturnKeysConsumed (true);
        setWantsKeyboardFocus (false);
    }
    void listen (bool on) {
        setWantsKeyboardFocus (on);
        if (on && isShowing()) grabKeyboardFocus();
        if (! on && hasKeyboardFocus (true)) juce::Component::unfocusAllComponents();
    }
    void mouseDown (const juce::MouseEvent& e) override { listen (true); juce::TextEditor::mouseDown (e); }
    void focusLost (FocusChangeType cause) override { juce::TextEditor::focusLost (cause); setWantsKeyboardFocus (false); }
    void ink (Desk& d, const juce::String& hint) {
        setColour (backgroundColourId, juce::Colours::transparentBlack); setColour (outlineColourId, juce::Colours::transparentBlack);
        setColour (focusedOutlineColourId, juce::Colours::transparentBlack); setColour (shadowColourId, juce::Colours::transparentBlack);
        setColour (highlightColourId, d.ink.withAlpha (0.35f)); setColour (highlightedTextColourId, d.ink);
        setColour (juce::CaretComponent::caretColourId, d.ink);
        applyColourToAllText (d.ink); setColour (textColourId, d.ink); setTextToShowWhenEmpty (hint, d.mid());
    }
};

// The preset menu: factory sounds, your own, and saving.
struct PresetMenu : juce::Component {
    Desk& desk; Presets& presets;
    std::function<void()> onClose; std::function<void (const Presets::Item&)> onLoad, onRemove; std::function<void (const juce::String&)> onSave;
    struct Row : juce::Component {
        PresetMenu& menu; juce::String text, sure; std::function<void()> action, remove; bool armed = false, heading = false;
        explicit Row (PresetMenu& m) : menu (m) { setMouseClickGrabsKeyboardFocus (false); }
        bool onRemove (const juce::MouseEvent& e) const { return remove && e.position.x > (float) getWidth() - (armed ? 84.0f : 36.0f); }
        void paint (juce::Graphics& g) override {
            const bool lit = ! heading && isMouseOver();
            if (lit) { g.setColour (menu.desk.ink); g.fillAll(); }
            g.setColour (lit ? paper : heading ? menu.desk.mid() : menu.desk.ink);
            type::draw (g, text, 10, 0, (float) getHeight());
            if (remove) type::right (g, armed ? "[delete?]" : "[x]", (float) getWidth() - 10, 0, (float) getHeight());
        }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { armed = false; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override {
            if (heading || ! contains (e.getPosition())) return;
            if (onRemove (e)) { if (! armed) { armed = true; repaint(); return; } auto f = remove; f(); return; }
            if (auto f = action) f();
        }
    };
    juce::Viewport view; juce::Component list; juce::OwnedArray<Row> rows;
    Input name; TextButton confirm { desk, "[save]" }; juce::String sure; bool naming = false;

    PresetMenu (Desk& d, Presets& p) : desk (d), presets (p) {
        view.setViewedComponent (&list, false); view.setScrollBarsShown (true, false); view.setScrollBarThickness (6); view.setWantsKeyboardFocus (false);
        addAndMakeVisible (view); addChildComponent (name); addChildComponent (confirm);
        name.setInputRestrictions (18);
        name.onTextChange = [this] { sure = {}; confirm.setButtonText ("[save]"); };
        name.onReturnKey = confirm.onClick = [this] { submit(); };
        name.onEscapeKey = [this] { if (onClose) onClose(); };
    }
    void paint (juce::Graphics& g) override {
        g.fillAll (paper); g.setColour (desk.ink); g.drawRect (getLocalBounds());
        if (naming) { g.setColour (desk.mid()); type::draw (g, "save this sound as", 10, 6); g.fillRect (10, 46, getWidth() - 110, 1); }
    }
    // Runs once the click is over, because these actions rebuild or close the row that was clicked.
    void later (std::function<void (PresetMenu&)> action) {
        juce::Component::SafePointer<PresetMenu> safe (this);
        juce::MessageManager::callAsync ([safe, action] { if (safe != nullptr) action (*safe); });
    }
    void open (bool asName, int x, int y) {
        naming = asName; sure = {}; rows.clear();
        view.setVisible (! naming); name.setVisible (naming); confirm.setVisible (naming);
        if (naming) {
            setBounds (x, y, 268, 56); name.setBounds (10, 26, 158, 19); confirm.setBounds (184, 26, 76, 18); confirm.setButtonText ("[save]");
            const auto c = presets.current(); name.setText (c.user ? c.name : juce::String(), false); name.ink (desk, "name");
            setVisible (true); name.listen (true); name.selectAll();
            return;
        }
        presets.refresh();
        auto add = [this] (const juce::String& text, bool heading) { auto* r = rows.add (new Row (*this)); r->text = text; r->heading = heading; list.addAndMakeVisible (r); return r; };
        auto item = [&] (const Presets::Item& i) {
            auto* r = add ((i == presets.current() ? "> " : "  ") + i.name, false);
            r->action = [this, i] { later ([i] (PresetMenu& m) { m.onLoad (i); }); };
            if (i.user) r->remove = [this, i] { later ([i] (PresetMenu& m) { m.onRemove (i); }); };
        };
        add ("factory", true); bool any = false;
        for (const auto& i : presets.items) if (! i.user) item (i);
        add ("yours", true);
        for (const auto& i : presets.items) if (i.user) { item (i); any = true; }
        if (! any) add ("  nothing saved yet", true);
        add ({}, true);
        add ("  save as new...", false)->action = [this, x, y] { later ([x, y] (PresetMenu& m) { m.open (true, x, y); }); };
        const int h = 19, total = rows.size() * h, visible = juce::jmin (total, 23 * h), w = 268;
        setBounds (x, y, w, visible + 12); view.setBounds (1, 6, w - 2, visible);
        list.setSize (w - 2 - (total > visible ? 6 : 0), total);
        for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * h, list.getWidth(), h);
        view.setViewPosition (0, 0); setVisible (true); repaint();
    }
    void submit() {
        const auto n = Presets::tidy (name.getText());
        if (n.isEmpty()) return;
        if (Presets::isFactory (n)) { desk.log ("that name belongs to a factory preset"); return; }
        if (presets.findUser (n) != nullptr && sure != n) { sure = n; confirm.setButtonText ("[replace?]"); return; }
        onSave (n);
    }
};

struct Terminal : juce::Component, Desk, private juce::Timer {
    Presets presets;
    juce::OwnedArray<Bar> bars, tabs;
    struct Effect { juce::String name; std::vector<juce::Component*> parts; std::vector<Bar*> knobs; std::vector<juce::RangedAudioParameter*> voices; };
    std::vector<Effect> effects; int openEffect = 0;
    juce::OwnedArray<TextButton> voiceButtons; juce::OwnedArray<juce::ParameterAttachment> links;
    TextButton previous { *this, "<", "Previous preset" }, preset { *this, "", "Presets" }, next { *this, ">", "Next preset" }, save { *this, "[save]", "Save preset" };
    TextButton colourBack { *this, "<", "Previous color" }, colourNext { *this, ">", "Next color" }, swatch { *this, "", "Pick any color" };
    TextButton random { *this, "[randomise]" }, undo { *this, "[undo]" }, kill { *this, "[kill tails]" }, route { *this, "", "Echo route" }, sync { *this, "", "Tempo sync" }, grid { *this, "", "Chaos grid" };
    juce::OwnedArray<TextButton> waveButtons;
    Rings rings { *this }; Guy guy { *this }; Bubble bubble { *this }; ModTag tag { *this };
    EnvelopeView volumeEnvelope { *this, 0, "volume envelope" }, modEnvelope { *this, 4, "mod envelope" };
    Input prompt; PresetMenu menu { *this, presets };
    struct Shade : juce::Component { std::function<void()> onClick; void mouseDown (const juce::MouseEvent&) override { onClick(); } } shade;

    struct Clicks : juce::MouseListener { Terminal& t; explicit Clicks (Terminal& o) : t (o) {} void mouseDown (const juce::MouseEvent& e) override { t.clickedOn (e.eventComponent); } } clicks { *this };
    struct Box { juce::Rectangle<int> area; juce::String title; };
    std::vector<Box> boxes;
    juce::String message, colourName;
    bool hushed = false; int frame = 0;
    juce::uint32 saidAt = 0, hideAt = 0, hintAt = 0, noteAt = 0, opened = 0, thoughtAt = 0;
    int seenNotes = 0, seenLasers = 0;  std::vector<juce::uint32> recentNotes;

    static const std::vector<std::pair<juce::String, juce::uint32>>& colours() {
        static const std::vector<std::pair<juce::String, juce::uint32>> c { { "bone", 0xffdcd8cf }, { "amber", 0xffffb347 }, { "green", 0xff4ee07d },
            { "ice", 0xff8fd0ff }, { "rose", 0xffff8fa8 }, { "violet", 0xffb9a2ff }, { "red", 0xffff5a4a } };
        return c;
    }
    static juce::uint32 now() { return juce::Time::getMillisecondCounter(); }

    explicit Terminal (Processor& p) : Desk (p), presets (p) {
        setSize (deskWidth, deskHeight); setOpaque (true); opened = noteAt = now();
        seenNotes = p.synth.shared.notes; seenLasers = p.lasers;
        auto place = [this] (juce::Component& c, int x, int y, int w, int h) { addAndMakeVisible (c); c.setBounds (x, y, w, h); };
        auto bar = [&] (const char* id, const char* label, Bar::Style s, int x, int y, int w, const juce::String& group = {}) {
            auto* b = bars.add (new Bar (*this, id, label, s, group)); place (*b, x, y, w, s == Bar::card ? 34 : s == Bar::big ? 24 : 19); return b;
        };
        // Header
        place (previous, 134, 11, 14, 20); place (preset, 152, 11, 200, 20); place (next, 358, 11, 14, 20); place (save, 380, 11, save.idealWidth(), 20);
        preset.framed = true; preset.invert = false; swatch.framed = true; swatch.invert = false;
        place (colourBack, 520, 11, 14, 20); place (colourNext, 594, 11, 14, 20); place (swatch, 618, 14, 20, 14);
        int x = deskWidth - 14;
        for (auto* b : { &kill, &undo, &random }) { x -= b->idealWidth(); place (*b, x, 11, b->idealWidth(), 20); x -= 10; }
        // Output
        boxes.push_back ({ { 14, 48, 972, 186 }, "output" });
        place (rings, 24, 56, 952, 170); place (guy, 900, 54, 75, 72); addChildComponent (bubble);
        // Sound: everything that shapes the raw note, with a wave for each voice
        boxes.push_back ({ { 14, 252, 312, 232 }, "sound" });
        bar ("cutoff", "cutoff", Bar::big, 24, 264, 290);
        for (int v = 0; v < 4; ++v) {
            const int left = 38 + v % 2 * 150, top = 300 + v / 2 * 22; const auto number = juce::String (v + 1);
            auto* back = waveButtons.add (new TextButton (*this, "<", "Previous wave for voice " + number));
            auto* name = waveButtons.add (new TextButton (*this, {}, "Wave for voice " + number));
            auto* forward = waveButtons.add (new TextButton (*this, ">", "Next wave for voice " + number));
            place (*back, left, top, 14, 20); place (*name, left + 16, top, 70, 20); place (*forward, left + 90, top, 14, 20);
            auto* l = links.add (new juce::ParameterAttachment (*p.state.getParameter ("wave" + number), [name] (float w) { name->setButtonText (waves::name[juce::jlimit (0, waves::count - 1, juce::roundToInt (w))]); name->repaint(); }));
            l->sendInitialUpdate();
            back->onClick = [this, v] { stepWave (v, -1); }; name->onClick = forward->onClick = [this, v] { stepWave (v, 1); };
        }
        bar ("pd", "bend", Bar::row, 24, 358, 290); bar ("snap", "snap", Bar::row, 24, 386, 290)->centred = true;
        bar ("material", "material", Bar::row, 24, 414, 290); bar ("smear", "smear", Bar::row, 24, 442, 290);
        // Envelopes
        boxes.push_back ({ { 338, 252, 318, 108 }, "volume envelope" }); place (volumeEnvelope, 348, 258, 298, 100);
        boxes.push_back ({ { 338, 376, 318, 108 }, "mod envelope" }); place (modEnvelope, 348, 382, 298, 100);
        place (tag, 560, 384, juce::roundToInt (10 * type::width()) + 4, 18);
        // Play: how the notes are performed
        boxes.push_back ({ { 668, 252, 318, 232 }, "play" });
        bar ("chaos", "chaos", Bar::big, 678, 264, 296); place (grid, 678 + juce::roundToInt (9.0f * type::width()) - 2, 290, 180, 18);
        bar ("vol", "volume", Bar::row, 678, 318, 296); auto* gap = bar ("strum", "strum", Bar::row, 678, 344, 296); bar ("glide", "glide", Bar::row, 678, 370, 296);
        bar ("spread", "spread", Bar::row, 678, 396, 296); bar ("drift", "drift", Bar::row, 678, 422, 296); bar ("speed", "speed", Bar::row, 678, 448, 296);
        // Effects: a row of tabs, and the open one's controls underneath. The first knob is the one on the tab.
        boxes.push_back ({ { 14, 502, 972, 146 }, "effects" });
        struct Knob { const char *id, *label; };
        auto effect = [&] (const char* title, int fx, std::initializer_list<Knob> knobs) {
            const int at = (int) effects.size(); Effect e; e.name = title;
            for (auto& k : knobs) { auto* b = bar (k.id, k.label, Bar::card, 31 + (int) e.knobs.size() * 190, 572, 164, title); e.knobs.push_back (b); e.parts.push_back (b); }
            for (int v = 0; v < 4; ++v) {
                auto* b = voiceButtons.add (new TextButton (*this, {}, juce::String (title) + " on voice " + juce::String (v + 1))); b->invert = false;
                place (*b, 114 + v * 40, 618, 28, 18); e.parts.push_back (b);
                auto* param = p.state.getParameter (ids::on (fx, v)); e.voices.push_back (param);
                auto* l = links.add (new juce::ParameterAttachment (*param, [b, v] (float on) { b->lit = on > 0.5f; b->setButtonText (on > 0.5f ? "[" + juce::String (v + 1) + "]" : juce::String (" - ")); b->repaint(); }));
                l->sendInitialUpdate();
                b->onClick = [this, l, param] { processor.remember(); l->setValueAsCompleteGesture (param->getValue() > 0.5f ? 0.0f : 1.0f); };
            }
            auto* t = tabs.add (new Bar (*this, knobs.begin()->id, title, Bar::tab)); t->name = e.knobs[0]->name; t->setTitle (juce::String (title) + ". Press to open, or set its " + knobs.begin()->label);
            place (*t, 22 + at * 137, 512, 132, 50);
            t->onClick = [this, at] { show (at); log (effects[(size_t) at].name + " open"); };
            t->running = [this, at] { return isRunning (effects[(size_t) at]); };
            effects.push_back (std::move (e));
        };
        effect ("drive", engine::driveFx, { { "drive", "amount" }, { "fold", "fold" } });
        effect ("crush", engine::crushFx, { { "bits", "bits" }, { "rate", "rate" } });
        effect ("chorus", engine::chorusFx, { { "chMix", "amount" }, { "chRate", "speed" }, { "chWidth", "width" } });
        effect ("flanger", engine::flangerFx, { { "flMix", "amount" }, { "flRate", "speed" }, { "flWidth", "width" } });
        effect ("grain", engine::grainFx, { { "gMix", "mix" }, { "gSize", "size" }, { "gScatter", "scatter" }, { "gPitch", "pitch" }, { "gSpray", "spray" } });
        effect ("echo", engine::echoFx, { { "dMix", "mix" }, { "dTime", "time" }, { "dFeed", "feedback" }, { "dCross", "cross" }, { "dSplit", "decouple" } });
        effect ("space", engine::spaceFx, { { "rMix", "mix" }, { "rSize", "size" }, { "shimmer", "shimmer" } });
        place (sync, 409, 618, 164, 18); place (route, 599, 618, 164, 18); effects[5].parts.push_back (&sync); effects[5].parts.push_back (&route);
        gap->readout = [this, gap] { return processor.rawSync->load() > 0.5f ? juce::String (strum::name[strum::fromKnob (gap->value())]) : gap->param->getCurrentValueAsText(); };
        auto* time = findBar ("echo time");
        time->readout = [this, time] { return processor.rawSync->load() > 0.5f ? juce::String (division::name[division::fromKnob (time->value())]) : time->param->getCurrentValueAsText(); };
        toggle (route, "route", [] (float v) { static const char* names[] = { "next", "across", "back" }; return "cross to: " + juce::String (names[juce::jlimit (0, 2, juce::roundToInt (v))]); }, 3);
        toggle (sync, "sync", [time, gap] (float v) { time->repaint(); gap->repaint(); return juce::String ("sync: ") + (v > 0.5f ? "on" : "off"); }, 2);
        toggle (grid, "grid", [] (float v) { static const char* names[] = { "off", "1/4", "1/8", "1/16", "1/32" }; return "grid: " + juce::String (names[juce::jlimit (0, 4, juce::roundToInt (v))]); }, 5);
        show ((int) p.state.state.getProperty ("effect", 2));
        // Prompt
        place (prompt, 120, 680, 860, 20); prompt.setTitle ("Command");
        prompt.onReturnKey = [this] { const auto t = prompt.getText().trim(); prompt.setText ({}, false); prompt.listen (false); command (t); };
        prompt.onEscapeKey = [this] { prompt.setText ({}, false); prompt.listen (false); };
        // Menu, above everything
        addChildComponent (shade); shade.setBounds (getLocalBounds()); addChildComponent (menu);
        shade.onClick = menu.onClose = [this] { closeMenu(); };
        menu.onLoad = [this] (const Presets::Item& i) { closeMenu(); load (i); };
        menu.onSave = [this] (const juce::String& n) { closeMenu(); saveAs (n); };
        menu.onRemove = [this] (const Presets::Item& i) {
            if (presets.remove (i)) { log ("moved " + i.name + " to the trash"); say ("delete", 0); } else log ("couldn't delete " + i.name);
            menu.open (false, preset.getX(), preset.getBottom() + 1); label();
        };
        preset.onClick = [this] { if (menu.isVisible()) closeMenu(); else openMenu (false); };
        save.onClick = [this] { const auto c = presets.current(); if (c.user) saveAs (c.name); else openMenu (true); };
        previous.onClick = [this] { step (-1); }; next.onClick = [this] { step (1); };
        random.onClick = [this] { processor.remember(); processor.randomise(); log ("randomised. volume and chaos untouched"); say ("random"); };
        undo.onClick = [this] { if (processor.undo()) { log ("undone"); say ("undo"); label(); } else log ("nothing to undo"); };
        kill.onClick = [this] { processor.killRequested = true; log ("silence"); say ("kill"); };
        colourBack.onClick = [this] { stepColour (-1); }; colourNext.onClick = [this] { stepColour (1); }; swatch.onClick = [this] { pickColour(); };
        guy.onClick = [this] {
            hushed = ! hushed; bubble.setVisible (false); setting ("hushed", hushed ? "1" : "0");
            log (hushed ? "guy: muted. click him again to unmute" : "guy: unmuted"); if (! hushed) say ("back", 0);
        };
        tag.find = [this] (juce::Point<int> at) -> Bar* { for (auto* list : { &bars, &tabs }) for (auto* b : *list) if (b->isVisible() && b->modParam != nullptr && b->getBounds().contains (at)) return b; return nullptr; };

        hushed = setting ("hushed") == "1";
        auto stored = processor.state.state["color"].toString(); if (stored.isEmpty()) stored = setting ("color");
        setColour (stored.isEmpty() ? juce::Colour (colours()[0].second) : juce::Colour::fromString (stored), false);
        log ("ready. play something"); label(); say ("hello", 0);
        addMouseListener (&clicks, true); startTimerHz (30);
    }

    ~Terminal() override { removeMouseListener (&clicks); }
    // Clicking anything else hands the keyboard back.
    void clickedOn (const juce::Component* c) {
        for (auto* input : { &prompt, &menu.name }) if (c != input && ! input->isParentOf (c)) input->listen (false);
    }

    void show (int which) {
        openEffect = juce::jlimit (0, (int) effects.size() - 1, which); processor.state.state.setProperty ("effect", openEffect, nullptr);
        for (int i = 0; i < (int) effects.size(); ++i) {
            for (auto* part : effects[(size_t) i].parts) part->setVisible (i == openEffect);
            tabs[i]->open = i == openEffect; tabs[i]->repaint();
        }
    }
    // Is it doing anything? Drive and crush have two halves that each work alone; the others need their mix up.
    bool isRunning (const Effect& e) const {
        bool heard = false; for (auto* v : e.voices) heard = heard || v->getValue() > 0.5f;
        const bool halves = e.name == "drive" || e.name == "crush";
        return heard && (! e.knobs[0]->isOff() || (halves && ! e.knobs[1]->isOff()));
    }

    void toggle (TextButton& b, const juce::String& id, std::function<juce::String (float)> text, int steps) {
        auto* param = processor.state.getParameter (id);
        auto* l = links.add (new juce::ParameterAttachment (*param, [&b, text] (float v) { b.setButtonText (text (v)); b.repaint(); }));
        l->sendInitialUpdate();
        b.onClick = [this, l, param, steps, id] {
            processor.remember();
            l->setValueAsCompleteGesture ((float) ((juce::roundToInt (param->convertFrom0to1 (param->getValue())) + 1) % steps));
            if (id == "sync" && param->getValue() > 0.5f) { log ("echo and stutters follow the host's tempo"); say ("sync"); }
        };
    }
    // Shift-click sets all four voices at once.
    void stepWave (int voice, int by) {
        const auto param = processor.state.getParameter ("wave" + juce::String (voice + 1));
        const int w = (juce::roundToInt (param->getValue() * (float) (waves::count - 1)) + by + waves::count) % waves::count;
        setWave (juce::ModifierKeys::currentModifiers.isShiftDown() ? -1 : voice, w);
    }
    void setWave (int voice, int w) {
        processor.remember();
        for (int v = 0; v < 4; ++v) if (voice < 0 || v == voice) processor.set ("wave" + juce::String (v + 1), (float) w / (float) (waves::count - 1));
        log (voice < 0 ? "all voices = " + juce::String (waves::name[w]) : "voice " + juce::String (voice + 1) + " = " + waves::name[w] + "   (shift-click for all four)");
        say (juce::Random::getSystemRandom().nextInt (4) == 0 ? juce::String ("wave") : "wave " + juce::String (waves::name[w]));
    }
    Bar* findBar (const juce::String& name) { for (auto* b : bars) if (b->name == name) return b; return nullptr; }

    // ---- settings shared by every copy of the plugin ----
    static juce::File settingsFile() { return Presets::folder().getChildFile ("settings.xml"); }
    static juce::String setting (const juce::String& key) { const auto x = juce::parseXML (settingsFile()); return x ? x->getStringAttribute (key) : juce::String(); }
    static void setting (const juce::String& key, const juce::String& value) {
        auto x = juce::parseXML (settingsFile()); if (x == nullptr) x = std::make_unique<juce::XmlElement> ("FourVoiceSettings");
        x->setAttribute (key, value); if (Presets::folder().createDirectory()) x->writeTo (settingsFile());
    }

    // ---- colour ----
    void setColour (juce::Colour c, bool keep) {
        ink = c.withAlpha (1.0f); colourName = "custom";
        for (const auto& [name, value] : colours()) if (juce::Colour (value) == ink) colourName = name;
        if (keep) { processor.state.state.setProperty ("color", ink.toString(), nullptr); setting ("color", ink.toString()); }
        prompt.ink (*this, "try: shimmer 80   chaos 70   color amber   help");
        menu.view.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, mid());
        repaint(); for (auto* c2 : getChildren()) c2->repaint();
    }
    void stepColour (int by) {
        const int n = (int) colours().size(); int at = by > 0 ? -1 : 0;
        for (int i = 0; i < n; ++i) if (colours()[(size_t) i].first == colourName) at = i;
        const auto& c = colours()[(size_t) ((at + by + n) % n)];
        setColour (juce::Colour (c.second), true); log ("color = " + c.first); say ("color");
    }
    struct Picker : juce::ColourSelector, juce::ChangeListener {
        juce::Component::SafePointer<Terminal> desk;
        explicit Picker (Terminal& t) : juce::ColourSelector (showSliders | showColourspace | editableColour), desk (&t) { setCurrentColour (t.ink); setSize (240, 260); addChangeListener (this); }
        ~Picker() override { removeChangeListener (this); }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { if (desk && getCurrentColour() != desk->ink) desk->setColour (getCurrentColour(), true); }
    };
    void pickColour() {
        if (auto* top = getParentComponent()) juce::CallOutBox::launchAsynchronously (std::make_unique<Picker> (*this), top->getLocalArea (this, swatch.getBounds()), top);
    }

    // ---- presets ----
    void label() {
        const auto t = (presets.current().name + (presets.changed() ? " *" : "")).paddedRight (' ', 22) + "v";
        if (preset.getButtonText() != t) preset.setButtonText (t);
    }
    void openMenu (bool naming) { shade.setVisible (true); menu.open (naming, preset.getX(), preset.getBottom() + 1); }
    void closeMenu() { menu.name.listen (false); menu.setVisible (false); shade.setVisible (false); }
    void load (const Presets::Item& i) {
        processor.remember();
        if (presets.load (i)) { log ("loaded " + i.name); say ("preset"); } else { processor.history.pop_back(); log ("couldn't read " + i.name); }
        label();
    }
    void step (int by) {
        presets.refresh(); const int n = (int) presets.items.size(), at = presets.indexOfCurrent();
        load (presets.items[(size_t) (((at < 0 ? (by > 0 ? -1 : 0) : at) + by + n) % n)]);
    }
    void saveAs (const juce::String& n) {
        const bool replacing = presets.findUser (n) != nullptr;
        if (presets.save (n)) { log ((replacing ? "replaced " : "saved ") + n); say ("save", 0); } else log ("couldn't save " + n + ". check the folder's permissions");
        label();
    }

    // ---- the guy ----
    void log (const juce::String& t) override { if (message != t) { message = t; repaint (0, 658, getWidth(), 20); } }
    bool say (const juce::String& about, int quietFor = 1200) override {
        const auto t = now();
        if (hushed || quips::all().count (about) == 0 || (saidAt != 0 && t - saidAt < (juce::uint32) quietFor)) return false;
        const auto line = quips::next (about);
        saidAt = t; hideAt = t + 1800 + (juce::uint32) line.length() * 55;
        bubble.show (line, 900, 56); return true;
    }
    // Until Shift-drag has been used, he brings it up now and then.
    bool hint() override {
        const auto t = now();
        if (modUsed || hushed || (hintAt != 0 && t - hintAt < 75000) || ! say ("hint", 2500)) return false;
        hintAt = t; return true;
    }
    void comment (const juce::String& id, float v) override {
        struct Rule { const char* id; bool above; float limit; const char* about; };
        static const Rule rules[] = { { "cutoff", false, 0.35f, "dark" }, { "cutoff", true, 0.88f, "bright" }, { "chaos", true, 0.5f, "chaos" }, { "chaos", false, 0.05f, "calm" },
            { "vol", false, 0.2f, "quiet" }, { "vol", true, 0.95f, "loud" }, { "pd", true, 0.5f, "bend" }, { "glide", true, 0.3f, "glide" },
            { "spread", true, 0.85f, "spread" }, { "spread", false, 0.1f, "mono" }, { "drift", true, 0.4f, "drift" }, { "drive", true, 0.3f, "drive" }, { "fold", true, 0.3f, "fold" },
            { "bits", true, 0.3f, "bits" }, { "rate", true, 0.3f, "rate" }, { "chMix", true, 0.3f, "chorus" }, { "flMix", true, 0.3f, "flanger" }, { "gMix", true, 0.3f, "grain" },
            { "dMix", true, 0.25f, "echo" }, { "dFeed", true, 0.8f, "feedback" }, { "rMix", true, 0.45f, "space" }, { "shimmer", true, 0.3f, "shimmer" },
            { "snap", true, 0.65f, "snap" }, { "snap", false, 0.35f, "snap" }, { "material", true, 0.1f, "material" }, { "smear", true, 0.3f, "smear" }, { "strum", true, 0.2f, "strum" }, { "dSplit", true, 0.3f, "decouple" } };
        for (const auto& r : rules) if (id == r.id && (r.above ? v > r.limit : v < r.limit)) { say (r.about); return; }
    }
    // Now and then something just occurs to him: about once a minute while you play, rarely while he's asleep.
    void wonder (juce::uint32 t, bool asleep) {
        auto& rng = juce::Random::getSystemRandom();
        if (thoughtAt == 0) thoughtAt = t + 30000 + (juce::uint32) rng.nextInt (30000);
        if ((juce::int32) (t - thoughtAt) < 0) return;
        if (! say (asleep ? "dream" : "thought", 9000)) { thoughtAt = t + 5000; return; }
        thoughtAt = t + (asleep ? 150000 : 45000) + (juce::uint32) rng.nextInt (asleep ? 150000 : 50000);
    }
    void listen() {
        const auto t = now(); auto& shared = processor.synth.shared;
        const int notes = shared.notes.load(), held = processor.held.load(), note = shared.lastNote.load();
        if (notes != seenNotes) {
            for (int i = 0; i < juce::jmin (12, notes - seenNotes); ++i) recentNotes.push_back (t);
            recentNotes.erase (std::remove_if (recentNotes.begin(), recentNotes.end(), [t] (auto n) { return t - n > 1500; }), recentNotes.end());
            const bool slept = t - noteAt > 7000 && seenNotes > 0;
            seenNotes = notes; noteAt = t;
            if (slept) say ("wake", 0);
            else if (held >= 3) say ("chord", 9000);
            else if (recentNotes.size() > 11) say ("fast", 9000);
            else if (note <= 40) say ("low", 14000);
            else if (note >= 88) say ("high", 14000);
        }
        if (const int l = processor.lasers.load(); l != seenLasers) { if (l > seenLasers) say ("laser", 5000); seenLasers = l; }
        if (bubble.isVisible() && (juce::int32) (t - hideAt) > 0) bubble.setVisible (false);
        wonder (t, t - noteAt > 7000 && rings.loudness < 0.01f);
        if (drags > 0 && t - noteAt < 7000 && (hintAt == 0 ? t - opened > 120000 : t - hintAt > 120000)) hint();
    }
    void timerCallback() override {
        listen(); rings.update();
        // With no keys down he looks straight ahead again. A very short note still gets its glance.
        const bool playing = processor.held.load() > 0 || now() - noteAt < 250;
        guy.update (seenNotes > 0 && now() - noteAt < 80, playing ? processor.synth.shared.lastVoice.load() : -1, now() - noteAt > 7000 && rings.loudness < 0.01f);
        float volume = 0, mod = 0;
        for (int v = 0; v < 4; ++v) { volume = juce::jmax (volume, processor.voice (v).envLevel.load()); mod = juce::jmax (mod, processor.voice (v).modLevel.load()); }
        for (auto [view, level] : { std::pair<EnvelopeView*, float> { &volumeEnvelope, volume }, { &modEnvelope, mod } })
            if (std::abs (view->level - level) > 0.005f) { view->level = level; view->repaint (0, 0, 6, view->getHeight()); }
        if (frame++ % 3 == 0) {
            for (auto* t : tabs) if (const bool on = t->running(); on != t->wasRunning) { t->wasRunning = on; t->repaint(); }
            label();
        }
    }

    // ---- prompt ----
    void command (const juce::String& typed) {
        const auto t = typed.toLowerCase();
        if (t.isEmpty()) return;
        if (t.startsWith ("rand")) return random.onClick();
        if (t == "undo") return undo.onClick();
        if (t.startsWith ("kill")) return kill.onClick();
        if (t == "save") return save.onClick();
        if (t == "help") return log ("a control and a number (echo mix 40, cutoff mod 30), wave <name>, wave 2 <name>, grid 1/16, color <name or #hex>, save <name>, load <name>, sync, randomise, undo, kill");
        if (t == "sync") return sync.onClick();
        if (t.startsWith ("wave ")) {   // "wave bowed" for every voice, "wave 2 glass" for one
            auto w = juce::StringArray::fromTokens (t.substring (5), " ", ""); w.removeEmptyStrings();
            const int voice = w.size() == 2 && w[0].length() == 1 && w[0][0] >= '1' && w[0][0] <= '4' ? w[0].getIntValue() - 1 : -1;
            juce::StringArray names; for (auto* n : waves::name) names.add (n);
            const int found = w.size() == 1 || voice >= 0 ? names.indexOf (w[w.size() - 1]) : -1;
            if (found < 0) return log ("waves: " + names.joinIntoString (", "));
            return setWave (voice, found);
        }
        if (t.startsWith ("grid ")) {
            const int n = juce::StringArray { "off", "1/4", "1/8", "1/16", "1/32" }.indexOf (t.substring (5).trim());
            if (n < 0) return log ("grid can be off, 1/4, 1/8, 1/16 or 1/32");
            processor.remember(); processor.set ("grid", (float) n / 4.0f); return log ("chaos " + grid.getButtonText());
        }
        if (t.startsWith ("save ")) {
            const auto n = Presets::tidy (typed.substring (5));
            if (n.isEmpty()) return log ("save needs a name");
            if (Presets::isFactory (n)) return log ("that name belongs to a factory preset");
            if (presets.findUser (n) != nullptr) return log ("you already have \"" + n + "\". use the [save] button to replace it");
            return saveAs (n);
        }
        if (t.startsWith ("load ")) {
            presets.refresh(); const auto q = t.substring (5).trim(); const Presets::Item* best = nullptr; int score = 0;
            for (const auto& i : presets.items) {   // exact, then starts with, then contains; yours before factory
                const auto n = i.name.toLowerCase(); const int s = (n == q ? 6 : n.startsWith (q) ? 4 : n.contains (q) ? 2 : 0);
                if (s > 0 && s + (i.user ? 1 : 0) > score) { score = s + (i.user ? 1 : 0); best = &i; }
            }
            if (best == nullptr) return log ("no preset called \"" + q + "\"");
            return load (Presets::Item (*best));
        }
        if (t.startsWith ("color ") || t.startsWith ("colour ")) {
            const auto c = t.fromFirstOccurrenceOf (" ", false, false).trim();
            for (const auto& [name, value] : colours()) if (c == name) { setColour (juce::Colour (value), true); log ("color = " + name); say ("color"); return; }
            if (c.length() == 7 && c[0] == '#' && c.substring (1).containsOnly ("0123456789abcdef")) { setColour (juce::Colour::fromString ("ff" + c.substring (1)), true); return log ("color = " + c); }
            juce::StringArray names; for (const auto& n : colours()) names.add (n.first);
            return log ("colors: " + names.joinIntoString (", ") + ", or a hex like #ff00aa");
        }
        const auto number = t.fromLastOccurrenceOf (" ", false, false); auto name = t.upToLastOccurrenceOf (" ", false, false).trim();
        if (name.isEmpty() || ! number.containsOnly ("-.0123456789") || ! number.containsAnyOf ("0123456789")) return log ("unknown command \"" + t + "\". try help");
        const float x = number.getFloatValue();
        // Envelopes: times in milliseconds, sustain in percent.
        static const char* stages[] = { "attack", "decay", "sustain", "release" };
        for (int e = 0; e < 8; ++e) if (name == (e < 4 ? "" : "mod ") + juce::String (stages[e % 4])) {
            auto* p = processor.state.getParameter (ids::env[e]); processor.remember();
            processor.set (ids::env[e], p->convertTo0to1 (p->getNormalisableRange().getRange().clipValue (e % 4 == 2 ? x / 100 : x / 1000)));
            return log (name + " = " + p->getCurrentValueAsText());
        }
        const bool toMod = name.endsWith (" mod"); if (toMod) name = name.dropLastCharacters (4).trim();
        std::vector<Bar*> found;
        if (auto* exact = findBar (name)) found = { exact };
        if (found.empty()) if (auto* main = findBar (name + " amount")) found = { main };
        if (found.empty()) for (auto* b : bars) if (b->label == name) found.push_back (b);
        if (found.empty()) return log ("no control called \"" + name + "\"");
        if (found.size() > 1) { juce::StringArray names; for (auto* b : found) names.add (b->name); return log ("which one? " + names.joinIntoString (", ")); }
        auto* b = found.front(); processor.remember();
        for (size_t i = 0; i < effects.size(); ++i) for (auto* k : effects[i].knobs) if (k == b) show ((int) i);    // so you see it move
        if (toMod) {
            if (b->modParam == nullptr) return log (b->name + " can't be modulated");
            processor.set (b->modParam->getParameterID(), 0.5f + x / 200); modUsed = true; say ("mod"); return log (b->name + " mod = " + Bar::percent (b->mod()));
        }
        const auto id = b->param->getParameterID();
        processor.set (id, id == "cutoff" ? b->param->convertTo0to1 (juce::jlimit (100.0f, 10000.0f, x)) : id == "dTime" ? b->param->convertTo0to1 (juce::jlimit (0.02f, 1.5f, x / 1000))
                           : id == "gPitch" ? (x + 12) / 24 : id == "snap" ? 0.5f + x / 200 : x / 100);
        log (b->name + " = " + b->text()); comment (id, b->value());
    }

    void paint (juce::Graphics& g) override {
        g.fillAll (paper);
        g.setColour (ink); type::draw (g, "four voice v07", 14, 11, 20); type::draw (g, "color", 474, 11, 20); type::draw (g, colourName, 540, 11, 20);
        g.fillRect (swatch.getBounds().reduced (3));
        for (const auto& b : boxes) {
            g.setColour (low()); g.drawRect (b.area);
            const float w = (float) b.title.length() * type::width();
            g.setColour (paper); g.fillRect ((float) b.area.getX() + 8, (float) b.area.getY() - 1, w + 12, 3.0f);
            g.setColour (ink); type::draw (g, b.title, (float) b.area.getX() + 14, (float) b.area.getY() - 9);
        }
        g.setColour (low()); g.fillRect (15, 561, 970, 1);
        g.setColour (mid()); type::draw (g, "on voices", 31, 618);
        for (int v = 0; v < 4; ++v) type::draw (g, juce::String (v + 1), (float) (24 + v % 2 * 150), (float) (300 + v / 2 * 22), 20);
        type::draw (g, "> " + message, 14, 658);
        g.setColour (ink); type::draw (g, "four-voice$", 14, 680, 20);
    }
};

struct Look : juce::LookAndFeel_V4 {
    Desk* desk = nullptr;
    void drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool) override {
        Dots dots; for (int i = 1; i < 4; ++i) for (int j = 0; j < i; ++j) dots.line ((float) (w - 4 * j - 3), (float) (h - 4 * (i - j) + 1), (float) (w - 4 * j - 3), (float) (h - 4 * (i - j) + 1), 1);
        if (desk != nullptr) dots.fill (g, over ? desk->ink : desk->mid());
    }
};

struct Editor : juce::AudioProcessorEditor {
    Processor& processor; Look look; Terminal terminal;
    explicit Editor (Processor& p) : juce::AudioProcessorEditor (p), processor (p), terminal (p) {
        look.desk = &terminal; setLookAndFeel (&look); addAndMakeVisible (terminal);
        setResizable (true, true);
        getConstrainer()->setFixedAspectRatio ((double) deskWidth / deskHeight);
        setResizeLimits (700, 700 * deskHeight / deskWidth, 2000, 2000 * deskHeight / deskWidth);
        const int w = juce::jlimit (700, 2000, (int) p.state.state.getProperty ("width", firstWidth()));
        setSize (w, juce::roundToInt ((double) w * deskHeight / deskWidth));
    }
    ~Editor() override { setLookAndFeel (nullptr); }
    // Full size, unless that would be too tall for the screen.
    static int firstWidth() {
        const auto* screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        return screen == nullptr ? deskWidth : juce::jmin (deskWidth, juce::roundToInt ((double) screen->userArea.getHeight() * 0.85 * deskWidth / deskHeight));
    }
    void paint (juce::Graphics& g) override { g.fillAll (paper); }
    void resized() override {
        terminal.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) deskWidth));
        processor.state.state.setProperty ("width", getWidth(), nullptr);
    }
};
