// The Four Voice window: a one-colour terminal. Bars instead of knobs, a lock on every section, four rings for the four voices,
// one effect open at a time, a prompt at the bottom, and a little guy in the corner who reacts to what you play.
#pragma once
#include "Quips.h"

constexpr int deskWidth = 1000, deskHeight = 730;
static const juce::Colour paper (0xff050505);

// Has the computer been asked to keep still?
#if JUCE_MAC
 #include <objc/message.h>
 #include <objc/runtime.h>
 inline bool reduceMotion() {
     auto* workspace = ((id (*) (id, SEL)) objc_msgSend) ((id) objc_getClass ("NSWorkspace"), sel_registerName ("sharedWorkspace"));
     return workspace != nullptr && ((BOOL (*) (id, SEL)) objc_msgSend) (workspace, sel_registerName ("accessibilityDisplayShouldReduceMotion"));
 }
#elif JUCE_WINDOWS
 extern "C" __declspec (dllimport) int __stdcall SystemParametersInfoW (unsigned int, unsigned int, void*, unsigned int);
 inline bool reduceMotion() { int moves = 1; SystemParametersInfoW (0x1042, 0, &moves, 0); return moves == 0; }
#else
 inline bool reduceMotion() { return false; }
#endif

struct Bar;
// Every part of the window talks to the others through this.
struct Desk {
    enum Shade { full, half, faint, line };    // the one colour at four strengths: text, values, things that are off, outlines
    Processor& processor;
    juce::Colour ink { 0xffdcd8cf };
    bool modUsed = false;    // has Shift-drag been used since the window opened?
    int modPage = 0;         // 0 the mod envelope, 1 the LFO
    int drags = 0;
    explicit Desk (Processor& p) : processor (p) {}
    virtual ~Desk() = default;
    static float strength (Shade s) { return s == full ? 1.0f : s == half ? 0.62f : s == faint ? 0.46f : 0.24f; }
    juce::Colour colour (Shade s) const { return paper.interpolatedWith (ink, strength (s)); }
    void use (juce::Graphics& g, Shade s, float alpha = 1.0f) const { g.setColour (colour (s).withMultipliedAlpha (alpha)); }
    juce::String whose (int section) const { return section < 0 || processor.isLocked (section) ? juce::String() : "voice " + juce::String (processor.page[section] + 1) + " "; }
    const char* modName() const { return modPage == 0 ? "envelope" : "lfo"; }
    virtual void log (const juce::String&) = 0;
    virtual bool say (const juce::String& about, int quietFor = 1200) = 0;
    virtual bool hint() = 0;
    virtual void comment (const juce::String& param, float position) = 0;
    virtual void touched (const Bar&) = 0;     // a bar was dragged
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
        if (! g.clipRegionIntersects (juce::Rectangle<float> (x, y, (float) text.length() * size * 0.62f + 4, h).getSmallestIntegerContainer())) return;    // text is slow to draw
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
    void fill (juce::Graphics& g) { g.fillRectList (list); list.clear(); }    // in the colour already chosen
};

struct TextButton : juce::Button {
    Desk& desk;
    bool framed = false, invert = true, chosen = false; Desk::Shade shade = Desk::full;
    std::function<bool()> all;     // true when this moves every voice although its section is unlocked, which a small "all" says
    TextButton (Desk& d, const juce::String& text, const juce::String& description = {}) : juce::Button (text), desk (d) {
        setButtonText (text); setTitle (description.isEmpty() ? text : description);
        setMouseCursor (juce::MouseCursor::PointingHandCursor); setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false);
    }
    void shadeIs (Desk::Shade s) { if (s != shade) { shade = s; repaint(); } }
    int idealWidth() const { return juce::roundToInt ((float) getButtonText().length() * type::width()) + 4; }
    void paintButton (juce::Graphics& g, bool over, bool) override {
        const auto r = getLocalBounds().toFloat(); const float w = (float) getButtonText().length() * type::width();
        const bool flip = (over && invert) || chosen;
        if (flip) { desk.use (g, Desk::full); g.fillRect (framed || chosen ? r : r.withWidth (juce::jmin (r.getWidth(), w + 4))); }
        if (framed) { desk.use (g, over ? Desk::full : Desk::line); g.drawRect (r, 1.0f); }
        if (flip) g.setColour (paper); else desk.use (g, over ? Desk::full : shade);
        type::draw (g, getButtonText(), framed ? 7.0f : chosen || r.getWidth() < 15 ? (r.getWidth() - w) * 0.5f : 2.0f, 0, r.getHeight());
        if (all && all()) { desk.use (g, Desk::half); type::draw (g, "all", w + 4, 1, r.getHeight(), 9); }
    }
};

// The padlock in the corner of a section.
struct LockButton : TextButton {
    const int section;
    LockButton (Desk& d, int s) : TextButton (d, {}, "Lock"), section (s) {}
    void paintButton (juce::Graphics& g, bool over, bool) override {
        static const char* shut[] = { "..###..", ".#...#.", ".#...#.", "#######", "###.###", "###.###", "#######" };
        static const char* open[] = { "..###..", ".#...#.", ".#.....", "#######", "#.....#", "#.....#", "#######" };
        if (over) { desk.use (g, Desk::full); g.fillAll(); g.setColour (paper); } else desk.use (g, Desk::full);
        const auto* rows = desk.processor.isLocked (section) ? shut : open; juce::RectangleList<float> dots;
        for (int y = 0; y < 7; ++y) for (int x = 0; x < 7; ++x) if (rows[y][x] == '#') dots.addWithoutMerging ({ 3.0f + 2.0f * (float) x, 2.0f + 2.0f * (float) y, 2.0f, 2.0f });
        g.fillRectList (dots);
    }
};

// The square beside an effect's name. Click it to switch the effect on or off.
struct Lamp : TextButton {
    std::function<bool()> running; bool wasRunning = false;
    Lamp (Desk& d, const juce::String& name) : TextButton (d, {}, name + " on or off") { setClickingTogglesState (false); }
    void paintButton (juce::Graphics& g, bool, bool) override {
        const juce::Rectangle<float> r (7, 9, 7, 7);
        if (running()) { desk.use (g, Desk::full); g.fillRect (r); } else { desk.use (g, Desk::faint); g.drawRect (r, 1.0f); }
    }
};

// A parameter drawn as ####----. Drag to set it. Hold Shift at any point in a drag to set its mod amount instead: the envelope's
// or the LFO's, whichever page is showing. While a section is locked a bar sets all four voices, and otherwise the chosen one.
// A tab is an effect's main control: dragging sets it like any other bar, and clicking opens the rest of the effect.
struct Bar : juce::Component, juce::SettableTooltipClient {
    enum Style { big, large, card, tab };
    Desk& desk; const Style style; const juce::String id, label; juce::String name; const int section;
    juce::RangedAudioParameter *param = nullptr, *modParam = nullptr;
    std::unique_ptr<juce::ParameterAttachment> link, modLink;
    std::function<juce::String()> readout;
    std::function<void()> onClick; std::function<bool()> running;    // tabs only
    std::function<bool()> needed;                                    // dims a bar that has nothing to act on
    int count = 14;
    bool centred = false;    // off in the middle, like snap
    bool open = false, pressed = false, wasRunning = false, wasNeeded = true;
    bool dropping = false, dragging = false, modding = false, usedMod = false;
    float startX = 0, lastX = 0, startValue = 0;

    Bar (Desk& d, const juce::String& i, const juce::String& shown, Style s, const juce::String& group = {})
        : desk (d), style (s), id (i), label (shown), name (group.isEmpty() ? shown.trim() : group + " " + shown), section (d.processor.sectionOf (i)) {
        setTitle (name); setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        setMouseClickGrabsKeyboardFocus (false); count = s == card ? 20 : s == tab ? 13 : 14; aim();
    }
    // Points the bar at the right voice and mod page. Cheap when nothing changed.
    void aim() {
        if (dragging) return;
        auto& state = desk.processor.state;
        auto* p = state.getParameter (desk.processor.shown (id)); auto* m = state.getParameter (desk.processor.shown (id + (desk.modPage == 0 ? "Mod" : "Lfo")));
        if (p != param) { param = p; link = std::make_unique<juce::ParameterAttachment> (*p, [this] (float) { repaint(); }); repaint(); }
        if (m != modParam) { modParam = m; modLink = m == nullptr ? nullptr : std::make_unique<juce::ParameterAttachment> (*m, [this] (float) { repaint(); }); repaint(); }
    }
    bool canMod() const { return modParam != nullptr; }
    float value() const { return param->getValue(); }
    float mod() const { return modParam != nullptr ? modParam->getValue() * 2.0f - 1.0f : 0.0f; }
    bool isModded() const {    // by either of them
        for (auto* kind : { "Mod", "Lfo" }) if (auto* p = desk.processor.state.getParameter (desk.processor.shown (id + kind))) if (std::abs (p->getValue() - 0.5f) > 0.002f) return true;
        return false;
    }
    juce::String text() const { return readout ? readout() : param->getCurrentValueAsText(); }
    // At zero most controls do nothing, so they dim and say "off". A speed or a size of zero still means something.
    bool isOff() const {
        static const juce::StringArray never { "speed", "chRate", "flRate", "gSize", "rSize", "dTime", "wave" };
        if (needed && ! needed()) return true;
        const auto t = text();
        return (t == "off" || (t == "0%" && ! never.contains (id))) && ! isModded();
    }
    juce::String shown() const { const auto t = text(); return t == "0%" && isOff() && id != "speed" ? juce::String ("off") : t; }
    juce::String whose() const { return desk.whose (section); }
    static juce::String percent (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }

    void paint (juce::Graphics& g) override {
        const float size = style == big || style == large ? 18.0f : 13.0f, cw = type::width (size);
        const float h = style == card || style == tab ? 17.0f : (float) getHeight();
        const bool dull = style == tab ? ! running() : isOff();
        if (style == tab) {
            const auto r = getLocalBounds().toFloat();
            if (open) { g.setColour (paper); g.fillRect (r); desk.use (g, Desk::line); g.drawRect (r.withTrimmedBottom (-2.0f), 1.0f); }
            else if (isMouseOver()) { desk.use (g, Desk::line); g.drawRect (r.withTrimmedBottom (3.0f), 1.0f); }
            if (dropping) { desk.use (g, Desk::full); g.drawRect (r.withTrimmedBottom (3.0f), 1.0f); }
            desk.use (g, dull ? Desk::faint : Desk::full); type::draw (g, label, 19, 4, h);
            desk.use (g, dull ? Desk::faint : Desk::half); type::right (g, dull ? "off" : value() < 0.005f ? "on" : percent (value()), (float) getWidth() - 6, 4, h);
        } else {
            if (dropping || isMouseOver()) {
                desk.use (g, Desk::full); g.fillRect (0.0f, (h - 17.0f) * 0.5f, (float) label.length() * type::width() + 1, 17.0f); g.setColour (paper);
            } else desk.use (g, dull ? Desk::faint : style == card ? Desk::half : Desk::full);
            type::draw (g, label, 0, 0, h);
            desk.use (g, dull ? Desk::faint : Desk::half); type::right (g, shown(), (float) getWidth(), 0, h);
            if (section < 0 && ! desk.processor.isLocked (sec::play)) { desk.use (g, Desk::half); type::draw (g, "all", (float) label.length() * type::width() + 3, 1, h, 9); }
        }
        const int n = count;
        const float x = style == card ? 0.0f : style == tab ? 7.0f : 70.0f, y = style == card ? 16.0f : style == tab ? 23.0f : 0.0f;
        const int a = juce::roundToInt (value() * (float) n), m = juce::roundToInt (juce::jlimit (0.0f, 1.0f, value() + mod()) * (float) n);
        const bool modded = std::abs (mod()) > 0.004f;
        juce::String on, off, moved;
        for (int i = 0; i < n; ++i) {
            const bool inMod = modded && i >= juce::jmin (a, m) && i < juce::jmax (a, m);
            const bool filled = centred ? i >= juce::jmin (a, n / 2) && i < juce::jmax (a, n / 2) : i < a;
            on << (! inMod && filled ? "#" : " "); off << (! inMod && ! filled ? "-" : " "); moved << (inMod ? "=" : " ");
        }
        auto part = [&] (const juce::String& s, Desk::Shade shade) {
            desk.use (g, shade); g.setFont (type::font (size));
            for (int i = 0; i < n; ++i) if (s[i] != ' ')
                g.drawText (s.substring (i, i + 1), juce::Rectangle<float> (x + (float) i * cw, y, cw + 2, h), juce::Justification::centredLeft, false);
        };
        part (off, Desk::line); part (on, dull ? Desk::faint : Desk::full); part (moved, Desk::half);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    void grab (float x, bool mods) {
        modding = mods; usedMod = usedMod || mods;
        startX = lastX = x; startValue = mods ? mod() : value();
    }
    bool wantsMod (const juce::MouseEvent& e) const { return e.mods.isShiftDown() && canMod(); }
    void begin (float x, bool mods) {
        desk.processor.remember();
        dragging = true; usedMod = false;
        link->beginGesture(); if (modLink) modLink->beginGesture();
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
        if (e.mods.isShiftDown() && ! canMod()) { desk.log (name + " can't be modulated"); return; }
        const float v = startValue + (lastX - startX) / 170.0f;
        if (modding) {
            if (lastX != startX) desk.modUsed = true;
            modLink->setValueAsPartOfGesture (juce::jlimit (-1.0f, 1.0f, v));
            desk.log (whose() + name + " " + desk.modName() + " amount = " + percent (mod()));
        } else {
            link->setValueAsPartOfGesture (param->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, v)));
            desk.touched (*this); desk.log (whose() + name + " = " + text());
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override {
        const bool clicked = pressed && ! dragging; pressed = false;
        if (clicked && onClick) onClick();
        if (! dragging) return;
        dragging = false;
        link->endGesture(); if (modLink) modLink->endGesture();
        const bool modded = std::abs (mod()) > 0.004f;
        desk.log (whose() + name + " = " + text() + (modded ? juce::String ("   ") + desk.modName() + " " + percent (mod()) : juce::String()));
        if (usedMod) { if (modded) desk.say ("mod"); return; }
        ++desk.drags;
        if (desk.drags < 3 || ! desk.hint()) desk.comment (id, value());
    }
    void mouseDoubleClick (const juce::MouseEvent&) override {
        if (style == tab) return;
        desk.processor.remember(); link->setValueAsCompleteGesture (param->convertFrom0to1 (param->getDefaultValue()));
        if (modLink) modLink->setValueAsCompleteGesture (0.0f);
    }
    void dropMod() {
        desk.processor.remember();
        if (std::abs (mod()) < 0.004f) modLink->setValueAsCompleteGesture (value() > 0.7f ? -0.5f : 0.5f);
        desk.log (juce::String (desk.modPage == 0 ? "the mod envelope" : "the lfo") + " now moves " + whose() + name); desk.say ("mod");
    }

    struct Accessible : juce::AccessibilityValueInterface {
        Bar& bar; explicit Accessible (Bar& b) : bar (b) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return bar.value(); }
        juce::String getCurrentValueAsString() const override { return bar.text(); }
        void setValue (double v) override { bar.link->setValueAsCompleteGesture (bar.param->convertFrom0to1 ((float) v)); }
        void setValueAsString (const juce::String& s) override { bar.link->setValueAsCompleteGesture (s.getFloatValue() * (s.containsChar (0x25) ? 0.01f : 1.0f)); }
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
    Desk& desk; const int first, section; const juce::String title;
    juce::RangedAudioParameter* params[4] {}; std::unique_ptr<juce::ParameterAttachment> links[4];
    int dragging = -1, hover = -1; float level = 0;
    static constexpr float x0 = 8, y0 = 11, y1 = 70;

    EnvelopeView (Desk& d, int firstParam, const juce::String& t) : desk (d), first (firstParam), section (firstParam == 0 ? (int) sec::volume : (int) sec::mod), title (t) {
        setTitle (title); setMouseClickGrabsKeyboardFocus (false); aim();
    }
    void aim() {
        if (dragging >= 0) return;
        for (int i = 0; i < 4; ++i) if (auto* p = desk.processor.state.getParameter (desk.processor.shown (ids::env[first + i])); p != params[i]) {
            params[i] = p; links[i] = std::make_unique<juce::ParameterAttachment> (*p, [this] (float) { repaint(); }); repaint();
        }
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
        dots.line (x0, y1, x0 + span(), y1, 6); desk.use (g, Desk::line); dots.fill (g);
        if (level > 0.01f) { dots.line (2, y1, 2, y1 - level * (y1 - y0), 3); desk.use (g, Desk::half); dots.fill (g); }
        const auto p = point (0), q = point (1), r = point (2); const float hold = q.x + span() * 0.12f;
        dots.line (x0, y1, p.x, p.y, 3); dots.line (p.x, p.y, q.x, q.y, 3); dots.line (q.x, q.y, hold, q.y, 3); dots.line (hold, q.y, r.x, r.y, 3);
        desk.use (g, Desk::full); dots.fill (g);
        for (int i = 0; i < 3; ++i) {
            const float s = i == dragging || i == hover ? 11.0f : 8.0f;
            const auto box = juce::Rectangle<float> (s, s).withCentre (point (i));
            desk.use (g, Desk::full); g.fillRect (box);
            if (i != dragging) { g.setColour (paper); g.fillRect (box.reduced (2)); }
        }
        desk.use (g, Desk::half); type::draw (g, text(), 0, (float) getHeight() - 18);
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
        for (auto& l : links) l->beginGesture();
    }
    void put (int i, float position) { links[i]->setValueAsPartOfGesture (params[i]->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, position))); }
    void mouseDrag (const juce::MouseEvent& e) override {
        if (dragging == 0) put (0, (e.position.x - x0) / segment());
        if (dragging == 1) { put (1, (e.position.x - point (0).x) / segment()); put (2, (y1 - e.position.y) / (y1 - y0)); }
        if (dragging == 2) put (3, (e.position.x - point (1).x - span() * 0.12f) / segment());
        if (dragging >= 0) { desk.log (desk.whose (section) + title + "   " + text()); repaint(); }
    }
    void mouseUp (const juce::MouseEvent&) override {
        if (dragging < 0) return;
        for (auto& l : links) l->endGesture();
        dragging = -1; repaint();
        if (first == 0) { if (v (0) > 0.3f) desk.say ("attack"); else if (v (3) > 0.55f) desk.say ("pad"); else if (v (2) < 0.15f) desk.say ("pluck"); }
    }
    void mouseDoubleClick (const juce::MouseEvent&) override {
        desk.processor.remember();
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
            desk.use (g, Desk::full, peak < 0.0005f ? 0.2f : 1.0f); dots.fill (g);    // all as bright as each other, or dim while silent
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
        desk.use (g, asleep ? Desk::half : Desk::full); g.fillRectList (dots);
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
        desk.use (g, Desk::half); g.drawRect (box, 1.0f);
        desk.use (g, Desk::full); type::draw (g, text, 9, 0, 20); type::draw (g, ">", box.getRight() + 1, 0, 20);
    }
};

