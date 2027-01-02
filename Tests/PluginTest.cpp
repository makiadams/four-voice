// Plays the whole synth offline and checks presets, undo, tempo sync and the window.
// Pass "sound" or "window" to run one half, and a folder to also save pictures of the window there.
#include "../Source/Plugin.cpp"
#include <iostream>

#include "SoundTest.h"

int main (int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    auto scratch = juce::File::createTempFile ("fourvoice"); Presets::folder() = scratch;
    // Two halves that can run side by side: "sound" and "window". With neither, both run.
    const juce::StringArray want (argv + 1, argc - 1); const bool doSound = ! want.contains ("window"), doWindow = ! want.contains ("sound");
    juce::File shots; for (const auto& a : want) if (a != "sound" && a != "window") shots = juce::File (a); const bool pictures = shots != juce::File();
    if (doSound) { soundChecks();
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
    for (int w = 0; w < waves::count; ++w) for (float bend : { 0.0f, 1.0f }) {
      auto p = plain(); p->set ("wave", (float) w / (float) (waves::count - 1)); p->set ("pd", bend); p->set ("cutoff", 1);
      const int held = w == waves::bowed ? 220500 : 44100;   // its two strings beat slowly, so listen for longer
      auto x = play (*p, { { 0, Midi::noteOn (1, 69, loud) }, { held, Midi::noteOff (1, 69) } }, held + 88200);
      const double off = cents (x, 16000, (size_t) held, 440); const float level = peak (x, 22050, 44100);
      check (std::abs (off) <= 4 && level > 0.04f && level < 0.5f && peak (x, (size_t) held + 76000, (size_t) held + 88000) < 0.0001f, juce::String (waves::name[w]) + " at bend " + juce::String (bend, 0) + " is in tune, a sensible level, and stops (" + juce::String (off, 0) + " cents, " + juce::String (level, 2) + ")"); }
    { auto p = plain(); p->set ("wave", 1.0f / (float) (waves::count - 1)); p->set ("cutoff", 0.3f); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 22528);
      const float before = kink (x, 15000, 22000); p->set ("wave", 2.0f / (float) (waves::count - 1)); auto y = play (*p, {}, 8192); check (kink (y, 1, 2000) < before * 3.0f, "changing wave mid-note doesn't click (" + juce::String (kink (y, 1, 2000) / before, 2) + "x normal movement)"); }
    { // Strum: four notes at once should start one after another, each keeping its length, even if let go early.
      auto starts = [&] (Processor& p, int length, Host* host) { std::vector<std::pair<int, Midi>> e; for (int i = 0; i < 4; ++i) { e.push_back ({ 0, Midi::noteOn (1, 57 + i, loud) }); e.push_back ({ length, Midi::noteOff (1, 57 + i) }); }
          std::array<int, 4> first { -1, -1, -1, -1 }; juce::AudioBuffer<float> audio (2, 64); for (int at = 0; at < 88200; at += 64) { juce::MidiBuffer m; for (auto& [t, x] : e) if (t >= at && t < at + 64) m.addEvent (x, t - at); if (host) host->beat = at / 44100.0 * 2; p.processBlock (audio, m);
              for (int v = 0; v < 4; ++v) if (first[(size_t) v] < 0 && p.voice (v).envLevel > 0) first[(size_t) v] = at; } bool quiet = true; for (int v = 0; v < 4; ++v) quiet = quiet && ! p.voice (v).isVoiceActive(); first[0] += quiet ? 0 : 100000; return first; };
      auto p = plain(); auto a = starts (*p, 8820, nullptr); check (a[0] < 130 && a[3] < 130, "without strum a chord starts together and stops");
      p = plain(); p->set ("strum", 0.5f); a = starts (*p, 1000, nullptr); check (a[0] < 130 && std::abs (a[1] - 4410) < 130 && std::abs (a[2] - 8820) < 130 && std::abs (a[3] - 13230) < 130, "strum spaces a short chord out evenly, then it stops");
      Host host; p = plain(); p->setPlayHead (&host); p->set ("sync", 1); p->set ("strum", 0.5f); a = starts (*p, 8820, &host); check (std::abs (a[1] - 5512) < 130 && std::abs (a[3] - 16537) < 130, "with sync on it lands on 1/16 notes"); p->setPlayHead (nullptr); }
    { auto at = [&] (float snap, size_t from) { auto p = plain(); p->set ("snap", snap); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 22528); return pitch (x, from, from + 1400); };
      check (at (1.0f, 300) > 330 && at (0.0f, 600) < 180 && std::abs (at (1.0f, 15000) - 220) < 3 && std::abs (at (0.0f, 15000) - 220) < 3, "snap drops or pops into the right pitch"); }
    { auto p = plain(); for (float solid : { 0.01f, 0.4f, 0.7f, 1.0f }) { p->set ("material", solid); p->set ("r", 0); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) }, { 11025, Midi::noteOff (1, 57) } }, 88200);
        check (peak (x, 200, 11025) > 0.02f && peak (x, 200, 11025) < 0.7f && peak (x, 80000, 88000) < 0.0001f, "material " + juce::String (juce::roundToInt (solid * 100)) + "% rings and dies away"); } }
    { Host host; auto p = plain(); p->setPlayHead (&host); p->set ("chaos", 1); p->set ("grid", 0.75f); int seen = 0, off = 0; juce::AudioBuffer<float> audio (2, 1); int n = 0;
      for (int at = 0; at < 441000; ++at) { host.beat = at / 44100.0 * 2; juce::MidiBuffer m; p->processBlock (audio, m); if (p->rack.events != seen) { seen = p->rack.events; ++n; const double into = std::fmod (host.beat * 4 + 0.01, 1.0); if (into > 0.02) ++off; } }
      check (n > 10 && off == 0, "with the grid on, chaos only strikes on 1/16 notes (" + juce::String (n) + " times)"); p->setPlayHead (nullptr); }
    { // Width and spray must widen one voice, and leave the mono sum alone.
      for (auto [mix, width, name] : { std::tuple { "chMix", "chWidth", "chorus width" }, { "flMix", "flWidth", "flanger width" }, { "gMix", "gSpray", "grain spray" } }) {
        auto run = [&, mix = mix, width = width] (float w) { auto p = plain(); p->set (mix, 0.8f); p->set (width, w); juce::AudioBuffer<float> audio (2, 512); double side = 0, mid = 0; std::vector<float> mono; play (*p, {}, 88064);   // let the reverb empty first
            for (int b = 0; b < 170; ++b) { juce::MidiBuffer m; if (b == 0) m.addEvent (Midi::noteOn (1, 57, loud), 0); p->processBlock (audio, m); for (int i = 0; i < 512; ++i) { const float l = audio.getSample (0, i), r = audio.getSample (1, i); side += (l - r) * (l - r); mid += (l + r) * (l + r); mono.push_back (l + r); } }
            return std::pair { std::sqrt (side / mid), mono }; };
        const auto none = run (0), full = run (1); float change = 0; for (size_t i = 0; i < none.second.size(); ++i) change = juce::jmax (change, std::abs (none.second[i] - full.second[i]));
        check (none.first < 0.001 && full.first > 0.15 && change < 0.0001f, juce::String (name) + ": one note goes from mono to wide (" + juce::String (full.first, 2) + ") and nothing is lost in mono"); } }
    check (std::abs (division::seconds (0.8f, 120, 0, 1) - 0.5f) < 0.001f && std::abs (division::seconds (0.8f, 120, 1, 1) - 0.375f) < 0.001f && std::abs (division::seconds (0.8f, 120, 2, 1) - 0.25f) < 0.001f
           && std::abs (division::seconds (0.8f, 120, 3, 1) - 1.0f / 6) < 0.001f && std::abs (division::seconds (0.8f, 120, 3, 0) - 0.5f) < 0.001f, "decoupled echoes land on 1/4, 1/8d, 1/8 and 1/8t");
    { auto place = juce::File::createTempFile ("fv"); place.createDirectory(); auto old = place.getChildFile ("Four Voice v07"); old.createDirectory(); old.getChildFile ("Mine.fourvoice").replaceWithText ("<FourVoicePreset version=\"7\"><PARAM id=\"vol\" value=\"0.33\"/></FourVoicePreset>");
      Presets::folder() = place.getChildFile ("Four Voice v08"); auto p = fresh(); Presets presets (*p); const auto* mine = presets.findUser ("mine");
      check (mine != nullptr && presets.load (*mine) && std::abs (p->state.getParameter ("vol")->getValue() - 0.33f) < 0.001f && p->state.getParameter ("wave")->getValue() == 0 && old.getChildFile ("Mine.fourvoice").existsAsFile(), "v07 presets come across, and the originals stay");
      place.deleteRecursively(); Presets::folder() = scratch; }
    { auto p = fresh(); auto& rng = juce::Random::getSystemRandom(); bool ok = true;
      for (int i = 0; i < 40; ++i) { p->randomise(); p->set ("chaos", rng.nextFloat()); p->set ("sync", (float) (i % 2)); p->set ("follow", i % 5 == 0 ? 1.0f : 0.0f); p->set ("order", (float) (i % 6) / 5); if (i % 4 == 3) for (int l = 0; l < sec::count; ++l) p->setLocked (l, rng.nextBool());
        for (float s : play (*p, { { 0, Midi::noteOn (1, 40 + i, loud) }, { 300, Midi::noteOn (1, 47 + i, loud) }, { 9000, Midi::allNotesOff (1) } }, 22050)) ok = ok && std::isfinite (s) && std::abs (s) < 2.0f; }
      check (ok, "40 random sounds stay within range"); }
    { auto p = fresh(); Presets presets (*p); check (presets.current().name == "01 init" && ! presets.changed(), "starts on an unchanged 01 init");
      p->randomise(); p->set ("chaos", 0.7f); p->set ("cutoffMod", 0.7f); check (presets.changed(), "changes are noticed");
      const auto want = p->snapshot().values; check (presets.save ("Night Laser") && ! presets.changed(), "a preset saves");
      presets.load (presets.items[0]); check (presets.current().name == "01 init" && ! presets.changed(), "a factory preset loads");
      auto other = fresh(); Presets reopened (*other); check (reopened.findUser ("night laser") != nullptr, "another copy of the plugin sees it");
      reopened.load (*reopened.findUser ("night laser")); const auto got = other->snapshot().values; bool same = true;
      for (size_t i = 0; i < want.size(); ++i) if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p->getParameters()[(int) i]); p->counts (q->getParameterID())) same = same && std::abs (want[i] - got[i]) < 0.0005f; check (same, "and it comes back exactly");
      juce::MemoryBlock song; other->getStateInformation (song); auto third = fresh(); third->setStateInformation (song.getData(), (int) song.getSize()); Presets p3 (*third);
      check (p3.current().name == "Night Laser" && ! p3.changed(), "a saved song remembers the sound and preset");
      p->remember(); presets.load (presets.items[2]); p->undo(); check (presets.current().name == "01 init" && ! presets.changed(), "undo brings back the sound and its name");
      scratch.getChildFile ("broken.fourvoice").replaceWithText ("nope"); presets.refresh(); check (! presets.load (*presets.findUser ("broken")), "a damaged file is refused"); scratch.getChildFile ("broken.fourvoice").deleteFile(); }
    }
    if (doWindow) { auto p = fresh(); std::unique_ptr<juce::AudioProcessorEditor> window (p->createEditor()); auto& t = dynamic_cast<Editor*> (window.get())->terminal;
      auto shoot = [&] (const char* name) {
          if (! pictures) return;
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
      play (*p, { { 0, Midi::noteOn (1, 45, loud) }, { 20, Midi::noteOn (1, 52, loud) }, { 40, Midi::noteOn (1, 57, loud) }, { 60, Midi::noteOn (1, 64, loud) } }, 4096); t.show (2); shoot ("1-init");
      auto value = [&] (const char* id) { return p->state.getParameter (id)->getValue(); };
      t.command ("color amber"); t.command ("spread 100"); t.command ("shimmer 80"); t.command ("cutoff 800"); t.command ("cutoff mod 30"); t.command ("mod decay 300"); t.command ("echo mix 40"); t.command ("drift rate 20"); t.command ("flanger 60"); t.command ("sync");
      check (std::abs (value ("spread") - 1) < 0.001f && std::abs (value ("shimmer") - 0.8f) < 0.001f && std::abs (p->state.getRawParameterValue ("cutoff")->load() - 800) < 1 && std::abs (value ("cutoffMod") - 0.65f) < 0.001f
             && std::abs (p->state.getRawParameterValue ("md")->load() - 0.3f) < 0.001f && std::abs (value ("dMix") - 0.4f) < 0.001f && std::abs (value ("speed") - 0.2f) < 0.001f && std::abs (value ("flMix") - 0.6f) < 0.001f && value ("sync") > 0.5f, "typed commands");
      t.command ("wave bowed"); t.command ("grid 1/16"); t.command ("snap -40"); t.command ("decouple 50"); t.command ("strum 30"); t.command ("order skip"); t.command ("resonance 20"); t.command ("bend lfo -30"); t.command ("lfo rate 75");
      auto wave = [&] (const char* id) { return juce::roundToInt (value (id) * (float) (waves::count - 1)); };
      check (wave ("wave") == waves::bowed && std::abs (value ("grid") - 0.75f) < 0.001f && std::abs (value ("snap") - 0.3f) < 0.001f && std::abs (value ("dSplit") - 0.5f) < 0.001f && std::abs (value ("strum") - 0.3f) < 0.001f
             && t.chosenOrder() == order::skip && std::abs (value ("reso") - 0.2f) < 0.001f && std::abs (value ("pdLfo") - 0.35f) < 0.001f && std::abs (value ("lfoRate") - 0.75f) < 0.001f, "typed commands for the new controls");
      t.waveNext.onClick(); check (wave ("wave") == waves::glass, "the wave arrows step through the waves"); t.waveBack.onClick();
      t.command ("wave 2 glass"); check (! p->isLocked (sec::sound) && wave ("wave_2") == waves::glass && wave ("wave_3") == waves::bowed && t.waveName.getButtonText() == "glass", "a wave for one voice unlocks sound and shows that voice"); t.undo.onClick(); t.flip (0);
      t.command ("mix 20"); check (t.message.startsWith ("which one?"), "unclear commands ask"); t.show (5); shoot ("2-amber");
      check (t.prompt.getText().isEmpty(), "the prompt clears after a command");
      // Drag cutoff, pressing and releasing Shift on the way.
      auto* bar = t.findBar ("cutoff"); auto source = juce::Desktop::getInstance().getMainMouseSource();
      auto event = [&] (float x, bool shift) { return juce::MouseEvent (source, { x, 5 }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0)), 1, 0, 0, 0, 0, bar, bar, juce::Time(), { 100, 5 }, juce::Time(), 1, true); };
      t.command ("cutoff 1000"); t.command ("cutoff mod 0"); t.command ("cutoff lfo 0"); t.flip (0); t.modUsed = false; bar->mouseDown (event (100, false)); bar->mouseDrag (event (117, false)); const float a = bar->value();
      bar->mouseDrag (event (117, true)); const bool still = std::abs (bar->value() - a) < 0.001f && std::abs (bar->mod()) < 0.001f;
      bar->mouseDrag (event (151, true)); const float m = bar->mod(), held = bar->value(); bar->mouseDrag (event (134, false)); const float b = bar->value(); bar->mouseUp (event (134, false));
      check (still && std::abs (a - 0.6f) < 0.002f && std::abs (m - 0.2f) < 0.002f && std::abs (held - a) < 0.001f && std::abs (b - 0.5f) < 0.002f && std::abs (bar->mod() - 0.2f) < 0.002f && t.modUsed, "Shift switches to mod and back mid-drag");
      // Effect tabs: a click opens, a drag sets, and neither a click nor a double-click changes the sound.
      auto on = [&] (Bar& target, float x, bool shift) { return juce::MouseEvent (source, { x, 30 }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0)), 1, 0, 0, 0, 0, &target, &target, juce::Time(), { 20, 30 }, juce::Time(), 1, true); };
      auto& drive = *t.tabs[0]; auto& echo = *t.tabs[5]; const auto steps = p->history.size(); const float mix = value ("dMix");
      echo.mouseDown (on (echo, 20, false)); echo.mouseUp (on (echo, 20, false)); echo.mouseDoubleClick (on (echo, 20, false));
      check (t.openEffect == 5 && t.findBar ("echo time")->isVisible() && t.sync.isVisible() && ! t.eqView.isVisible() && ! t.findBar ("chorus speed")->isVisible() && value ("dMix") == mix && p->history.size() == steps, "clicking a tab opens the effect and changes nothing else");
      t.command ("drive 0"); t.command ("fold 0"); t.show (5); const bool quiet = ! drive.running();
      drive.mouseDown (on (drive, 20, false)); drive.mouseDrag (on (drive, 105, false)); const float set = value ("drive"); drive.mouseDrag (on (drive, 105, true)); drive.mouseDrag (on (drive, 139, true)); drive.mouseUp (on (drive, 139, true));
      check (quiet && std::abs (set - 0.5f) < 0.002f && std::abs (drive.mod() - 0.2f) < 0.002f && std::abs (value ("drive") - 0.5f) < 0.002f && drive.running() && t.openEffect == 5, "dragging a tab sets it, Shift sets its mod, and the open effect stays open");
      // The squares switch effects on and off; the fader wakes them.
      { t.lamps[0]->onClick(); check (! drive.running() && std::abs (value ("drive") - 0.5f) < 0.002f, "the square switches an effect off and keeps its settings"); t.lamps[0]->onClick(); check (drive.running() && std::abs (value ("drive") - 0.5f) < 0.002f, "and back on");
        t.lamps[0]->onClick(); drive.mouseDown (on (drive, 20, false)); drive.mouseDrag (on (drive, 30, false)); drive.mouseUp (on (drive, 30, false)); check (drive.running(), "dragging its fader wakes it up");
        t.command ("flanger 0"); t.lamps[3]->onClick(); check (std::abs (value ("flMix") - 0.3f) < 0.001f && t.tabs[3]->running(), "one with nothing turned up starts at 30%"); t.command ("flanger 0"); check (! t.tabs[3]->running(), "and turning it to nothing is off"); }
      // Locks, and the voice you're looking at.
      { t.command ("cutoff 1000"); t.flip (0); const auto one = [&] (const char* id) { return p->state.getRawParameterValue (id)->load(); }; check (! t.pages[0]->isVisible(), "no numbers while a section is locked"); const auto corner = t.locks[0]->getBounds(); t.locks[0]->onClick(); check (t.pages[0]->isVisible() && t.pages[3]->getRight() <= corner.getX() && t.locks[0]->getBounds() == corner, "unlocking shows them to the left, and the lock stays put");
        t.pages[2]->onClick(); t.command ("cutoff 400"); check (std::abs (one ("cutoff_3") - 400) < 1 && std::abs (one ("cutoff") - 1000) < 1 && t.message.startsWith ("voice 3 "), "then a bar sets one voice"); t.pages[0]->onClick(); check (bar->text() == "1000 Hz", "and shows the one you pick");
        t.flip (1); t.pages[2]->onClick(); bar->mouseDown (event (100, true)); bar->mouseDrag (event (134, true)); bar->mouseUp (event (134, true)); check (std::abs (one ("cutoffLfo_3") - 0.2f) < 0.002f && one ("cutoffLfo") == 0 && one ("cutoffMod_3") == 0.2f * 0 + one ("cutoffMod_3"), "shift on the lfo page sets that voice's lfo amount");
        t.flip (0); check (std::abs (bar->mod() - one ("cutoffMod_3")) < 0.001f, "the envelope page shows its own amounts"); t.locks[0]->onClick(); check (p->isLocked (sec::sound) && std::abs (one ("cutoff") - 400) < 1 && std::abs (one ("cutoff_2") - 400) < 1, "locking copies it to all four"); t.undo.onClick(); t.aim(); check (! p->isLocked (sec::sound) && t.pages[0]->isVisible() && std::abs (one ("cutoff_2") - 1000) < 1, "undo opens it again");
        p->page[sec::sound] = 0; t.locks[0]->onClick(); auto* glide = t.findBar ("glide"); check (! glide->canMod() && ! t.findBar ("snap")->canMod(), "glide and snap can't be modulated"); }
      { t.follow.onClick(); check (value ("follow") > 0.5f && value ("sync") < 0.5f && t.findBar ("echo time")->text() == "same note", "follow note starts on the note and switches sync off"); t.sync.onClick(); check (value ("sync") > 0.5f && value ("follow") < 0.5f, "and sync switches it off"); t.sync.onClick(); t.command ("echo time 1"); check (t.findBar ("echo time")->text() == "1.0 ms", "echo time goes down to 1 ms"); t.command ("echo time 300"); }
      // EQ
      { t.command ("eq"); auto& q = t.eqView; check (q.isVisible() && ! t.eqTab.running() && t.eqTab.state() == "flat", "the eq starts flat"); auto press = [&] (juce::Point<float> at, juce::Point<float> start, bool alt) { return juce::MouseEvent (source, at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (alt ? juce::ModifierKeys::altModifier : 0)), 1, 0, 0, 0, 0, &q, &q, juce::Time(), start, juce::Time(), 1, true); };
        auto drag = [&] (int b, juce::Point<float> by, bool alt) { const auto a = q.point (b); q.mouseDown (press (a, a, alt)); q.mouseDrag (press (a + by, a, alt)); q.mouseUp (press (a + by, a, alt)); };
        p->set ("eqOn", 0); drag (1, { 60, -32 }, false); check (std::abs (q.band (1).db - 10) < 0.6f && q.band (1).hz > 400 && t.eqTab.running(), "dragging a square shapes the sound and wakes the eq"); drag (1, { 0, -60 }, true); check (q.band (1).q > 2.5f && std::abs (q.band (1).db - 10) < 0.6f, "option + drag sharpens it");
        drag (0, { 200, 0 }, false); drag (0, { 0, -60 }, true); check (q.band (0).slope == 2 && q.band (0).hz > 80, "a cut gets steeper"); const float cutAt = q.band (0).hz; q.choose (0); auto type = q.typeSpot().getCentre(); q.mouseDown (press (type, type, false)); q.mouseUp (press (type, type, false)); check (! q.band (0).cut && q.band (0).hz == cutAt, "clicking cut makes it a shelf");
        type = q.typeSpot().getCentre(); q.mouseDown (press (type, type, false)); q.mouseUp (press (type, type, false)); check (q.band (0).cut && q.band (0).slope == 2, "and back, with its slope remembered"); const auto mid = q.point (1); q.mouseDoubleClick (press (mid, mid, false)); check (q.band (1).db == 0, "double-click resets a square"); shoot ("8-eq"); }
      // Rainbow is a secret.
      { bool met = false; for (int i = 0; i < 12; ++i) { t.colourNext.onClick(); met = met || t.colourName == "rainbow"; } t.command ("help"); met = met || t.message.contains ("rainbow"); t.command ("color nope"); met = met || t.message.contains ("rainbow"); check (! met, "the arrows, help and hints keep quiet about rainbow");
        t.command ("rainbow"); check (t.colourName == "rainbow" && Terminal::setting ("color") == "rainbow", "typing it switches it on"); shoot ("9-rainbow"); juce::MemoryBlock song; p->getStateInformation (song); auto again = fresh(); again->setStateInformation (song.getData(), (int) song.getSize()); std::unique_ptr<juce::AudioProcessorEditor> other (again->createEditor()); check (dynamic_cast<Editor*> (other.get())->terminal.colourName == "rainbow", "and it's still on when the project comes back"); t.colourNext.onClick(); check (t.colourName == "bone" && ! t.sheet->rainbow, "an arrow leaves it"); t.command ("color amber"); }
      t.command ("grain size 40"); check (t.openEffect == 4 && t.findBar ("grain size")->isVisible(), "typing a control opens its effect");
      check (t.tag.find (t.findBar ("grain spray")->getBounds().getCentre()) == t.findBar ("grain spray") && t.tag.find (drive.getBounds().getCentre()) == &drive && t.tag.find (t.sync.getBounds().getCentre()) == nullptr, "drag mod only lands on what you can see");
      bool tidy = true;
      for (int l = 0; l < sec::count; ++l) p->setLocked (l, false); t.aim();
      for (int e = 0; e < 8; ++e) { t.show (e); std::vector<juce::Component*> seen; for (auto* c : t.getChildren()) if (c->isVisible() && c != &t.bubble && c != &t.guy && c != &t.tag && c != &t.rings) seen.push_back (c);
          for (size_t i = 0; i < seen.size(); ++i) { if (! t.getLocalBounds().contains (seen[i]->getBounds())) { tidy = false; std::cout << seen[i]->getTitle() << " is outside\n"; } for (size_t j = 0; j < i; ++j) if (auto ontop = [] (juce::Component* c) { return dynamic_cast<Lamp*> (c) != nullptr; }; ! ontop (seen[i]) && ! ontop (seen[j]) && seen[i] != &t.grid && seen[j] != &t.grid && seen[i]->getBounds().intersects (seen[j]->getBounds())) { tidy = false; std::cout << seen[i]->getTitle() << " overlaps " << seen[j]->getTitle() << "\n"; } } }
      check (tidy, "nothing overlaps, whichever effect is open");
      for (int l = 0; l < sec::count; ++l) p->setLocked (l, true);
      check (p->state.state.getProperty ("effect") == juce::var (7), "the open effect is remembered"); t.show (5); t.command ("drive 0"); t.command ("drive mod 0");
      // He reacts to notes: a nod as each one lands, and a look towards the voice that took it.
      { auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }; bool jumps = true, leans = true, settles = true; juce::Array<int> voices;
        for (int n : { 50, 55, 60, 65 }) { play (*p, { { 0, Midi::noteOn (1, n, loud) } }, 512); float top = 0; for (int i = 0; i < 8; ++i) { wait (15); top = juce::jmax (top, t.guy.nod); } jumps = jumps && top > 0.6f; wait (600);
            const int v = p->synth.shared.lastVoice.load(); voices.addIfNotAlreadyThere (v); settles = settles && t.guy.nod == 0; leans = leans && t.guy.gaze == (v < 2 ? -1 : 1); if (n == 60) { play (*p, { { 0, Midi::noteOn (1, 62, loud) } }, 512); wait (45); shoot ("6-nod"); } }
        check (jumps && settles, "he nods at every note and comes back up"); check (leans && voices.size() > 2, "he looks towards the voice that played");
        auto neutral = [&t] { return t.guy.gaze == 0 && t.guy.drop == 0 && ! t.guy.asleep; };
        play (*p, { { 0, Midi::allNotesOff (1) } }, 512); wait (150); bool rests = neutral(), looks = true;    // the host ends every note at once
        play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 512); wait (600); looks = t.guy.gaze != 0; play (*p, { { 0, Midi::noteOff (1, 57) } }, 512); wait (150); rests = rests && neutral();
        check (looks && rests, "he goes back to neutral, awake, when the keys are let go"); }
      { bool still = true; int lit = 0; juce::Array<int> steps; for (int i = 0; i < 24; ++i) { t.guy.update (i < 4, i % 4, false); steps.addIfNotAlreadyThere (t.guy.drop); const auto shot = t.guy.createComponentSnapshot (t.guy.getLocalBounds(), true, 1.0f);
            for (int y = 9; y < shot.getHeight(); ++y) for (int x = 6; x < shot.getWidth(); ++x) if (shot.getPixelAt (x, y).getFloatAlpha() > 0.5f) { ++lit; if (x % 3 == 2 || y % 3 == 2) still = false; } }
        std::printf ("      grid: %d solid pixels, %d steps, %s\n", lit, steps.size(), still ? "none off it" : "some off it");
        check (still && lit > 1000 && steps.size() == 3, "his dots stay on their grid while he nods"); }
      if (pictures) for (const bool sleeping : { false, true }) {    // a close look at him awake and asleep
          t.guy.update (false, -1, sleeping); auto file = shots.getChildFile (sleeping ? "7-asleep.png" : "7-awake.png"); file.deleteFile(); juce::FileOutputStream out (file);
          juce::PNGImageFormat().writeImageToStream (t.guy.createComponentSnapshot (t.guy.getLocalBounds(), true, 5.0f), out);
          if (! sleeping) { t.guy.shut = true; auto blink = shots.getChildFile ("7-blink.png"); blink.deleteFile(); juce::FileOutputStream shut (blink); juce::PNGImageFormat().writeImageToStream (t.guy.createComponentSnapshot (t.guy.getLocalBounds(), true, 5.0f), shut); } }
      // Use the menu the way a click does.
      auto pick = [&] (const char* text) { for (auto* row : t.menu.rows) if (row->text.trim() == text) { auto f = row->action; f(); juce::MessageManager::getInstance()->runDispatchLoopUntil (100); return; } };
      t.openMenu (false); pick ("06 pluck"); check (t.presets.current().name == "06 pluck" && ! t.menu.isVisible(), "picking a preset in the menu loads it");
      t.openMenu (false); pick ("save as new..."); check (t.menu.isVisible() && t.menu.naming, "save as new asks for a name"); t.closeMenu(); t.undo.onClick();
      t.openMenu (false); shoot ("3-menu"); t.openMenu (true); shoot ("4-save"); t.closeMenu();
      t.command ("chaos 90"); t.command ("bits 50"); t.command ("color ice"); window->setSize (700, 700 * deskHeight / deskWidth); shoot ("5-small");
      int longest = 0; for (const auto& q : quips::all()) for (const auto& line : q.second) longest = juce::jmax (longest, line.length()); check (longest < 32, "every quip fits the bubble");
      bool fair = true, all = true;
      for (const auto& [about, lines] : quips::all()) { juce::StringArray said; for (int i = 0; i < 400; ++i) { const auto l = quips::next (about); for (int back = 1; back <= juce::jmin (i, lines.size() / 2); ++back) fair = fair && said[i - back] != l; said.add (l); } for (const auto& l : lines) all = all && said.contains (l); }
      check (fair && all, "he says everything, and doesn't repeat himself too soon"); }
    scratch.deleteRecursively();
    std::cout << failures << " failed" << std::endl; return failures;
}
