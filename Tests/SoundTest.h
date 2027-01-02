// Helpers for playing the synth offline, and checks for what v08 added to the sound. Included by PluginTest.cpp.
#pragma once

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
static double cents (const std::vector<float>& x, size_t a, size_t b, double hz) {   // how far the strongest tone near hz is from it
    double best = 0, off = 99;
    for (int c = -60; c <= 60; c += 2) {
        const double w = juce::MathConstants<double>::twoPi * hz * std::exp2 (c / 1200.0) / 44100; double re = 0, im = 0;
        for (size_t i = a; i < b; ++i) { const double window = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) (i - a) / (double) (b - a)); re += x[i] * window * std::cos (w * (double) i); im += x[i] * window * std::sin (w * (double) i); }
        if (re * re + im * im > best) { best = re * re + im * im; off = c; }
    }
    return off;
}
static float kink (const std::vector<float>& x, size_t a, size_t b) { float m = 0; for (size_t i = a; i < b; ++i) m = juce::jmax (m, std::abs (x[i] - x[i - 1])); return m; }
using Midi = juce::MidiMessage; using Events = std::vector<std::pair<int, Midi>>;
static const juce::uint8 loud = 100;
static std::unique_ptr<Processor> fresh (double rate = 44100) { auto p = std::make_unique<Processor>(); p->setRateAndBufferSizeDetails (rate, 512); p->prepareToPlay (rate, 512); return p; }
static std::unique_ptr<Processor> plain() { auto p = fresh(); p->set ("rMix", 0); p->set ("spread", 0); return p; }
static double loudness (const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += x[i] * x[i]; return 10 * std::log10 (s / (double) (b - a) + 1e-12); }
// The loudest thing above 2 kHz: where clicks live and low notes don't.
static float ticks (const std::vector<float>& x, size_t a, size_t b) {
    float s[4][2] {}, top = 0; eq::Stage stage[4]; eq::Band cut; cut.hz = 2000; cut.cut = true; cut.slope = 2; const int n = eq::design (cut, 0, 44100, stage);
    for (size_t i = a > 4000 ? a - 4000 : 0; i < b; ++i) { float y = x[i]; for (int k = 0; k < n; ++k) y = stage[k].run (y, s[k]); if (i >= a) top = juce::jmax (top, std::abs (y)); }
    return top;
}
static double tone (const std::vector<float>& x, size_t a, size_t b, double hz) {    // how much of one frequency, in dB
    double re = 0, im = 0; for (size_t i = a; i < b; ++i) { const double w = 0.5 - 0.5 * std::cos (6.283185307 * (double) (i - a) / (double) (b - a)), t = 6.283185307 * hz * (double) i / 44100; re += x[i] * w * std::cos (t); im += x[i] * w * std::sin (t); }
    return 10 * std::log10 ((re * re + im * im) / std::pow ((double) (b - a) / 4, 2) + 1e-14);
}

