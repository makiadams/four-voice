// Plays the whole synth offline and checks presets, undo, tempo sync and the window.
// Pass a folder to also save pictures of the window there.
#include "../Source/Plugin.cpp"
#include <iostream>

static int failures = 0;
static void check (bool ok, const juce::String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; if (! ok) ++failures; }

struct Host : juce::AudioPlayHead {
    double bpm = 120, beat = 0;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (beat); p.setIsPlaying (true); return p; }
};
static std::vector<float> play (Processor& p, const std::vector<std::pair<int, juce::MidiMessage>>& events, int total, Host* host = nullptr) {
    std::vector<float> out; juce::AudioBuffer<float> audio (2, 512);
    for (int at = 0; at < total; at += 512) {
        juce::MidiBuffer midi; for (auto& [t, m] : events) if (t >= at && t < at + 512) midi.addEvent (m, t - at);
        if (host) host->beat = at / 44100.0 * host->bpm / 60;
        p.processBlock (audio, midi);
        for (int i = 0; i < 512; ++i) out.push_back (audio.getSample (0, i) + audio.getSample (1, i));
    }
    return out;
}
static float peak (const std::vector<float>& x, size_t a, size_t b) { float m = 0; for (size_t i = a; i < b; ++i) m = juce::jmax (m, std::abs (x[i])); return m; }
static double pitch (const std::vector<float>& x, size_t a, size_t b) {   // best autocorrelation lag
    double best = 0; int lag = 1;
    for (int l = 60; l < 400; ++l) { double s = 0; for (size_t i = a; i + 400 < b; ++i) s += x[i] * x[i + (size_t) l]; if (s > best * 1.02) { best = s; lag = l; } }
    return 44100.0 / lag;
}
static float kink (const std::vector<float>& x, size_t a, size_t b) { float m = 0; for (size_t i = a; i < b; ++i) m = juce::jmax (m, std::abs (x[i] - x[i - 1])); return m; }