// Pick it up and drop it on a bar.
struct ModTag : juce::Component {
    Desk& desk; std::function<Bar* (juce::Point<int>)> find; Bar* over = nullptr;
    explicit ModTag (Desk& d) : desk (d) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); setTitle ("Drag onto a bar to modulate it"); setMouseClickGrabsKeyboardFocus (false); }
    void paint (juce::Graphics& g) override {
        if (isMouseOverOrDragging()) { desk.use (g, Desk::full); g.fillAll(); g.setColour (paper); } else { g.fillAll (paper); desk.use (g, Desk::full); }
        type::draw (g, "[drag mod]", 2, 0, (float) getHeight());
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void aim (Bar* b) { if (b == over) return; if (over) { over->dropping = false; over->repaint(); } over = b; if (over) { over->dropping = true; over->repaint(); } }
    void mouseDrag (const juce::MouseEvent& e) override { aim (find (e.getEventRelativeTo (getParentComponent()).getPosition())); }
    void mouseUp (const juce::MouseEvent&) override {
        auto* target = over; aim (nullptr); repaint();
        if (target) target->dropMod(); else desk.log ("drop [drag mod] on any bar. it sets the " + juce::String (desk.modName()) + "'s amount");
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
    void focusLost (FocusChangeType cause) override { juce::TextEditor::focusLost (cause); setWantsKeyboardFocus (false); if (onFocus) onFocus(); }
    std::function<void()> onFocus; void focusGained (FocusChangeType cause) override { juce::TextEditor::focusGained (cause); if (onFocus) onFocus(); }
    void ink (Desk& d, const juce::String& hint) {
        for (auto id : { backgroundColourId, outlineColourId, focusedOutlineColourId, shadowColourId }) setColour (id, juce::Colours::transparentBlack);
        setColour (highlightColourId, d.ink.withAlpha (0.35f)); setColour (highlightedTextColourId, d.ink);
        setColour (juce::CaretComponent::caretColourId, d.ink);
        applyColourToAllText (d.ink); setColour (textColourId, d.ink); setTextToShowWhenEmpty (hint, d.colour (Desk::half));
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
            if (lit) { menu.desk.use (g, Desk::full); g.fillAll(); g.setColour (paper); } else menu.desk.use (g, heading ? Desk::half : Desk::full);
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
        g.fillAll (paper); desk.use (g, Desk::full); g.drawRect (getLocalBounds());
        if (naming) { desk.use (g, Desk::half); type::draw (g, "save this sound as", 10, 6); g.fillRect (10, 46, getWidth() - 110, 1); }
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

// The LFO page of the mod section: its wave, with a square riding along it, and rate, sync and fade underneath.
struct LfoView : juce::Component {
    Desk& desk; TextButton back { desk, "<", "Previous LFO shape" }, shape { desk, {}, "LFO shape" }, next { desk, ">", "Next LFO shape" }, sync { desk, {}, "LFO sync" };
    int grabbed = -1, over = -1, turns = 0; float fromX = 0, from = 0, phase = 0; juce::String seen;
    explicit LfoView (Desk& d) : desk (d) {
        setMouseClickGrabsKeyboardFocus (false); setTitle ("LFO");
        for (auto* b : { &back, &shape, &next, &sync }) addAndMakeVisible (b);
        back.setBounds (0, 2, 14, 18); shape.setBounds (16, 2, 68, 18); next.setBounds (88, 2, 14, 18); sync.setBounds (108, 80, 76, 18);
        back.onClick = [this] { step (-1); }; shape.onClick = next.onClick = [this] { step (1); };
        sync.onClick = [this] { desk.processor.remember(); put ("lfoSync", at ("lfoSync") > 0.5f ? 0.0f : 1.0f); desk.log (desk.whose (sec::mod) + "lfo sync " + (at ("lfoSync") > 0.5f ? "on" : "off")); };
    }
    juce::RangedAudioParameter* param (const char* id) const { return desk.processor.state.getParameter (desk.processor.shown (id)); }
    float at (const char* id) const { return param (id)->getValue(); }
    void put (const char* id, float v) { desk.processor.set (desk.processor.shown (id), v); update(); }
    int chosen() const { return juce::roundToInt (at ("lfoShape") * (float) (squish::shapes - 1)); }
    bool synced() const { return at ("lfoSync") > 0.5f; }
    void step (int by) { desk.processor.remember(); put ("lfoShape", (float) ((chosen() + by + squish::shapes) % squish::shapes) / (float) (squish::shapes - 1)); desk.log (desk.whose (sec::mod) + "lfo shape = " + squish::shapeName[chosen()]); }
    juce::String rate() const { return "rate " + (synced() ? juce::String (lfo::name[lfo::fromKnob (at ("lfoRate"))]) : param ("lfoRate")->getCurrentValueAsText()); }
    juce::String fade() const { return "fade " + param ("lfoFade")->getCurrentValueAsText(); }
    void update() {
        auto& p = desk.processor; const float now = p.isLocked (sec::mod) ? p.sharedPhase.load() : p.voice (p.page[sec::mod]).lfoPhase.load();
        if (now < phase - 0.3f) turns = (turns + 1) % 3;
        if (std::abs (now - phase) > 0.0001f) repaint (0, 20, getWidth(), 58); phase = now;
        shape.setButtonText (squish::shapeName[chosen()]); sync.setButtonText (synced() ? "sync: on" : "sync: off");
        if (const auto words = shape.getButtonText() + rate() + fade(); words != seen) { seen = words; repaint(); }
    }
    float wave (float x) const {    // three turns across
        static const float steps[] = { 0.3f, -0.7f, 0.9f, -0.2f, 0.6f, -0.9f, 0.1f, 0.8f };
        const float u = x - std::floor (x); const int s = chosen(); const float f = at ("lfoFade");
        const float y = s == squish::lfoSine ? std::sin (u * engine::twoPi) : s == squish::lfoTriangle ? (u < 0.25f ? 4 * u : u < 0.75f ? 2 - 4 * u : 4 * u - 4) : s == squish::lfoSaw ? 2 * u - 1 : s == squish::lfoSquare ? (u < 0.5f ? 1.0f : -1.0f) : steps[(int) (x * 2) % 8];
        return 48 - 20 * y * (f > 0 ? juce::jmin (1.0f, x / 3 / f) : 1.0f);
    }
    void paint (juce::Graphics& g) override {
        Dots dots; dots.line (8, 48, 290, 48, 6); desk.use (g, Desk::line); dots.fill (g);
        for (float x = 11; x <= 290; x += 3) dots.line (x - 3, wave ((x - 11) / 282 * 3), x, wave ((x - 8) / 282 * 3), 3);
        desk.use (g, Desk::full); dots.fill (g);
        const float u = ((float) turns + phase) / 3; const auto box = juce::Rectangle<float> (8, 8).withCentre ({ 8 + u * 282, wave (juce::jmin (2.999f, u * 3)) });
        g.fillRect (box); g.setColour (paper); g.fillRect (box.reduced (2));
        for (int i = 0; i < 2; ++i) {
            const auto t = i == 0 ? rate() : fade(); const auto r = spot (i);
            if (over == i || grabbed == i) { desk.use (g, Desk::full); g.fillRect (r); g.setColour (paper); } else desk.use (g, Desk::half);
            type::draw (g, t, r.getX() + 1, r.getY(), r.getHeight());
        }
    }
    juce::Rectangle<float> spot (int i) const { return { i == 0 ? 0.0f : 199.0f, 80, (float) (i == 0 ? rate() : fade()).length() * type::width() + 2, 18 }; }
    int find (juce::Point<float> p) const { for (int i = 0; i < 2; ++i) if (spot (i).contains (p)) return i; return -1; }
    void mouseMove (const juce::MouseEvent& e) override { const int n = find (e.position); if (n != over) { over = n; setMouseCursor (n >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { over = -1; repaint(); }
    const char* id (int i) const { return i == 0 ? "lfoRate" : "lfoFade"; }
    void mouseDown (const juce::MouseEvent& e) override { grabbed = find (e.position); if (grabbed < 0) return; desk.processor.remember(); fromX = e.position.x; from = at (id (grabbed)); }
    void mouseDrag (const juce::MouseEvent& e) override { if (grabbed < 0) return; put (id (grabbed), from + (e.position.x - fromX) / 170.0f); desk.log (desk.whose (sec::mod) + "lfo " + (grabbed == 0 ? rate() : fade())); }
    void mouseUp (const juce::MouseEvent&) override { grabbed = -1; repaint(); }
};

// The EQ: four squares to drag, with the live sound behind them as columns of dots.
struct EqView : juce::Component {
    Desk& desk; static constexpr float w = 812, h = 114, side = 836; static constexpr int columns = 134;
    std::vector<float> height = std::vector<float> ((size_t) columns, 0.0f), heard = std::vector<float> (4096, 0.0f); juce::dsp::FFT fft { 11 };
    int dragging = -1, over = -1, chosen = -1; bool sharpening = false, onType = false, onNumber = false, number = false;
    float fromY = 0, fromX = 0, from = 0, wheel = 0; int wheelAt = -1; juce::uint32 wheelTime = 0;
    std::vector<juce::RangedAudioParameter*> gestures; std::vector<float> curve; eq::Bands drawnBands; float drawnRate = 0;
    explicit EqView (Desk& d) : desk (d) { setMouseClickGrabsKeyboardFocus (false); setTitle ("EQ"); }

    juce::String id (int b, const char* what) const { return desk.processor.shown (ids::eq (b, what)); }
    float raw (int b, const char* what) const { return desk.processor.state.getRawParameterValue (id (b, what))->load(); }
    void put (int b, const char* what, float v) { const auto i = id (b, what); auto* p = desk.processor.state.getParameter (i); v = p->convertTo0to1 (v); if (std::abs (v - p->getValue()) < 1.0e-6f) return; if (std::find (gestures.begin(), gestures.end(), p) != gestures.end()) p->setValueNotifyingHost (v); else desk.processor.set (i, v); }
    eq::Band band (int b) const { eq::Band e { raw (b, "Hz"), raw (b, "Db"), raw (b, "Q") }; if (b % 3 == 0) { e.slope = juce::roundToInt (raw (b, "Slope")); e.cut = raw (b, "Cut") > 0.5f; } return e; }
    void read (eq::Bands& out) const { for (int b = 0; b < 4; ++b) out[b] = band (b); }
    bool on() const { return desk.processor.state.getRawParameterValue (desk.processor.shown ("eqOn"))->load() > 0.5f; }
    bool moved() const { for (int b = 0; b < 4; ++b) { const auto e = band (b); if (e.cut ? ! eq::idle (e, b) : std::abs (e.db) > 0.05f) return true; } return false; }
    float rate() const { const auto r = (float) desk.processor.getSampleRate(); return r > 0 ? r : 44100.0f; }

    static float x (float hz) { return 6 + (w - 12) * std::log10 (hz / 20) / 3; }
    static float hz (float x) { return 20 * std::pow (10.0f, (x - 6) / (w - 12) * 3); }
    static float y (float db) { return juce::jlimit (1.0f, h - 2, h * 0.5f - db * 3.2f); }
    juce::Point<float> point (int b) const { const auto e = band (b); return { x (e.hz), y (e.cut ? 0 : e.db) }; }
    int nearest (juce::Point<float> p) const { int best = -1; float d = 26; for (int b = 0; b < 4; ++b) if (const float n = point (b).getDistanceFrom (p); n < d) { d = n; best = b; } return best; }
    static juce::String frequency (float f) { return f < 1000 ? juce::String (juce::roundToInt (f)) + " Hz" : juce::String (f / 1000, 1) + " kHz"; }
    static const char* kind (const eq::Band& e, int b) { return b % 3 ? "bell" : e.cut ? "cut" : "shelf"; }
    static juce::String gain (float db) { return (db > 0 ? "+" : "") + juce::String (db, 1).replace (".0", "") + " dB"; }
    static juce::String sharpness (const eq::Band& e) { return e.cut ? juce::String (12 << e.slope) + " dB" : "q " + juce::String (e.q, 1); }
    void tell (int b) { const auto e = band (b); desk.log (desk.whose (sec::effects) + "eq " + juce::String (b + 1) + "  " + kind (e, b) + "  " + (eq::idle (e, b) ? juce::String ("off") : frequency (e.hz)) + (e.cut ? juce::String() : "  " + gain (e.db)) + "  " + sharpness (e)); }
    void choose (int b) { if (b != chosen) { chosen = b; repaint(); } }
    static float sharpOf (const eq::Band& e) { return e.cut ? (float) e.slope : e.q; }
    void sharpen (int b, float start, float up) {    // up: how far the mouse has gone, in pixels
        const auto e = band (b);
        if (e.cut) put (b, "Slope", (float) juce::jlimit (0, 2, juce::roundToInt (start + up / 28))); else put (b, "Q", juce::jlimit (0.3f, b % 3 ? 6.0f : 2.0f, start * std::exp (up / 55)));
        const auto now = band (b); repaint();
        desk.log (desk.whose (sec::effects) + "eq " + juce::String (b + 1) + " " + kind (now, b) + (now.cut ? "  slope " + juce::String (12 << now.slope) + " dB per octave" : "  q " + juce::String (now.q, 1) + (b % 3 ? "  (higher is narrower)" : "  (higher is steeper)")));
    }
    void swapType (int b) {
        desk.processor.remember(); const bool cut = ! band (b).cut; put (b, "Cut", cut ? 1.0f : 0.0f); repaint();
        desk.log (desk.whose (sec::effects) + "eq " + juce::String (b + 1) + " = " + (b == 0 ? "low " : "high ") + (cut ? juce::String ("cut. takes ") + (b == 0 ? "lows" : "highs") + " out" : juce::String ("shelf. turns ") + (b == 0 ? "lows" : "highs") + " up or down"));
    }

    // The sound after the EQ: everything while effects are locked, otherwise the voice you're looking at.
    void listen() {
        auto& p = desk.processor; constexpr int size = Processor::scopeSize; const int start = p.scopeWrite.load(); std::fill (heard.begin(), heard.end(), 0.0f); bool silent = true;
        for (int v = 0; v < 4; ++v) if (p.isLocked (sec::effects) || v == p.page[sec::effects])
            for (int i = 0; i < size; ++i) heard[(size_t) i] += p.scope[(size_t) v][(size_t) ((start + i) % size)].load (std::memory_order_relaxed);
        for (int i = 0; i < size; ++i) { silent = silent && std::abs (heard[(size_t) i]) < 1.0e-5f; heard[(size_t) i] *= 0.5f - 0.5f * std::cos (engine::twoPi * (float) i / (float) size); }
        if (! silent) fft.performFrequencyOnlyForwardTransform (heard.data(), true);
        const float bin = (float) size / rate();
        for (int c = 0; c < columns; ++c) {
            float aim = 0;
            if (! silent) {
                const float at = hz (6 + (float) c * 6) * bin, a = hz (3 + (float) c * 6) * bin, b = juce::jmin (hz (9 + (float) c * 6) * bin, (float) size / 2 - 1); float top = 0;
                if (b - a < 2) { const int i = juce::jlimit (0, size / 2 - 1, (int) at); top = heard[(size_t) i] + (at - (float) i) * (heard[(size_t) i + 1] - heard[(size_t) i]); }
                else for (int i = (int) a; i <= (int) b; ++i) top = juce::jmax (top, heard[(size_t) i]);
                aim = juce::jlimit (0.0f, 1.0f, (20 * std::log10 (top * 4 / (float) size + 1.0e-7f) + 4.5f * std::log2 (hz (6 + (float) c * 6) / 1000) * 0.5f + 82) / 76);    // tilted a little, as ears hear it
            }
            auto& now = height[(size_t) c]; now += (aim - now) * (aim > now ? 0.65f : 0.22f); if (now < 0.004f) now = 0;
        }
        repaint (0, 0, (int) w, (int) h);
    }
    void paint (juce::Graphics& g) override {
        Dots dots; eq::Bands bands; read (bands); const float sr = rate();
        juce::RectangleList<float> strips, gaps; for (int c = 0; c < columns; ++c) if (const int top = juce::roundToInt (height[(size_t) c] * (h - 10) / 3); top > 0) strips.addWithoutMerging ({ 5.0f + (float) c * 6, h - 1 - (float) top * 3, 2, (float) top * 3 });
        for (int k = 0; k < (int) (h / 3); ++k) gaps.addWithoutMerging ({ 0, h - 2 - (float) k * 3, w, 1 });
        desk.use (g, Desk::half, 0.5f); g.fillRectList (strips); g.setColour (paper); g.fillRectList (gaps);
        dots.line (6, h / 2, w - 6, h / 2, 6); for (float f : { 100.0f, 1000.0f, 10000.0f }) for (float at = 2; at < h; at += 9) dots.line (x (f), at, x (f), at, 3);
        desk.use (g, Desk::line); dots.fill (g); desk.use (g, Desk::half);
        type::draw (g, "100", x (100) + 4, 0, 12, 9); type::draw (g, "1k", x (1000) + 4, 0, 12, 9); type::draw (g, "10k", x (10000) + 4, 0, 12, 9);
        if (! std::equal (bands, bands + 4, drawnBands, [] (const auto& a, const auto& b) { return a.hz == b.hz && a.db == b.db && a.q == b.q && a.slope == b.slope && a.cut == b.cut; }) || sr != drawnRate || curve.empty()) {
            curve.clear(); for (float at = 6; at <= w - 6; at += 3) curve.push_back (y (eq::curve (bands, hz (at), sr))); std::copy (bands, bands + 4, drawnBands); drawnRate = sr; }
        float before = 0; for (float at = 6; at <= w - 6; at += 3) { const float now = curve[(size_t) ((at - 6) / 3)]; if (at > 6) dots.line (at - 3, before, at, now, 3); before = now; }
        desk.use (g, on() ? Desk::full : Desk::half); dots.fill (g);
        for (int b = 0; b < 4; ++b) {
            const auto p = point (b); const bool lit = b == dragging || b == chosen; const auto box = juce::Rectangle<float> (lit ? 11.0f : 8.0f, lit ? 11.0f : 8.0f).withCentre (p);
            desk.use (g, Desk::full); g.fillRect (box); type::draw (g, juce::String (b + 1), p.x + 8 > w - 8 ? p.x - 15 : p.x + 8, p.y < 16 ? p.y + 3 : p.y - 15, 12, 11);
            if (! lit) { g.setColour (paper); g.fillRect (box.reduced (2)); }
        }
        // The square you touched last, in numbers.
        if (chosen < 0) { desk.use (g, Desk::faint); type::draw (g, "touch a", side, 6); type::draw (g, "square", side, 24); return; }
        const auto e = band (chosen); desk.use (g, Desk::half); type::draw (g, juce::String (chosen + 1), side, 6);
        auto spot = [&] (juce::Rectangle<float> r, const juce::String& t, bool lit, Desk::Shade s) { if (lit) { desk.use (g, Desk::full); g.fillRect (r); g.setColour (paper); } else desk.use (g, s); type::draw (g, t, r.getX() + 2, r.getY(), r.getHeight()); };
        if (chosen % 3 == 0) spot (typeSpot(), typeText(), onType, Desk::full); else type::draw (g, "bell", side + 16, 6);
        desk.use (g, Desk::half); type::draw (g, eq::idle (e, chosen) ? juce::String ("off") : frequency (e.hz), side, 26);
        spot (numberSpot(), numberText(), onNumber || number, Desk::half);
        if (! e.cut) { desk.use (g, Desk::half); type::draw (g, gain (e.db), side, 66); }
    }
    juce::String typeText() const { return juce::String (kind (band (chosen), chosen)) + " <>"; }
    juce::String numberText() const { const auto e = band (chosen); return (e.cut ? "slope " : "") + sharpness (e); }
    juce::Rectangle<float> typeSpot() const { return { side + 14, 6, (float) typeText().length() * type::width() + 4, 18 }; }
    juce::Rectangle<float> numberSpot() const { return { side - 2, 46, (float) numberText().length() * type::width() + 4, 18 }; }

    void mouseMove (const juce::MouseEvent& e) override {
        const int n = e.position.x < w ? nearest (e.position) : -1; if (n >= 0) choose (n);
        const bool t = chosen >= 0 && chosen % 3 == 0 && typeSpot().contains (e.position), q = chosen >= 0 && numberSpot().contains (e.position);
        if (t != onType || q != onNumber) { onType = t; onNumber = q; repaint(); }
        setMouseCursor (n >= 0 ? juce::MouseCursor::DraggingHandCursor : t ? juce::MouseCursor::PointingHandCursor : q ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { onType = onNumber = false; repaint(); }
    void hold (int b) { release(); for (auto* what : { "Hz", "Db", "Q" }) { gestures.push_back (desk.processor.state.getParameter (id (b, what))); gestures.back()->beginChangeGesture(); } }
    void release() { for (auto* p : gestures) p->endChangeGesture(); gestures.clear(); }
    void mouseDown (const juce::MouseEvent& e) override {
        if (chosen >= 0 && chosen % 3 == 0 && typeSpot().contains (e.position)) return swapType (chosen);
        if (chosen >= 0 && numberSpot().contains (e.position)) { desk.processor.remember(); hold (chosen); number = true; fromX = e.position.x; from = sharpOf (band (chosen)); return; }
        dragging = e.position.x < w ? nearest (e.position) : -1; if (dragging < 0) return;
        choose (dragging); desk.processor.remember(); hold (dragging); sharpening = e.mods.isAltDown(); fromY = e.position.y; from = sharpOf (band (dragging)); repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override {
        if (number) return sharpen (chosen, from, e.position.x - fromX);
        if (dragging < 0) return;
        if (e.mods.isAltDown() != sharpening) { sharpening = ! sharpening; fromY = e.position.y; from = sharpOf (band (dragging)); }
        if (sharpening) return sharpen (dragging, from, fromY - e.position.y);
        if (e.getDistanceFromDragStart() < 2) return;     // just a touch
        if (! on()) desk.processor.set (desk.processor.shown ("eqOn"), 1);
        put (dragging, "Hz", juce::jlimit (20.0f, 20000.0f, hz (e.position.x)));
        if (! band (dragging).cut) put (dragging, "Db", (float) juce::roundToInt (juce::jlimit (-15.0f, 15.0f, (h / 2 - e.position.y) / 3.2f) * 2) / 2);
        repaint(); tell (dragging);
    }
    void mouseUp (const juce::MouseEvent&) override { release(); dragging = -1; number = false; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent& e) override {
        const int b = e.position.x < w ? nearest (e.position) : -1; if (b < 0) return;
        desk.processor.remember(); if (band (b).cut) { put (b, "Hz", b == 0 ? 20.0f : 20000.0f); put (b, "Slope", 0); } else { put (b, "Db", 0); put (b, "Q", 1); } repaint(); tell (b);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& d) override {
        const int b = e.position.x < w ? nearest (e.position) : -1; if (b < 0) return;
        const auto t = juce::Time::getMillisecondCounter(); if (b != wheelAt || t - wheelTime > 400) { desk.processor.remember(); wheelAt = b; wheel = 0; from = sharpOf (band (b)); choose (b); }
        wheelTime = t; wheel += (d.isReversed ? -d.deltaY : d.deltaY) * 90; sharpen (b, from, wheel);
    }
};

// The EQ's tab. It has no fader, so it shows a tiny version of the curve.
struct EqTab : juce::Component {
    Desk& desk; EqView& eq; std::function<void()> onClick; bool open = false; juce::String seen;
    EqTab (Desk& d, EqView& v) : desk (d), eq (v) { setTitle ("eq. Press to open"); setMouseCursor (juce::MouseCursor::PointingHandCursor); setMouseClickGrabsKeyboardFocus (false); }
    bool running() const { return eq.on() && eq.moved(); }
    juce::String state() const { return running() ? "on" : eq.moved() ? "off" : "flat"; }
    juce::String picture() const { eq::Bands b; eq.read (b); juce::String t; for (int i = 0; i < 13; ++i) { const float d = eq::curve (b, 20 * std::pow (1000.0f, ((float) i + 0.5f) / 13), eq.rate()); t << (d < -4 ? "_" : d < -1 ? "-" : d > 1.5f ? "#" : "="); } return t; }
    void update() { const auto now = state() + picture(); if (now != seen) { seen = now; repaint(); } }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (contains (e.getPosition()) && onClick) onClick(); }
    void paint (juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat(); const bool dull = ! running();
        if (open) { g.setColour (paper); g.fillRect (r); desk.use (g, Desk::line); g.drawRect (r.withTrimmedBottom (-2.0f), 1.0f); } else if (isMouseOver()) { desk.use (g, Desk::line); g.drawRect (r.withTrimmedBottom (3.0f), 1.0f); }
        desk.use (g, dull ? Desk::faint : Desk::full); type::draw (g, "eq", 19, 4, 17); desk.use (g, dull ? Desk::faint : Desk::half); type::right (g, state(), (float) getWidth() - 6, 4, 17);
        const auto p = picture(); for (int i = 0; i < p.length(); ++i) { desk.use (g, dull ? Desk::faint : p[i] == '#' ? Desk::full : Desk::half); type::draw (g, p.substring (i, i + 1), 7 + (float) i * type::width(), 23, 17); }
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        juce::AccessibilityActions actions; actions.addAction (juce::AccessibilityActionType::press, [this] { if (onClick) onClick(); });
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button, std::move (actions));
    }
};

// The window is kept as a picture, and only the parts that change are drawn again, each by itself. In rainbow the picture is in
// bone, and a band of colours slides across it: one multiplication per pixel.
struct Sheet : juce::CachedComponentImage {
    juce::Component& owner; bool rainbow = false; float sweep = 0; juce::Image drawn, tinted; juce::RectangleList<int> good; float scale = 0;
    explicit Sheet (juce::Component& c) : owner (c) {}
    bool invalidateAll() override { good.clear(); return true; }
    bool invalidate (const juce::Rectangle<int>& area) override { good.subtract (area); return true; }
    void releaseResources() override { drawn = tinted = {}; good.clear(); }
    static juce::Colour at (float turn) {
        static const float hue[] = { 0, 30, 55, 95, 140, 180, 210, 245, 280, 320, 360 }, light[] = { 77, 72, 68, 70, 70, 70, 77, 84, 82, 79, 77 };    // blue and purple lifted, so they stay readable
        const float h = (turn - std::floor (turn)) * 360; int i = 0; while (i < 9 && h > hue[i + 1]) ++i;
        const float t = (h - hue[i]) / (hue[i + 1] - hue[i]); return juce::Colour::fromHSL (h / 360, 1, (light[i] + (light[i + 1] - light[i]) * t) / 100, 1);
    }
    void paint (juce::Graphics& g) override {
        const float now = g.getInternalContext().getPhysicalPixelScaleFactor(); const auto all = owner.getLocalBounds();
        const int w = juce::roundToInt ((float) all.getWidth() * now), h = juce::roundToInt ((float) all.getHeight() * now); if (w < 1 || h < 1) return;
        if (drawn.getWidth() != w || drawn.getHeight() != h) { drawn = juce::Image (juce::Image::ARGB, w, h, true); tinted = {}; good.clear(); }
        scale = now;
        if (! good.containsRectangle (all)) {
            juce::Graphics inside (drawn); auto& context = inside.getInternalContext(); context.addTransform (juce::AffineTransform::scale ((float) w / (float) all.getWidth(), (float) h / (float) all.getHeight()));
            juce::RectangleList<int> stale (all); for (const auto& ok : good) stale.subtract (ok);    // one at a time, or everything between them gets drawn too
            for (const auto& r : stale) { juce::Graphics::ScopedSaveState keep (inside); inside.reduceClipRegion (r); owner.paintEntireComponent (inside, true); }
            good = all;
        }
        const auto area = (g.getClipBounds().toFloat() * scale).getSmallestIntegerContainer().expanded (1).getIntersection ({ 0, 0, w, h }); if (area.isEmpty()) return;
        const auto back = juce::AffineTransform::scale ((float) all.getWidth() / (float) w, (float) all.getHeight() / (float) h);
        if (! rainbow) { tinted = {}; g.drawImageTransformed (drawn, back); return; }
        if (tinted.isNull()) tinted = juce::Image (juce::Image::ARGB, w, h, true);
        std::vector<juce::uint32> band ((size_t) area.getWidth());
        for (int x = 0; x < area.getWidth(); ++x) band[(size_t) x] = at ((float) (area.getX() + x) / (float) w - sweep).getARGB();
        {
            juce::Image::BitmapData from (drawn, area.getX(), area.getY(), area.getWidth(), area.getHeight(), juce::Image::BitmapData::readOnly), to (tinted, area.getX(), area.getY(), area.getWidth(), area.getHeight(), juce::Image::BitmapData::writeOnly);
            const auto* tint = reinterpret_cast<const juce::uint8*> (band.data());
            for (int y = 0; y < area.getHeight(); ++y) {
                const auto* in = from.getLinePointer (y); auto* out = to.getLinePointer (y);
                for (int b = 0; b < area.getWidth() * 4; ++b) out[b] = (juce::uint8) ((in[b] * (tint[b] + 1)) >> 8);
            }
        }
        g.drawImageTransformed (tinted, back);
    }
};

struct Terminal : juce::Component, Desk, private juce::Timer {
    Presets presets;
    juce::OwnedArray<Bar> bars, tabs;
    struct Effect { juce::String name, on; std::vector<juce::Component*> parts; std::vector<Bar*> knobs; };
    std::vector<Effect> effects; int openEffect = 0;
    juce::OwnedArray<Lamp> lamps; juce::OwnedArray<juce::ParameterAttachment> links;
    juce::OwnedArray<LockButton> locks; juce::OwnedArray<TextButton> pages;     // four per section
    TextButton previous { *this, "<", "Previous preset" }, preset { *this, "", "Presets" }, next { *this, ">", "Next preset" }, save { *this, "[save]", "Save preset" };
    TextButton colourBack { *this, "<", "Previous color" }, colourNext { *this, ">", "Next color" }, swatch { *this, "", "Pick any color" };
    TextButton random { *this, "[randomise]" }, undo { *this, "[undo]" }, kill { *this, "[kill tails]" }, route { *this, "", "Echo route" }, sync { *this, "", "Tempo sync" }, follow { *this, "", "Echo follows the note" }, grid { *this, "", "Chaos grid" };
    TextButton waveBack { *this, "<", "Previous wave" }, waveName { *this, "", "Wave" }, waveNext { *this, ">", "Next wave" }, orderBack { *this, "<", "Previous voice order" }, orderName { *this, "", "Voice order" }, orderNext { *this, ">", "Next voice order" };
    TextButton envelopePage { *this, "[envelope]", "Show the mod envelope" }, lfoPage { *this, " lfo ", "Show the LFO" };
    Rings rings { *this }; Guy guy { *this }; Bubble bubble { *this }; ModTag tag { *this };
    EnvelopeView volumeEnvelope { *this, 0, "volume envelope" }, modEnvelope { *this, 4, "mod envelope" }; LfoView lfoView { *this }; EqView eqView { *this }; EqTab eqTab { *this, eqView };
    Input prompt; PresetMenu menu { *this, presets };
    struct Shade : juce::Component { std::function<void()> onClick; void mouseDown (const juce::MouseEvent&) override { onClick(); } } shade;

    struct Clicks : juce::MouseListener { Terminal& t; explicit Clicks (Terminal& o) : t (o) {} void mouseDown (const juce::MouseEvent& e) override { t.clickedOn (e.eventComponent); } } clicks { *this };
    struct Box { juce::Rectangle<int> area; juce::String title; };
    std::vector<Box> boxes;
    juce::String message, colourName, pattern; int litStep = -1; bool still = false; Sheet* sheet = new Sheet (*this);    // the window owns it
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
        setSize (deskWidth, deskHeight); setOpaque (true); setCachedComponentImage (sheet); opened = noteAt = now();
        seenNotes = p.synth.shared.notes; seenLasers = p.lasers;
        auto place = [this] (juce::Component& c, int x, int y, int w, int h) { addAndMakeVisible (c); c.setBounds (x, y, w, h); };
        auto bar = [&] (const char* id, const char* label, Bar::Style s, int x, int y, int w, const juce::String& group = {}) {
            auto* b = bars.add (new Bar (*this, id, label, s, group)); place (*b, x, y, w, s == Bar::card ? 34 : s == Bar::big ? 24 : 20); return b;
        };
        // Header
        place (previous, 134, 11, 14, 20); place (preset, 152, 11, 200, 20); place (next, 358, 11, 14, 20); place (save, 380, 11, save.idealWidth(), 20);
        preset.framed = true; preset.invert = false; swatch.framed = true; swatch.invert = false;
        place (colourBack, 520, 11, 14, 20); place (colourNext, 598, 11, 14, 20); place (swatch, 622, 14, 20, 14);
        int x = deskWidth - 14;
        for (auto* b : { &kill, &undo, &random }) { x -= b->idealWidth(); place (*b, x, 11, b->idealWidth(), 20); x -= 10; }
        // Every section has its lock in the corner. The numbers only show while it's open.
        auto section = [&] (int s, const char* title, juce::Rectangle<int> area) {
            boxes.push_back ({ area, title });
            auto* lock = locks.add (new LockButton (*this, s)); place (*lock, area.getRight() - 30, area.getY() - 9, 20, 18); lock->onClick = [this, s] { flipLock (s); };
            for (int v = 0; v < 4; ++v) { auto* b = pages.add (new TextButton (*this, juce::String (v + 1), juce::String (sec::name[s]) + ", voice " + juce::String (v + 1))); addChildComponent (b); b->setBounds (area.getRight() - 30 - 4 - (4 - v) * 17, area.getY() - 9, 14, 18);
                b->onClick = [this, s, v] { processor.page[s] = v; remind(); aim(); log (juce::String (sec::name[s]) + ": editing voice " + juce::String (v + 1)); }; }
        };
        // Output
        boxes.push_back ({ { 14, 48, 972, 186 }, "output" });
        place (rings, 24, 56, 952, 170); place (guy, 900, 54, 75, 72); addChildComponent (bubble);
        // Sound: everything that shapes the raw note
        section (sec::sound, "sound", { 14, 252, 312, 232 });
        bar ("cutoff", "cutoff", Bar::big, 25, 267, 290); bar ("reso", "reso", Bar::large, 25, 294, 290);
        place (waveBack, 91, 320, 14, 20); place (waveName, 107, 320, 76, 20); place (waveNext, 191, 320, 14, 20);
        waveBack.onClick = [this] { stepWave (-1); }; waveName.onClick = waveNext.onClick = [this] { stepWave (1); };
        { int y = 346; for (auto [id, label] : { std::pair { "pd", "bend" }, { "snap", "snap" }, { "glide", "glide" }, { "material", "material" }, { "blur", "blur" } }) { bar (id, label, Bar::large, 25, y, 290); y += 26; } }
        findBar ("snap")->centred = true;
        // Envelopes, and the LFO on the other side of the mod one
        section (sec::volume, "volume envelope", { 338, 252, 318, 108 }); place (volumeEnvelope, 348, 261, 298, 98);
        section (sec::mod, "mod", { 338, 376, 318, 108 }); place (modEnvelope, 348, 385, 298, 98); place (lfoView, 348, 385, 298, 98);
        place (envelopePage, 386, 367, envelopePage.idealWidth(), 18); place (lfoPage, 474, 367, lfoPage.idealWidth(), 18);
        envelopePage.onClick = [this] { flip (0); }; lfoPage.onClick = [this] { flip (1); };
        place (tag, 560, 387, juce::roundToInt (10 * type::width()) + 4, 18);
        // Play: how the notes are performed
        section (sec::play, "play", { 668, 252, 318, 232 });
        auto* wild = bar ("chaos", "chaos", Bar::big, 679, 267, 296); wild->count = 10; place (grid, 858, 270, 90, 18);
        place (orderBack, 745, 320, 14, 20); place (orderName, 761, 320, 82, 20); place (orderNext, 845, 320, 14, 20);
        orderBack.onClick = [this] { stepOrder (-1); }; orderName.onClick = orderNext.onClick = [this] { stepOrder (1); };
        bar ("vol", "volume", Bar::large, 679, 346, 296); auto* gap = bar ("strum", "strum", Bar::large, 679, 372, 296);
        bar ("spread", "spread", Bar::large, 679, 398, 296); auto* wander = bar ("drift", "drift", Bar::large, 679, 424, 296);
        auto* speed = bar ("speed", "  rate", Bar::large, 679, 450, 296); speed->name = "drift rate"; speed->setTitle ("drift rate"); speed->needed = [wander] { return ! wander->isOff(); };
        // Effects: a row of tabs, and the open one's controls underneath. The first knob is the one on the tab.
        section (sec::effects, "effects", { 14, 502, 972, 186 });
        struct Knob { const char *id, *label; };
        auto effect = [&] (const char* title, int fx, std::initializer_list<Knob> knobs) {
            const int at = (int) effects.size(); Effect e; e.name = title; e.on = ids::fx[fx];
            for (auto& k : knobs) { auto* b = bar (k.id, k.label, Bar::card, 32 + (int) e.knobs.size() * 190, 581, 164, title); e.knobs.push_back (b); e.parts.push_back (b); }
            if (fx == engine::eqFx) { place (eqTab, 23 + at * 120, 513, 116, 50); eqTab.onClick = [this, at] { show (at); log ("eq open"); }; place (eqView, 27, 569, 950, 114); e.parts.push_back (&eqView); }
            else {
                auto* t = tabs.add (new Bar (*this, knobs.begin()->id, title, Bar::tab)); t->name = e.knobs[0]->name; t->setTitle (juce::String (title) + ". Press to open, or set its " + knobs.begin()->label);
                place (*t, 23 + at * 120, 513, 116, 50);
                t->onClick = [this, at] { show (at); log (effects[(size_t) at].name + " open"); };
                t->running = [this, at] { return isRunning (at); };
            }
            auto* lamp = lamps.add (new Lamp (*this, title)); place (*lamp, 23 + at * 120, 513, 19, 25); lamp->running = [this, at] { return isRunning (at); }; lamp->onClick = [this, at] { flipEffect (at); };
            effects.push_back (std::move (e));
        };
        effect ("drive", engine::driveFx, { { "drive", "amount" }, { "fold", "fold" } });
        effect ("crush", engine::crushFx, { { "bits", "bits" }, { "rate", "rate" } });
        effect ("chorus", engine::chorusFx, { { "chMix", "amount" }, { "chRate", "speed" }, { "chWidth", "width" } });
        effect ("flanger", engine::flangerFx, { { "flMix", "amount" }, { "flRate", "speed" }, { "flWidth", "width" } });
        effect ("grain", engine::grainFx, { { "gMix", "mix" }, { "gSize", "size" }, { "gScatter", "scatter" }, { "gPitch", "pitch" }, { "gSpray", "spray" } });
        effect ("echo", engine::echoFx, { { "dMix", "mix" }, { "dTime", "time" }, { "dFeed", "feedback" }, { "dCross", "cross" }, { "dSplit", "decouple" } });
        effect ("space", engine::spaceFx, { { "rMix", "mix" }, { "rSize", "size" }, { "shimmer", "shimmer" } });
        effect ("eq", engine::eqFx, {});
        place (follow, 220, 643, 176, 18); place (sync, 410, 643, 176, 18); place (route, 600, 643, 176, 18); for (auto* b : { &follow, &sync, &route }) effects[5].parts.push_back (b);
        gap->readout = [this, gap] { return processor.rawSync->load() > 0.5f ? juce::String (strum::name[strum::fromKnob (gap->value())]) : gap->param->getCurrentValueAsText(); };
        auto* time = findBar ("echo time");
        time->readout = [this, time] { return processor.rawFollow->load() > 0.5f ? juce::String (echo::name[echo::fromKnob (time->value())]) : processor.rawSync->load() > 0.5f ? juce::String (division::name[division::fromKnob (time->value())]) : time->param->getCurrentValueAsText(); };
        toggle (route, "route", [] (float v) { static const char* names[] = { "next", "across", "back" }; return "cross to: " + juce::String (names[juce::jlimit (0, 2, juce::roundToInt (v))]); }, 3);
        toggle (sync, "sync", [time, gap] (float v) { time->repaint(); gap->repaint(); return juce::String ("sync: ") + (v > 0.5f ? "on" : "off"); }, 2);
        toggle (follow, "follow", [time] (float v) { time->repaint(); return juce::String ("follow note: ") + (v > 0.5f ? "on" : "off"); }, 2);
        toggle (grid, "grid", [] (float v) { return "grid " + juce::String (::grid::name[juce::jlimit (0, 4, juce::roundToInt (v))]); }, 5);
        for (auto* b : { &route, &sync, &follow }) b->all = [this] { return ! processor.isLocked (sec::effects); }; grid.all = [this] { return ! processor.isLocked (sec::play); };
        modPage = processor.state.state.getProperty ("modPage", 0); recall(); flip (modPage, true);
        show ((int) p.state.state.getProperty ("effect", 2));
        // The prompt, which is also where messages appear
        place (prompt, 108, 699, 870, 20); prompt.setTitle ("Command");
        prompt.onReturnKey = [this] { const auto t = prompt.getText().trim(); prompt.setText ({}, false); prompt.listen (false); command (t); };
        prompt.onEscapeKey = [this] { prompt.setText ({}, false); prompt.listen (false); };
        prompt.onTextChange = prompt.onFocus = [this] { repaint (0, 699, getWidth(), 20); };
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
        tag.find = [this] (juce::Point<int> at) -> Bar* { for (auto* list : { &bars, &tabs }) for (auto* b : *list) if (b->isVisible() && b->canMod() && b->getBounds().contains (at)) return b; return nullptr; };

        hushed = setting ("hushed") == "1";
        auto stored = processor.state.state["color"].toString(); if (stored.isEmpty()) stored = setting ("color");
        if (stored == "rainbow") setRainbow (false); else setColour (stored.isEmpty() ? juce::Colour (colours()[0].second) : juce::Colour::fromString (stored), false);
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
            if (i < tabs.size()) { tabs[i]->open = i == openEffect; tabs[i]->repaint(); } else { eqTab.open = i == openEffect; eqTab.repaint(); }
        }
        dimParts();
    }
    // An effect that's switched off has its controls dimmed.
    void dimParts() { for (auto& e : effects) { const float a = position (e.on) > 0.5f ? 1.0f : 0.5f; for (auto* part : e.parts) if (std::abs (part->getAlpha() - a) > 0.01f) part->setAlpha (a); } }
    float position (const juce::String& id) const { return processor.state.getParameter (processor.shown (id))->getValue(); }
    // Is it doing anything? Drive and crush have two halves that each work alone; the others need their mix up.
    bool isRunning (int at) const {
        const auto& e = effects[(size_t) at]; if (e.knobs.empty()) return eqTab.running();
        const bool halves = e.name == "drive" || e.name == "crush";
        return position (e.on) > 0.5f && (! e.knobs[0]->isOff() || (halves && ! e.knobs[1]->isOff()));
    }
    void flipEffect (int at) {
        auto& e = effects[(size_t) at]; processor.remember(); const bool was = isRunning (at); juce::String note;
        processor.set (processor.shown (e.on), was ? 0.0f : 1.0f);
        if (was) note = " off. its settings are kept";
        else if (isRunning (at)) note = " on";
        else if (e.knobs.empty()) note = " on. it's flat, so drag a square to hear it";
        else { processor.set (processor.shown (e.knobs[0]->id), 0.3f); note = " on, at 30%"; }
        dimParts(); repaint(); log (whose (sec::effects) + e.name + note);
    }
    // Turning up an effect that's switched off switches it back on.
    void wake (const juce::String& id, float value) {
        if (value > 0) for (auto& e : effects) for (size_t k = 0; k < e.knobs.size(); ++k)
            if (e.knobs[k]->id == id && (k == 0 || (k == 1 && (e.name == "drive" || e.name == "crush"))) && position (e.on) < 0.5f) { processor.set (processor.shown (e.on), 1.0f); dimParts(); }
    }
    void touched (const Bar& b) override { wake (b.id, b.value()); if (b.id == "drift") findBar ("drift rate")->repaint(); }

    void toggle (TextButton& b, const juce::String& id, std::function<juce::String (float)> text, int steps) {
        auto* param = processor.state.getParameter (id);
        auto* l = links.add (new juce::ParameterAttachment (*param, [&b, text] (float v) { b.setButtonText (text (v)); b.repaint(); }));
        l->sendInitialUpdate();
        b.onClick = [this, &b, l, param, steps, id] {
            processor.remember();
            l->setValueAsCompleteGesture ((float) ((juce::roundToInt (param->convertFrom0to1 (param->getValue())) + 1) % steps));
            const bool on = param->getValue() > 0.5f;
            if (id == "sync" && on) { processor.set ("follow", 0); log ("echo, strum and stutters follow the host's tempo"); say ("sync"); }
            else if (id == "sync") log ("sync off");
            else if (id == "follow") {    // starts on the note itself
                if (on) { processor.set ("sync", 0); for (int v = 0; v < 4; ++v) processor.set (ids::slot ("dTime", v), 0.5f); }
                log (on ? "follow note on. the echo rings in key, and time picks the interval" : "follow note off. time is in ms again");
            }
            else if (id == "grid") log ("chaos grid = " + grid.getButtonText().substring (5) + ", for all voices" + (findBar ("chaos")->isOff() ? ". turn chaos up to hear it" : ""));
            else log ("echo " + b.getButtonText());
        };
    }
    int chosenWave() const { return juce::roundToInt (position ("wave") * (float) (waves::count - 1)); }
    void stepWave (int by) { setWave (-1, (chosenWave() + by + waves::count) % waves::count); }
    // voice -1 is whatever you're looking at. Giving one voice its own wave unlocks the section.
    void setWave (int voice, int w) {
        if (voice >= 0 && processor.isLocked (sec::sound)) { processor.setLocked (sec::sound, false); processor.page[sec::sound] = voice; } else processor.remember();
        processor.set (voice < 0 ? processor.shown ("wave") : ids::slot ("wave", voice), (float) w / (float) (waves::count - 1)); remind(); aim();
        log ((voice < 0 ? whose (sec::sound) : "voice " + juce::String (voice + 1) + " ") + "wave = " + waves::name[w]);
        say (juce::Random::getSystemRandom().nextInt (4) == 0 ? juce::String ("wave") : "wave " + juce::String (waves::name[w]));
    }
    int chosenOrder() const { return juce::jlimit (0, (int) order::count - 1, juce::roundToInt (processor.rawOrder->load())); }
    void stepOrder (int by) { setOrder ((chosenOrder() + by + order::count) % order::count); }
    void setOrder (int o) { processor.remember(); processor.set ("order", (float) o / (float) (order::count - 1)); aim(); log (juce::String ("voice order = ") + order::name[o]); }

    // ---- locks and pages ----
    void flipLock (int s) {
        const bool lock = ! processor.isLocked (s); const int was = processor.page[s];
        processor.setLocked (s, lock); remind(); aim();
        log (juce::String (sec::name[s]) + (lock ? " locked. voice " + juce::String (was + 1) + " copied to all four. undo brings the others back" : " unlocked. pick a voice with 1 2 3 4"));
    }
    // Which voice you're looking at is kept with the project.
    void remind() { for (int s = 0; s < sec::count; ++s) processor.state.state.setProperty ("page" + juce::String (s), processor.page[s], nullptr); }
    void recall() { for (int s = 0; s < sec::count; ++s) processor.page[s] = juce::jlimit (0, 3, (int) processor.state.state.getProperty ("page" + juce::String (s), 0)); }
    void flip (int which, bool quiet = false) {
        modPage = which; processor.state.state.setProperty ("modPage", which, nullptr);
        envelopePage.setButtonText (which == 0 ? "[envelope]" : " envelope "); lfoPage.setButtonText (which == 1 ? "[lfo]" : " lfo ");
        envelopePage.shadeIs (which == 0 ? full : faint); lfoPage.shadeIs (which == 1 ? full : faint); modEnvelope.setVisible (which == 0); lfoView.setVisible (which == 1); aim();
        if (! quiet) log (juce::String ("showing the ") + modName() + ". the knobs show its amounts, and shift + drag sets them");
    }
    // Makes everything show the voice and page it should. Runs all the time, since a preset, undo or the host can change a lock.
    void aim() {
        for (auto* list : { &bars, &tabs }) for (auto* b : *list) b->aim();
        volumeEnvelope.aim(); modEnvelope.aim(); eqTab.update(); dimParts(); if (lfoView.isVisible()) lfoView.update();
        for (int s = 0; s < sec::count; ++s) {
            const bool open = ! processor.isLocked (s); auto* lock = locks[s]; const auto title = (open ? "Lock " : "Unlock ") + juce::String (sec::name[s]);
            if (lock->getTitle() != title) { lock->setTitle (title); repaint(); for (auto* b : bars) b->repaint(); for (auto* b : { &grid, &route, &sync, &follow }) b->repaint(); }
            for (int v = 0; v < 4; ++v) { auto* b = pages[s * 4 + v]; if (b->isVisible() != open) { b->setVisible (open); repaint (boxes[(size_t) s + 1].area.expanded (0, 12)); } if (const bool now = v == processor.page[s]; now != b->chosen) { b->chosen = now; b->repaint(); } }
        }
        waveName.setButtonText (waves::name[chosenWave()]); orderName.setButtonText (order::name[chosenOrder()]);
        grid.shadeIs (findBar ("chaos")->isOff() ? faint : full);
        // The order as numbers, with the voice that just played lit.
        auto& shared = processor.synth.shared; const int o = chosenOrder(); const char* path = order::pattern[o];
        const auto shown = o == order::byPitch ? juce::String ("low to high") : path != nullptr ? juce::String (path) : juce::String ("????");
        const int lit = o == order::byPitch || (processor.held.load() == 0 && now() - noteAt > 400) ? -1 : path != nullptr ? shared.lastStep.load() : shared.lastVoice.load();
        if (shown != pattern || lit != litStep) { pattern = shown; litStep = lit; repaint (865, 318, 115, 24); }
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
        sheet->rainbow = false;
        ink = c.withAlpha (1.0f); colourName = "custom";
        for (const auto& [name, value] : colours()) if (juce::Colour (value) == ink) colourName = name;
        if (keep) { processor.state.state.setProperty ("color", ink.toString(), nullptr); setting ("color", ink.toString()); }
        recolour();
    }
    void recolour() {
        prompt.ink (*this, {}); menu.view.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, colour (half));
        repaint(); for (auto* c2 : getChildren()) c2->repaint();
    }
    // Only for people who type "rainbow". Nothing else mentions it, and the arrows pass it by.
    void setRainbow (bool keep) {
        sheet->rainbow = true;
        ink = juce::Colour (colours()[0].second); colourName = "rainbow"; still = reduceMotion();
        if (keep) { processor.state.state.setProperty ("color", "rainbow", nullptr); setting ("color", "rainbow"); }
        recolour();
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
    void log (const juce::String& t) override { if (message != t) { message = t; repaint (0, 699, getWidth(), 20); } }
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
            { "snap", true, 0.65f, "snap" }, { "snap", false, 0.35f, "snap" }, { "material", true, 0.1f, "material" }, { "blur", true, 0.3f, "blur" }, { "strum", true, 0.2f, "strum" }, { "dSplit", true, 0.3f, "decouple" } };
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
        listen(); rings.update(); aim(); if (eqView.isVisible()) eqView.listen();
        // With no keys down he looks straight ahead again. A very short note still gets its glance.
        const bool playing = processor.held.load() > 0 || now() - noteAt < 250;
        guy.update (seenNotes > 0 && now() - noteAt < 80, playing ? processor.synth.shared.lastVoice.load() : -1, now() - noteAt > 7000 && rings.loudness < 0.01f);
        float volume = 0, mod = 0;
        for (int v = 0; v < 4; ++v) { const bool see = processor.isLocked (sec::volume) || processor.page[sec::volume] == v, see2 = processor.isLocked (sec::mod) || processor.page[sec::mod] == v; if (see) volume = juce::jmax (volume, processor.voice (v).envLevel.load()); if (see2) mod = juce::jmax (mod, processor.voice (v).modLevel.load()); }
        for (auto [view, level] : { std::pair<EnvelopeView*, float> { &volumeEnvelope, volume }, { &modEnvelope, mod } })
            if (std::abs (view->level - level) > 0.005f) { view->level = level; view->repaint (0, 0, 6, view->getHeight()); }
        if (frame++ % 3 == 0) {
            for (int i = 0; i < tabs.size(); ++i) if (auto* t = tabs[i]; t->running() != t->wasRunning) { t->wasRunning = ! t->wasRunning; t->repaint(); } for (auto* l : lamps) if (l->running() != l->wasRunning) { l->wasRunning = ! l->wasRunning; l->repaint(); }
            if (auto* speed = findBar ("drift rate"); speed->needed() != speed->wasNeeded) { speed->wasNeeded = ! speed->wasNeeded; speed->repaint(); }
            label();
        }
        // Rainbow goes round once in 8 seconds. Half the frames are plenty for that.
        if (sheet->rainbow && frame % 2 == 0) {
            if (frame % 60 == 0) still = reduceMotion();
            if (auto* window = getParentComponent(); window != nullptr && ! still) { sheet->sweep = (float) (now() % 8000) / 8000.0f; window->repaint(); }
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
        if (t == "help") return log ("a control and a number (echo mix 40, cutoff mod 30), wave bowed, order skip, lfo, envelope, grid 1/16, color amber, save <name>, load <name>, sync, randomise, undo, kill");
        if (t == "sync") return sync.onClick();
        if (t == "follow" || t == "follow note") return follow.onClick();
        if (t == "lfo") return flip (1);
        if (t == "envelope") return flip (0);
        if (t == "rainbow" || t == "color rainbow" || t == "colour rainbow") { setRainbow (true); return log ("color = rainbow"); }
        for (size_t i = 0; i < effects.size(); ++i) if (t == effects[i].name) { show ((int) i); return log (t + " open"); }
        for (const auto& c : colours()) if (t == c.first) return command ("color " + t);
        if (t.startsWith ("order ")) {
            for (int o = 0; o < order::count; ++o) if (t.substring (6).trim() == order::name[o]) return setOrder (o);
            return log ("orders: " + juce::StringArray (order::name, order::count).joinIntoString (", "));
        }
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
            const auto id = processor.shown (ids::env[e]); auto* p = processor.state.getParameter (id); processor.remember();
            processor.set (id, p->convertTo0to1 (p->getNormalisableRange().getRange().clipValue (e % 4 == 2 ? x / 100 : x / 1000)));
            return log (whose (e < 4 ? (int) sec::volume : (int) sec::mod) + name + " = " + p->getCurrentValueAsText());
        }
        if (name == "lfo rate" || name == "lfo fade") { processor.remember(); lfoView.put (name == "lfo rate" ? "lfoRate" : "lfoFade", x / 100); flip (1, true); return log (whose (sec::mod) + "lfo " + (name == "lfo rate" ? lfoView.rate() : lfoView.fade())); }
        if (name == "resonance") name = "reso";
        const bool toMod = name.endsWith (" mod"), toLfo = name.endsWith (" lfo"); if (toMod || toLfo) name = name.dropLastCharacters (4).trim();
        std::vector<Bar*> found;
        if (auto* exact = findBar (name)) found = { exact };
        if (found.empty()) if (auto* main = findBar (name + " amount")) found = { main };
        if (found.empty()) for (auto* b : bars) if (b->label == name) found.push_back (b);
        if (found.empty()) return log ("no control called \"" + name + "\"");
        if (found.size() > 1) { juce::StringArray names; for (auto* b : found) names.add (b->name); return log ("which one? " + names.joinIntoString (", ")); }
        auto* b = found.front(); processor.remember();
        for (size_t i = 0; i < effects.size(); ++i) for (auto* k : effects[i].knobs) if (k == b) show ((int) i);    // so you see it move
        if (toMod || toLfo) {
            if (! b->canMod()) return log (b->name + " can't be modulated");
            flip (toLfo ? 1 : 0, true); processor.set (b->modParam->getParameterID(), 0.5f + x / 200); modUsed = true; say ("mod"); return log (b->whose() + b->name + " " + modName() + " amount = " + Bar::percent (b->mod()));
        }
        const auto id = b->id;
        processor.set (b->param->getParameterID(), id == "cutoff" ? b->param->convertTo0to1 (juce::jlimit (100.0f, 10000.0f, x)) : id == "dTime" ? (processor.rawFollow->load() > 0.5f ? x / 100 : b->param->convertTo0to1 (juce::jlimit (echo::shortest, echo::longest, x / 1000)))
                           : id == "gPitch" ? (x + 12) / 24 : id == "snap" ? 0.5f + x / 200 : x / 100);
        wake (id, b->value()); log (b->whose() + b->name + " = " + b->text()); comment (id, b->value());
    }

    void paint (juce::Graphics& g) override {
        g.fillAll (paper);
        use (g, full); type::draw (g, "four voice v08", 14, 11, 20); type::draw (g, "color", 474, 11, 20); type::draw (g, colourName, 540, 11, 20);
        g.fillRect (swatch.getBounds().reduced (3));
        for (size_t i = 0; i < boxes.size(); ++i) {
            const auto& b = boxes[i]; use (g, line); g.drawRect (b.area);
            const float w = (float) b.title.length() * type::width() + (b.title == "mod" ? 138.0f : 0.0f);
            g.setColour (paper); g.fillRect ((float) b.area.getX() + 8, (float) b.area.getY() - 1, w + 12, 3.0f);
            if (i > 0) { const int s = section (i), open = processor.isLocked (s) ? 0 : 72; g.fillRect (b.area.getRight() - 35 - open, b.area.getY() - 1, 28 + open, 3); }    // room for the lock
            use (g, full); type::draw (g, b.title, (float) b.area.getX() + 14, (float) b.area.getY() - 9);
        }
        use (g, line); g.fillRect (15, 562, 970, 1);
        use (g, full); type::draw (g, "wave", 25, 320, 20); type::draw (g, "order", 679, 320, 20);
        if (! processor.isLocked (sec::play)) { use (g, half); type::draw (g, "all", 679 + 5 * type::width() + 3, 321, 20, 9); }
        const float cw = type::width(); const bool words = pattern.length() > 6; float x = 975 - cw * (float) (words ? pattern.length() : pattern.length() * 2 - 1);
        if (words) { use (g, half); type::draw (g, pattern, x, 320, 20); }
        else for (int i = 0; i < pattern.length(); ++i, x += cw * 2) {
            if (i == litStep) { use (g, full); g.fillRect (x - 1, 321.0f, cw + 2, 18.0f); g.setColour (paper); } else use (g, half);
            type::draw (g, i == litStep && pattern[i] == '?' ? juce::String (i + 1) : pattern.substring (i, i + 1), x, 320, 20);
        }
        use (g, full); type::draw (g, "four-voice$", 14, 699, 20);
        if (prompt.isEmpty()) { use (g, half); type::draw (g, prompt.hasKeyboardFocus (true) ? "try: shimmer 80   order skip   undo   help" : message, 110, 699, 20); }
    }
    // Boxes are in the order they were made: output first, then the sections as the window shows them.
    static int section (size_t box) { static const int order[] = { 0, sec::sound, sec::volume, sec::mod, sec::play, sec::effects }; return order[box]; }
};

struct Look : juce::LookAndFeel_V4 {
    Desk* desk = nullptr;
    void drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool) override {
        Dots dots; for (int i = 1; i < 4; ++i) for (int j = 0; j < i; ++j) dots.line ((float) (w - 4 * j - 3), (float) (h - 4 * (i - j) + 1), (float) (w - 4 * j - 3), (float) (h - 4 * (i - j) + 1), 1);
        if (desk != nullptr) { g.setColour (desk->colour (over ? Desk::full : Desk::half)); dots.fill (g); }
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