static void soundChecks() {
    auto text = [] (double v, int places = 1) { return juce::String (v, places); };
    auto taken = [] (Processor& p, int note, int channel = 1, bool lift = true) { play (p, { { 0, Midi::noteOn (channel, note, loud) } }, 512); const int v = p.synth.shared.lastVoice; if (lift) play (p, { { 0, Midi::noteOff (channel, note) } }, 2048); return v + 1; };

    // ---- voice order ----
    { const char* want[] = { "123412341234", "432143214321", "123432123432", "132413241324", "", "123412341234" };
      for (int o = 0; o < order::count; ++o) { auto p = plain(); p->set ("order", (float) o / 5); p->set ("r", 0.6f); juce::String got; for (int i = 0; i < (o == order::random ? 200 : 12); ++i) got << taken (*p, 50 + i % 24);
        if (o != order::random) { check (got == want[o], juce::String ("order ") + order::name[o] + ", with every note still ringing: " + got); continue; }
        bool twice = false; int n[4] {}; for (int i = 0; i < got.length(); ++i) { ++n[got[i] - '1']; twice = twice || (i > 0 && got[i] == got[i - 1]); }
        check (! twice && *std::min_element (n, n + 4) > 25, "order random: uses all four and never the same twice running"); } }
    { auto p = plain(); juce::String got; got << taken (*p, 40, 1, false); for (int i = 0; i < 8; ++i) got << taken (*p, 50 + i); check (got == "123423423", "a held note keeps its voice while the others take turns: " + got);
      got.clear(); for (int i = 0; i < 3; ++i) taken (*p, 60 + i, 1, false); got << taken (*p, 70, 1, false); check (got.isNotEmpty() && p->held == 4, "a fifth held note takes one over"); }
    { auto p = plain(); p->set ("order", 1); play (*p, { { 0, Midi::noteOn (1, 64, loud) }, { 0, Midi::noteOn (1, 48, loud) }, { 0, Midi::noteOn (1, 71, loud) }, { 0, Midi::noteOn (1, 55, loud) } }, 512);
      auto note = [&] (int v) { return p->voice (v).getCurrentlyPlayingNote(); }; check (note (0) == 48 && note (1) == 55 && note (2) == 64 && note (3) == 71, "by pitch: a chord goes lowest to highest");
      play (*p, { { 0, Midi::allNotesOff (1) }, { 1, Midi::noteOn (1, 72, loud) }, { 1, Midi::noteOn (1, 50, loud) }, { 1, Midi::noteOn (1, 66, loud) } }, 512); check (note (0) == 50 && note (1) == 66 && note (2) == 72, "by pitch: the next chord too, straight after");
      p = plain(); p->set ("order", 1); for (int n : { 48, 55, 64, 71 }) play (*p, { { 0, Midi::noteOn (1, n, loud) } }, 128 * 4); check (note (0) == 48 && note (3) == 71, "by pitch: played by hand, a few ms apart"); }

    // ---- cutting a ringing voice off ----
    { float worst = -200; juce::String where;
      for (int w : { (int) waves::sine, (int) waves::triangle }) for (int n : { 24, 31, 40, 57 }) for (int at : { 9000, 9113, 9257, 9401, 9533 }) {
        auto p = plain(); p->set ("wave", (float) w / (waves::count - 1)); p->set ("cutoff", 0.3f); p->set ("r", 0.9f); p->set ("a", 0.1f); Events e { { 0, Midi::noteOn (1, n, loud) }, { 4000, Midi::noteOff (1, n) } };
        for (int i = 1; i < 4; ++i) { e.push_back ({ 4100 + i * 10, Midi::noteOn (1, 100, (juce::uint8) 1) }); e.push_back ({ 4105 + i * 10, Midi::noteOff (1, 100) }); } e.push_back ({ at, Midi::noteOn (1, n + 3, loud) });
        auto x = play (*p, e, 14000); const float db = 20 * std::log10 (ticks (x, 8800, 11000) / peak (x, 7000, 9000)); if (db > worst) { worst = db; where = juce::String (waves::name[w]) + " " + juce::String (n); } }
      check (worst < -46, "cutting off a ringing low note doesn't click (worst " + text (worst) + " dB, " + where + ")"); }
    { auto p = plain(); p->set ("dMix", 0.6f); p->set ("dCross", 0); p->set ("dFeed", 0.6f); p->set ("r", 0); for (int i = 0; i < 4; ++i) taken (*p, 57); auto x = play (*p, { { 0, Midi::noteOn (1, 57, (juce::uint8) 1) } }, 30000);
      check (peak (x, 5000, 30000) > 0.02f, "its echoes keep ringing"); }

    // ---- material ----
    { auto ring = [&] (float s, float r) { auto p = plain(); p->set ("material", 0.9f); p->set ("d", 0.1f); p->set ("s", s); p->set ("r", r); return play (*p, { { 0, Midi::noteOn (1, 48, loud) }, { 132300, Midi::noteOff (1, 48) } }, 220500); };
      auto full = ring (1, 0.1f), half = ring (0.5f, 0.1f), none = ring (0, 0.1f), slow = ring (1, 0.6f);
      check (loudness (full, 110000, 130000) > -33 && std::abs (loudness (full, 110000, 130000) - loudness (half, 110000, 130000) - 6) < 0.5 && peak (none, 60000, 130000) < 0.0001f, "material holds at the sustain level (" + text (loudness (full, 110000, 130000)) + " dB, half " + text (loudness (half, 110000, 130000)) + ", none silent)");
      check (peak (full, 140000, 150000) < 0.0001f && loudness (slow, 150000, 160000) > -40, "and lets go with the release"); }

    // ---- kill tails, automated ----
    { auto p = fresh(); p->set ("dMix", 1); p->set ("dFeed", 1); p->set ("rSize", 1); play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 44100); p->set ("kill", 1); play (*p, {}, 512); auto x = play (*p, {}, 22528);
      check (peak (x, 0, x.size()) < 0.0001f && p->held == 0, "automated kill cuts everything, held notes too"); x = play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 22528); check (peak (x, 10000, 22000) > 0.05f, "once: notes play while it stays on");
      p->set ("kill", 0); x = play (*p, {}, 10240); check (peak (x, 0, 10000) > 0.05f, "switching off does nothing"); p->set ("kill", 1); play (*p, {}, 512); check (peak (play (*p, {}, 10240), 0, 10000) < 0.0001f, "and on again cuts again");
      auto a = fresh(), b = fresh(); for (auto* q : { a.get(), b.get() }) play (*q, { { 0, Midi::noteOn (1, 57, loud) } }, 22528); a->killRequested = true; b->set ("kill", 1); check (play (*a, {}, 2048) == play (*b, {}, 2048), "exactly like the button"); }

    // ---- MPE ----
    { auto p = plain(); auto hz = [&] (int v) { return p->voice (v).note.pitch; }; auto at = [] (int n) { return (float) Midi::getMidiNoteInHertz (n); };
      play (*p, { { 0, Midi::noteOn (2, 57, loud) }, { 0, Midi::noteOn (3, 60, loud) } }, 4096); play (*p, { { 0, Midi::pitchWheel (3, 8192 + 8192 / 48 * 7) } }, 22528);
      check (std::abs (hz (0) - at (57)) < 0.1f && std::abs (hz (1) / at (67) - 1) < 0.002f, "a curve drawn on one note bends only that note");
      play (*p, { { 0, Midi::noteOff (3, 60) }, { 1, Midi::pitchWheel (3, 8192) } }, 2048); check (std::abs (hz (1) / at (67) - 1) < 0.002f, "and stays put when the note is let go");
      play (*p, { { 0, Midi::pitchWheel (4, 8192 + 8192 / 48 * 12) }, { 1, Midi::noteOn (4, 48, loud) } }, 512); check (std::abs (hz (2) / at (60) - 1) < 0.003f, "a note can start already bent");
      play (*p, { { 0, Midi::pitchWheel (1, 16383) } }, 22528); check (std::abs (hz (0) / at (59) - 1) < 0.001f, "the main wheel moves every note two semitones"); check (p->supportsMPE(), "it tells the host it can do MPE"); }

    // ---- LFO ----
    { Host host; auto p = plain(); p->setPlayHead (&host); p->set ("cutoffLfo", 0.9f); p->set ("lfoRate", 0.5f); Events e { { 0, Midi::noteOn (1, 57, loud) }, { 11000, Midi::noteOn (1, 64, loud) } };
      play (*p, e, 20480, &host); const bool together = p->voice (0).lfoTrace == p->voice (1).lfoTrace; p->setLocked (sec::mod, false); play (*p, { { 0, Midi::allNotesOff (1) } }, 2048, &host); play (*p, e, 20480, &host);
      float apart = 0; for (size_t i = 0; i < 512; ++i) apart = juce::jmax (apart, std::abs (p->voice (2).lfoTrace[i] - p->voice (3).lfoTrace[i])); check (together && apart > 0.1f, "one LFO for everyone when locked, each note its own when not"); p->setPlayHead (nullptr); }
    { Host host; auto p = plain(); p->setPlayHead (&host); p->set ("lfoShape", 0.75f); p->set ("lfoRate", 0.5f); play (*p, {}, 512 * 20, &host); int flips = 0; float before = 1; for (int i = 0; i < 44100 * 4; i += 64) { juce::AudioBuffer<float> a (2, 64); juce::MidiBuffer m; host.beat = i / 44100.0 * 2; p->processBlock (a, m); const float now = p->synth.shared.lfo[0]; if (now != before) ++flips; before = now; }
      check (flips >= 15 && flips <= 16, "synced to 1/4 at 120 bpm it turns over 8 times in 4 s"); p->setPlayHead (nullptr); }
    { auto p = plain(); p->set ("lfoFade", 0.63f); play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 512); float early = 0, late = 0; for (int b = 0; b < 200; ++b) { play (*p, {}, 512); for (float l : p->voice (0).lfoTrace) (b < 10 ? early : late) = juce::jmax (b < 10 ? early : late, std::abs (l)); } check (early < 0.2f && late > 0.9f, "fade in brings it up over a second"); }
    for (int shape = 0; shape < squish::shapes; ++shape) { auto p = plain(); p->set ("wave", 1.0f / 7); p->set ("cutoff", 0.3f); p->set ("lfoSync", 0); p->set ("lfoRate", 0.55f); p->set ("lfoShape", (float) shape / 4); p->set ("dMix", 0.3f); for (auto* id : { "volLfo", "dMixLfo", "spreadLfo" }) p->set (id, 0.75f);
      auto x = play (*p, { { 0, Midi::noteOn (1, 40, loud) } }, 88064); const float db = 20 * std::log10 (ticks (x, 20000, 88000) / peak (x, 20000, 88000)); check (db < -30, juce::String ("LFO ") + squish::shapeName[shape] + " on volume, echo and spread: no harsh clicks (" + text (db) + " dB)"); }

    // ---- EQ ----
    { auto run = [] (const eq::Bands& bands, float hz, float rate) { eq::Eq e; for (int i = 0; i < 4; ++i) e.want[i] = bands[i]; e.jump(); double in = 0, out = 0; const int n = (int) rate; for (int i = 0; i < n; ++i) { float l = 0.1f * (float) std::sin (6.283185307 * hz * i / rate), r = l; const float d = l; e.process (l, r, 1, rate); if (i > n / 2) { in += d * d; out += l * l; } } return 10 * std::log10 (out / in); };
      float off = 0; for (float rate : { 44100.0f, 96000.0f }) for (int c = 0; c < 6; ++c) { eq::Bands b { { 20, 0, 1, 0, true }, { 280, 0, 1 }, { 1800, 0, 1 }, { 8000, 0, 1 } };
        if (c == 0) { b[0].hz = 200; } if (c == 1) { b[0].hz = 200; b[0].slope = 2; } if (c == 2) { b[0].cut = false; b[0].hz = 200; b[0].db = 9; b[0].q = 2; } if (c == 3) { b[1].db = 12; b[1].q = 6; b[2].db = -9; } if (c == 4) { b[3].db = 8; b[3].q = 0.5f; } if (c == 5) { b[3].cut = true; b[3].hz = 2000; b[3].slope = 1; }
        for (float hz : { 50.0f, 150.0f, 280.0f, 900.0f, 1800.0f, 6000.0f, 12000.0f }) { const float want = eq::curve (b, hz, rate); if (want > -60) off = juce::jmax (off, (float) std::abs (want - run (b, hz, rate))); } }
      check (off < 0.15f, "the EQ does exactly what its curve shows (within " + text (off, 2) + " dB)");
      eq::Bands steep { { 1000, 0, 1, 2, true }, {}, {}, { 8000 } }; check (std::abs (eq::curve (steep, 500, 44100) - eq::curve (steep, 250, 44100) - 48) < 1.5f && std::abs (eq::curve (steep, 1000, 44100) + 3) < 0.1f, "a 48 dB slope falls 48 dB per octave, 3 dB down at its handle"); }
    { auto a = plain(), b = plain(); b->set ("eqOn", 0); Events e { { 0, Midi::noteOn (1, 57, loud) } }; check (play (*a, e, 22528) == play (*b, e, 22528), "a flat EQ changes nothing at all");
      auto p = plain(); p->set ("wave", 1.0f / 7); p->set ("cutoff", 0.3f); auto x = play (*p, { { 0, Midi::noteOn (1, 40, loud) } }, 22528); float worst = -200;
      for (auto [id, v] : { std::pair { "eq1Hz", 0.35f }, { "eq1Slope", 1.0f }, { "eq1Cut", 0.0f }, { "eq1Db", 1.0f }, { "eq4Cut", 1.0f }, { "eq4Hz", 0.5f }, { "eq2Db", 0.9f }, { "eqOn", 0.0f }, { "eqOn", 1.0f } }) { p->set (id, v); const auto y = play (*p, {}, 8192); const size_t from = x.size(); x.insert (x.end(), y.begin(), y.end()); worst = juce::jmax (worst, 20 * std::log10 (ticks (x, from, x.size()) / peak (x, from - 4096, x.size()))); }
      check (worst < -36, "moving, swapping and switching it doesn't click (" + text (worst) + " dB)"); }

    // ---- echo down to 1 ms ----
    { bool safe = true; float top = 0, steady = 0; juce::String longest;
      for (double rate : { 44100.0, 96000.0 }) for (float ms : { 1.0f, 1.7f, 3.3f, 7.1f, 12.0f, 17.0f, 19.0f, 21.0f }) for (float cross : { 0.0f, 0.5f }) { auto p = fresh (rate); p->set ("rMix", 0); p->set ("dMix", 1); p->set ("dFeed", 1); p->set ("dCross", cross); p->set ("dTime", echo::position (ms / 1000)); p->set ("r", 0); p->prepareToPlay (rate, 512);
        auto x = play (*p, { { 0, Midi::noteOn (1, 45, loud) }, { 22050, Midi::noteOff (1, 45) } }, 44100 * 4); for (float s : x) safe = safe && std::isfinite (s); if (ms < 20) top = juce::jmax (top, peak (x, 0, x.size()));
        const double fell = loudness (x, 40000, 50000) - loudness (x, 160000, 170000); if (ms < 15) steady = juce::jmax (steady, (float) fell); if (fell < -4) safe = false; }
      check (safe && top < 1.0f, "full feedback under 20 ms never runs away (peak " + text (top, 2) + " of 2)"); check (steady < 30, "and rings for seconds (falls at most " + text (steady) + " dB in 2.7 s)");
      auto p = plain(); p->set ("dMix", 0.7f); p->set ("dFeed", 0.9f); p->set ("dCross", 0); p->set ("dTime", echo::position (0.0025f)); p->set ("r", 0); p->prepareToPlay (44100, 512); auto x = play (*p, { { 0, Midi::noteOn (1, 33, loud) }, { 4410, Midi::noteOff (1, 33) } }, 44100);
      check (std::abs (cents (x, 10000, 40000, 400)) <= 4, "2.5 ms rings at 400 Hz"); p->killRequested = true; play (*p, {}, 512); check (peak (play (*p, {}, 10240), 0, 10000) < 0.0001f, "kill tails stops it"); }
    { float worst = 0; juce::String bad; for (int k = 0; k < echo::count; ++k) for (int n : { 45, 57, 69 }) { auto p = plain(); p->set ("follow", 1); p->set ("dTime", (float) k / 10); p->set ("dMix", 1); p->set ("dFeed", 0.9f); p->set ("dCross", 0); p->set ("r", 0); p->prepareToPlay (44100, 512);
        auto x = play (*p, { { 0, Midi::noteOn (1, n, loud) }, { 8820, Midi::noteOff (1, n) } }, 66150); double want = Midi::getMidiNoteInHertz (n) * std::exp2 (echo::semitones[k] / 12); while (want > 1000) want /= 2;
        double best = -200, near = 0; for (int c = -60; c <= 60; c += 2) if (const double t = tone (x, 20000, 60000, want * std::exp2 (c / 1200.0)); t > best) { best = t; near = c; } worst = juce::jmax (worst, (float) std::abs (near)); if (std::abs (near) > 6) bad << echo::name[k] << " " << n << " "; }
      check (worst <= 6, "follow note rings on its interval, all eleven (within " + text (worst, 0) + " cents) " + bad); }
    { auto p = plain(); p->set ("follow", 1); p->set ("dTime", 0.5f); play (*p, { { 0, Midi::noteOn (2, 57, loud) }, { 0, Midi::noteOn (3, 64, loud) } }, 2048); play (*p, { { 0, Midi::pitchWheel (3, 8192 + 8192 / 48 * 5) } }, 44100);
      check (std::abs (1 / p->rack.lanes[0].echoTime / 220 - 1) < 0.002f && std::abs (1 / p->rack.lanes[1].echoTime / 440 - 1) < 0.004f, "each voice's echo follows its own note, bends included"); }

    // ---- reso ----
    { double low = 99, high = -99; bool calm = true; float top = 0; for (float cut : { 0.1f, 0.35f, 0.6f, 0.9f }) { double flat = 0; for (float r : { 0.0f, 0.5f, 1.0f }) { auto p = plain(); p->set ("cutoff", cut); p->set ("reso", r); p->set ("r", 0); auto x = play (*p, { { 0, Midi::noteOn (1, 45, loud) }, { 44100, Midi::noteOff (1, 45) } }, 88200); const double l = loudness (x, 22050, 44100); if (r == 0) flat = l; low = juce::jmin (low, l - flat); high = juce::jmax (high, l - flat); top = juce::jmax (top, peak (x, 0, 44100)); calm = calm && peak (x, 60000, 88000) < 0.0001f; } }
      check (calm && low > -7 && high < 6, "reso stays in check (from " + text (low) + " to +" + text (high) + " dB) and never sings by itself");
      auto at = [&] (float r) { auto p = plain(); p->set ("cutoff", 0.5f); p->set ("reso", r); auto x = play (*p, { { 0, Midi::noteOn (1, 33, loud) } }, 66150); return tone (x, 22050, 66150, 990) - tone (x, 22050, 66150, 55); }; check (at (1) - at (0) > 12, "and peaks at the cutoff (+" + text (at (1) - at (0)) + " dB)"); }

    // ---- blur ----
    { auto burst = [&] (float b) { auto p = plain(); p->set ("blur", b); p->set ("a", 0); p->set ("d", 0.08f); p->set ("s", 0); p->prepareToPlay (44100, 512); return play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 44100); };
      auto middle = [] (const std::vector<float>& x) { double a = 0, b = 0; for (size_t i = 0; i < x.size(); ++i) { a += x[i] * x[i] * (double) i; b += x[i] * x[i]; } return a / b / 44.1; }; auto energy = [] (const std::vector<float>& x) { double s = 0; for (float y : x) s += y * y; return 10 * std::log10 (s); };
      const auto dry = burst (0), some = burst (0.4f), full = burst (1); const double d0 = middle (dry), d1 = middle (some), d2 = middle (full);
      check (d1 - d0 > 20 && d2 - d0 > 80 && d2 - d0 < 160 && std::abs (energy (full) - energy (dry)) < 2.5, "blur spreads a hit out (by " + text (d1 - d0, 0) + " ms at 40%, " + text (d2 - d0, 0) + " at 100%) without getting louder or quieter (" + text (energy (full) - energy (dry)) + " dB)");
      check (peak (full, 0, 441) < 0.5f * peak (dry, 0, 441), "and softens the attack"); auto p = plain(); p->set ("blur", 1); p->prepareToPlay (44100, 512); auto x = play (*p, { { 0, Midi::noteOn (1, 57, loud) } }, 44100); check (std::abs (pitch (x, 22050, 43000) - 220) < 2, "at the same pitch"); }

    // ---- locks ----
    { auto p = plain(); auto knob = [&] (const char* id) { return p->state.getParameter (id)->getValue(); }; p->set ("cutoff", 0.3f); play (*p, {}, 512); bool all = true; for (int v = 0; v < 4; ++v) all = all && std::abs (p->voice (v).raw[ids::cutoff] - p->state.getRawParameterValue ("cutoff")->load()) < 0.01f; check (all, "locked, one cutoff moves all four voices (automation too)");
      p->setLocked (sec::sound, false); check (knob ("cutoff_3") == knob ("cutoff"), "unlocking starts everyone from the same place"); p->set ("cutoff_3", 0.9f); play (*p, {}, 512); check (p->voice (2).raw[ids::cutoff] > 5000 && p->voice (1).raw[ids::cutoff] < 500, "then each voice has its own");
      p->page[sec::sound] = 2; p->setLocked (sec::sound, true); check (std::abs (knob ("cutoff") - 0.9f) < 0.001f && std::abs (knob ("cutoff_2") - 0.9f) < 0.001f, "locking copies the voice you're looking at"); p->undo(); check (! p->isLocked (sec::sound) && std::abs (knob ("cutoff_2") - 0.3f) < 0.001f && std::abs (knob ("cutoff_3") - 0.9f) < 0.001f, "undo brings the others back"); }

    // ---- sounds from v07 ----
    { auto p = fresh(); Presets presets (*p); auto file = [&] (const char* name, const juce::String& params) { Presets::folder().createDirectory(); Presets::folder().getChildFile (juce::String (name) + ".fourvoice").replaceWithText ("<FourVoicePreset version=\"7\">" + params + "</FourVoicePreset>"); presets.refresh(); return presets.load (*presets.findUser (name)); };
      auto param = [] (const char* id, double v) { return "<PARAM id=\"" + juce::String (id) + "\" value=\"" + juce::String (v) + "\"/>"; }; auto raw = [&] (const char* id) { return p->state.getRawParameterValue (id)->load(); };
      bool ok = file ("mixed", param ("wave1", 2) + param ("wave2", 5) + param ("wave3", 2) + param ("wave4", 7) + param ("dTime", 0.39) + param ("driveOn1", 1) + param ("driveOn2", 0) + param ("driveOn3", 1) + param ("driveOn4", 1));
      check (ok && ! p->isLocked (sec::sound) && raw ("wave") == 2 && raw ("wave_2") == 5 && raw ("wave_4") == 7 && ! p->isLocked (sec::effects) && raw ("driveOn_2") == 0 && std::abs (raw ("dTime_2") - 0.39f) < 0.001f && p->isLocked (sec::play) && ! presets.changed(), "a v07 preset with mixed waves and effects opens with those sections unlocked");
      ok = file ("same", param ("wave1", 3) + param ("wave2", 3) + param ("wave3", 3) + param ("wave4", 3) + param ("sync", 1) + param ("dTime", 0.02 + 1.48 * 0.8)); check (ok && p->isLocked (sec::sound) && raw ("wave_3") == 3 && division::fromKnob (p->state.getParameter ("dTime")->getValue()) == 8, "one with matching waves stays locked, and synced echoes keep their note length");
      presets.refresh(); for (auto* n : { "mixed", "same" }) Presets::folder().getChildFile (juce::String (n) + ".fourvoice").deleteFile(); }
}