int main (int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    auto scratch = juce::File::createTempFile ("fourvoice"); Presets::folder() = scratch;
    using Midi = juce::MidiMessage; const juce::uint8 loud = 100;
    auto fresh = [] { auto p = std::make_unique<Processor>(); p->setRateAndBufferSizeDetails (44100, 512); p->prepareToPlay (44100, 512); return p; };
    auto plain = [&] { auto p = fresh(); p->set ("rMix", 0); p->set ("spread", 0); return p; };

    { auto p = plain(); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) }, { 44100, Midi::noteOff (1, 57) } }, 132300);
      check (peak (x, 22050, 44100) > 0.05f, "a note makes sound"); check (peak (x, 120000, 132000) < 0.0001f, "and stops");
      check (std::abs (pitch (x, 22050, 40000) - 220) < 2, "at the right pitch"); }
    { auto p = plain(); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) }, { 5000, Midi::pitchWheel (1, 16383) } }, 44100);
      check (std::abs (pitch (x, 22050, 40000) - 246.9) < 3, "pitch bend up is two semitones"); }
    { auto p = plain(); play (*p, { { 0, Midi::controllerEvent (1, 1, 127) } }, 512); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 44100);
      auto q = plain(); auto y = play (*q, { { 0, Midi::noteOn (1, 57, loud) } }, 44100); double d = 0; for (size_t i = 0; i < x.size(); ++i) d += std::abs (x[i] - y[i]);
      check (d > 100, "mod wheel adds vibrato, even before the first note"); }
    { auto p = plain(); p->set ("glide", 0.9f); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) }, { 22050, Midi::noteOff (1, 57) }, { 44100, Midi::noteOn (1, 69, loud) } }, 132300);
      check (pitch (x, 46000, 50000) < 330 && std::abs (pitch (x, 110000, 130000) - 440) < 6, "glide slides between notes"); }
    { // A low sine-like tone, so any cut shows up as a jump.
      auto p = plain(); p->set ("cutoff", 0.15f); std::vector<std::pair<int, Midi>> e;
      for (int i = 0; i < 4; ++i) e.push_back ({ i * 64, Midi::noteOn (1, 45 + i, loud) });
      auto x = play (*p, e, 44100); const float before = kink (x, 20000, 44000); auto y = play (*p, { { 1000, Midi::noteOn (1, 57, loud) } }, 8192);
      check (kink (y, 900, 1400) < before * 2.0f, "a fifth note doesn't click (" + juce::String (kink (y, 900, 1400) / before, 2) + "x normal movement)"); }
    { auto p = fresh(); p->set ("dMix", 1); p->set ("dFeed", 1); p->set ("shimmer", 1); p->set ("rSize", 1);
      play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 44100); p->killRequested = true; play (*p, {}, 512); auto x = play (*p, {}, 22050);
      check (peak (x, 0, x.size()) < 0.0001f, "kill tails"); }
    { Host host; auto p = plain(); p->setPlayHead (&host); p->set ("sync", 1); p->set ("dTime", 0.5f); p->set ("dMix", 1); p->set ("dCross", 0); p->set ("dFeed", 0); p->set ("s", 0); p->set ("d", 0.05f);
      play (*p, {}, 88064, &host); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 44100, &host);
      size_t at = 6000; while (at < x.size() && std::abs (x[at]) < 0.005f) ++at;
      check (std::abs ((double) at - 11025) < 400, "a synced 1/8 echo at 120 bpm lands on time (" + juce::String ((double) at / 44.1, 0) + " ms)");
      p->setPlayHead (nullptr); }
    { auto p = fresh(); auto& rng = juce::Random::getSystemRandom(); bool ok = true;
      for (int i = 0; i < 40; ++i) { p->randomise(); p->set ("chaos", rng.nextFloat()); p->set ("sync", (float) (i % 2));
        for (float s : play (*p, { { 0, Midi::noteOn (1, 40 + i, loud) }, { 300, Midi::noteOn (1, 47 + i, loud) }, { 9000, Midi::allNotesOff (1) } }, 22050)) ok = ok && std::isfinite (s) && std::abs (s) < 2.0f; }
      check (ok, "40 random sounds stay within range"); }
    { auto p = fresh(); Presets presets (*p); check (presets.current().name == "01 init" && ! presets.changed(), "starts on an unchanged 01 init");
      p->randomise(); p->set ("chaos", 0.7f); p->set ("cutoffMod", 0.7f); check (presets.changed(), "changes are noticed");
      const auto want = p->snapshot().values; check (presets.save ("Night Laser") && ! presets.changed(), "a preset saves");
      presets.load (presets.items[0]); check (presets.current().name == "01 init" && ! presets.changed(), "a factory preset loads");
      auto other = fresh(); Presets reopened (*other); check (reopened.findUser ("night laser") != nullptr, "another copy of the plugin sees it");
      reopened.load (*reopened.findUser ("night laser")); const auto got = other->snapshot().values; bool same = true;
      for (size_t i = 0; i < want.size(); ++i) same = same && std::abs (want[i] - got[i]) < 0.0005f; check (same, "and it comes back exactly");
      juce::MemoryBlock song; other->getStateInformation (song); auto third = fresh(); third->setStateInformation (song.getData(), (int) song.getSize()); Presets p3 (*third);
      check (p3.current().name == "Night Laser" && ! p3.changed(), "a saved song remembers the sound and preset");
      p->remember(); presets.load (presets.items[2]); p->undo(); check (presets.current().name == "01 init" && ! presets.changed(), "undo brings back the sound and its name");
      scratch.getChildFile ("broken.fourvoice").replaceWithText ("nope"); presets.refresh(); check (! presets.load (*presets.findUser ("broken")), "a damaged file is refused"); scratch.getChildFile ("broken.fourvoice").deleteFile(); }

    { auto p = fresh(); std::unique_ptr<juce::AudioProcessorEditor> window (p->createEditor()); auto& t = dynamic_cast<Editor*> (window.get())->terminal;
      const juce::File shots = argc > 1 ? juce::File (juce::String (argv[1])) : juce::File();
      auto shoot = [&] (const char* name) {
          if (argc < 2) return;
          for (int i = 0; i < 20; ++i) { play (*p, {}, 1470); juce::MessageManager::getInstance()->runDispatchLoopUntil (35); }
          auto file = shots.getChildFile (juce::String (name) + ".png"); file.deleteFile(); juce::FileOutputStream out (file);
          juce::PNGImageFormat().writeImageToStream (window->createComponentSnapshot (window->getLocalBounds(), true, 1.5f), out);
      };
      // The host's musical typing only works while nothing here holds the keyboard.
      auto taker = [&] { auto order = window->createKeyboardFocusTraverser(); return order->getDefaultComponent (window.get()); };
      check (taker() == nullptr, "clicking the window doesn't take the keyboard");
      t.openMenu (false); check (taker() == nullptr, "nor does the preset menu"); t.closeMenu();
      t.openMenu (true); check (taker() == &t.menu.name, "naming a preset does"); t.closeMenu(); check (taker() == nullptr, "until it closes");
      t.prompt.listen (true); check (taker() == &t.prompt, "clicking the prompt does"); t.prompt.setText ("volume 80"); t.prompt.onReturnKey(); check (taker() == nullptr, "until Return");
      t.prompt.listen (true); t.clickedOn (t.findBar ("cutoff")); check (taker() == nullptr, "or a click anywhere else");
      play (*p, { { 0, Midi::noteOn (1, 45, loud) }, { 20, Midi::noteOn (1, 52, loud) }, { 40, Midi::noteOn (1, 57, loud) }, { 60, Midi::noteOn (1, 64, loud) } }, 4096); shoot ("1-init");
      auto value = [&] (const char* id) { return p->state.getParameter (id)->getValue(); };
      t.command ("color amber"); t.command ("spread 100"); t.command ("shimmer 80"); t.command ("cutoff 800"); t.command ("cutoff mod 30"); t.command ("mod decay 300"); t.command ("echo mix 40"); t.command ("speed 20"); t.command ("flanger 60"); t.command ("sync");
      check (std::abs (value ("spread") - 1) < 0.001f && std::abs (value ("shimmer") - 0.8f) < 0.001f && std::abs (p->state.getRawParameterValue ("cutoff")->load() - 800) < 1 && std::abs (value ("cutoffMod") - 0.65f) < 0.001f
             && std::abs (p->state.getRawParameterValue ("md")->load() - 0.3f) < 0.001f && std::abs (value ("dMix") - 0.4f) < 0.001f && std::abs (value ("speed") - 0.2f) < 0.001f && std::abs (value ("flMix") - 0.6f) < 0.001f && value ("sync") > 0.5f, "typed commands");
      t.command ("mix 20"); check (t.message.startsWith ("which one?"), "unclear commands ask"); shoot ("2-amber");
      // Drag cutoff, pressing and releasing Shift on the way.
      auto* bar = t.findBar ("cutoff"); auto source = juce::Desktop::getInstance().getMainMouseSource();
      auto event = [&] (float x, bool shift) { return juce::MouseEvent (source, { x, 5 }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0)), 1, 0, 0, 0, 0, bar, bar, juce::Time(), { 100, 5 }, juce::Time(), 1, true); };
      t.command ("cutoff 1000"); t.command ("cutoff mod 0"); t.modUsed = false; bar->mouseDown (event (100, false)); bar->mouseDrag (event (117, false)); const float a = bar->value();
      bar->mouseDrag (event (117, true)); const bool still = std::abs (bar->value() - a) < 0.001f && std::abs (bar->mod()) < 0.001f;
      bar->mouseDrag (event (151, true)); const float m = bar->mod(), held = bar->value(); bar->mouseDrag (event (134, false)); const float b = bar->value(); bar->mouseUp (event (134, false));
      check (still && std::abs (a - 0.6f) < 0.002f && std::abs (m - 0.2f) < 0.002f && std::abs (held - a) < 0.001f && std::abs (b - 0.5f) < 0.002f && std::abs (bar->mod() - 0.2f) < 0.002f && t.modUsed, "Shift switches to mod and back mid-drag");
      // Use the menu the way a click does.
      auto pick = [&] (const char* text) { for (auto* row : t.menu.rows) if (row->text.trim() == text) { auto f = row->action; f(); juce::MessageManager::getInstance()->runDispatchLoopUntil (100); return; } };
      t.openMenu (false); pick ("06 pluck"); check (t.presets.current().name == "06 pluck" && ! t.menu.isVisible(), "picking a preset in the menu loads it");
      t.openMenu (false); pick ("save as new..."); check (t.menu.isVisible() && t.menu.naming, "save as new asks for a name"); t.closeMenu(); t.undo.onClick();
      t.openMenu (false); shoot ("3-menu"); t.openMenu (true); shoot ("4-save"); t.closeMenu();
      t.command ("chaos 90"); t.command ("bits 50"); t.command ("color ice"); window->setSize (700, 568); shoot ("5-small");
      int longest = 0; for (const auto& q : quips::all()) for (const auto& line : q.second) longest = juce::jmax (longest, line.length()); check (longest < 32, "every quip fits the bubble"); }
    scratch.deleteRecursively();
    std::cout << failures << " failed" << std::endl; return failures;
}
