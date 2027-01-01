// Factory sounds, and the user's own, kept as one small file each in ~/Library/Audio/Presets/Four Voice v07
// (Windows: %APPDATA%\Four Voice v07).
#pragma once
#include <map>

struct Presets {
    struct Item {
        juce::String name; bool user = false; juce::File file;
        bool operator== (const Item& o) const { return user == o.user && name == o.name; }
    };
    using Values = std::map<juce::String, float>;   // parameter positions, 0 to 1

    Processor& processor;
    std::vector<Item> items;
    Values loaded;            // what the current preset sounds like, to spot changes
    juce::String loadedKey;

    explicit Presets (Processor& p) : processor (p) { bringOld(); refresh(); if (current().name.isEmpty()) setCurrent ({ "01 init", false, {} }); }

    // Tests point this somewhere else.
    static juce::File& folder() {
       #if JUCE_MAC
        static juce::File f = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Audio/Presets/Four Voice v07");
       #else
        static juce::File f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Four Voice v07");
       #endif
        return f;
    }
    // The first time v07 runs, it copies your v06 presets across. The originals stay where they are.
    static void bringOld() {
        const auto old = folder().getSiblingFile ("Four Voice v06");
        if (folder().exists() || ! old.isDirectory()) return;
        if (folder().createDirectory()) for (const auto& f : old.findChildFiles (juce::File::findFiles, false, "*.fourvoice")) f.copyFileTo (folder().getChildFile (f.getFileName()));
    }
    static juce::String tidy (const juce::String& name) {
        return juce::File::createLegalFileName (juce::StringArray::fromTokens (name, " \t\r\n", "").joinIntoString (" ").trim()).trimCharactersAtStart (". ").substring (0, 18).trim();
    }

    struct Factory { const char* name; Values values; };
    static const std::vector<Factory>& factory() {
        static const std::vector<Factory> all {
            { "01 init", {} },
            { "02 night bus", { { "cutoff", 0.45f }, { "drift", 0.5f }, { "chMix", 0.5f }, { "rMix", 0.7f }, { "rSize", 0.85f }, { "shimmer", 0.5f }, { "dMix", 0.35f }, { "dTime", 0.25f }, { "a", 0.1f }, { "r", 0.5f } } },
            { "03 bad signal", { { "cutoff", 0.75f }, { "chaos", 0.75f }, { "bits", 0.8f }, { "rate", 0.4f }, { "drive", 0.4f }, { "dMix", 0.3f } } },
            { "04 ghost choir", { { "gMix", 0.6f }, { "gPitch", 1.0f }, { "gSize", 0.7f }, { "rMix", 0.9f }, { "rSize", 0.9f }, { "shimmer", 0.8f }, { "drift", 0.6f }, { "cutoff", 0.55f }, { "a", 0.35f }, { "r", 0.6f } } },
            { "05 jet lag", { { "cutoff", 0.8f }, { "flMix", 0.8f }, { "flRate", 0.15f }, { "chMix", 0.4f }, { "drift", 0.4f }, { "rMix", 0.4f }, { "dMix", 0.25f } } },
            { "06 pluck", { { "cutoff", 0.3f }, { "cutoffMod", 0.8f }, { "pd", 0.3f }, { "dMix", 0.4f }, { "dFeed", 0.55f }, { "d", 0.2f }, { "s", 0.15f }, { "md", 0.22f } } },
            { "07 simple 808", { { "spread", 0.0f }, { "drive", 0.187434f }, { "rMix", 0.0f }, { "snap", 0.883502f }, { "wave1", 0.142857f }, { "wave2", 0.142857f }, { "wave3", 0.142857f }, { "wave4", 0.142857f }, { "d", 0.601734f }, { "s", 0.110026f }, { "r", 0.0833853f } } },
            { "08 snap bass", { { "spread", 0.0f }, { "drive", 0.493271f }, { "bits", 0.0877101f }, { "flMix", 0.135767f }, { "gSize", 0.441308f }, { "gPitch", 0.0f }, { "dTime", 0.0f }, { "dTimeMod", 0.507665f }, { "dMix", 0.593159f }, { "dCross", 0.209985f }, { "rSize", 0.020004f }, { "rSizeMod", 0.606142f }, { "rMix", 0.440356f }, { "rMixMod", 0.683118f }, { "dSplit", 0.588104f }, { "material", 0.935399f }, { "snap", 0.82632f }, { "wave1", 0.714286f }, { "wave2", 0.714286f }, { "wave3", 0.714286f }, { "wave4", 0.714286f }, { "route", 0.5f }, { "a", 0.260558f }, { "d", 0.601734f }, { "s", 0.110026f }, { "r", 0.0833853f } } },
            { "09 glitter pad", { { "vol", 0.181861f }, { "cutoff", 0.0f }, { "cutoffMod", 0.496406f }, { "spread", 0.362854f }, { "spreadMod", 0.75714f }, { "drift", 0.337645f }, { "driftMod", 0.621586f }, { "speed", 0.193481f }, { "speedMod", 0.633206f }, { "drive", 0.328486f }, { "driveMod", 0.632763f }, { "fold", 0.058561f }, { "flMix", 0.437861f }, { "gMix", 0.666524f }, { "gSize", 0.267174f }, { "gScatter", 1.0f }, { "gScatterMod", 0.206194f }, { "gPitch", 1.0f }, { "dTime", 0.80374f }, { "dFeed", 0.536128f }, { "dMix", 0.258994f }, { "dCross", 0.497603f }, { "dCrossMod", 0.376986f }, { "rSize", 0.825643f }, { "rMix", 1.0f }, { "shimmer", 0.0506825f }, { "gSpray", 0.453913f }, { "wave1", 0.428571f }, { "wave2", 0.428571f }, { "wave3", 0.428571f }, { "wave4", 0.428571f }, { "route", 0.5f }, { "sync", 1.0f }, { "a", 0.209815f }, { "d", 0.248699f }, { "s", 0.434896f }, { "r", 0.0f }, { "ma", 0.15893f }, { "md", 0.667649f } } },
            { "10 stabbing flowers", { { "cutoff", 1.0f }, { "spread", 0.155626f }, { "pd", 0.190389f }, { "drive", 0.159106f }, { "fold", 0.131893f }, { "flRate", 0.0f }, { "gMix", 0.118041f }, { "dTime", 0.0f }, { "dFeed", 0.350302f }, { "dMix", 0.71829f }, { "rSize", 0.302633f }, { "rMix", 0.516144f }, { "dSplit", 0.143218f }, { "material", 0.19075f }, { "glide", 0.506368f }, { "snap", 0.706047f }, { "wave1", 0.857143f }, { "wave2", 0.857143f }, { "wave3", 0.857143f }, { "wave4", 0.857143f }, { "route", 0.5f }, { "a", 0.0f } } },
            { "11 saws from ystrdy", { { "cutoff", 0.18427f }, { "cutoffMod", 0.612477f }, { "spread", 1.0f }, { "pdMod", 0.598657f }, { "drift", 0.857898f }, { "chaos", 0.329963f }, { "drive", 0.153526f }, { "flMix", 0.616367f }, { "gMix", 0.39893f }, { "dTime", 0.781912f }, { "dMix", 0.357996f }, { "rMix", 0.410379f }, { "dSplit", 0.0945377f }, { "route", 0.5f }, { "sync", 1.0f }, { "a", 0.31328f }, { "ma", 0.538587f }, { "md", 0.542134f } } } };
        return all;
    }

    void refresh() {
        items.clear();
        for (const auto& f : factory()) items.push_back ({ f.name, false, {} });
        auto files = folder().findChildFiles (juce::File::findFiles, false, "*.fourvoice");
        files.sort();
        for (const auto& f : files) items.push_back ({ f.getFileNameWithoutExtension(), true, f });
    }
    Item current() const { return { processor.state.state["preset"].toString(), (bool) processor.state.state["presetUser"], {} }; }
    void setCurrent (const Item& i) {
        processor.state.state.setProperty ("preset", i.name, nullptr);
        processor.state.state.setProperty ("presetUser", i.user, nullptr);
    }
    int indexOfCurrent() const { for (size_t i = 0; i < items.size(); ++i) if (items[i] == current()) return (int) i; return -1; }
    static bool isFactory (const juce::String& name) {
        for (const auto& f : factory()) if (name.equalsIgnoreCase (f.name)) return true;
        return false;
    }
    const Item* findUser (const juce::String& name) const {
        for (const auto& i : items) if (i.user && i.name.equalsIgnoreCase (name)) return &i;
        return nullptr;
    }

    template <typename Fn> void eachParameter (Fn fn) const {
        for (auto* p : processor.getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p)) fn (*r);
    }
    // Anything a preset doesn't mention goes to its starting position, so older files keep working.
    std::optional<Values> read (const Item& item) const {
        Values v;
        eachParameter ([&v] (auto& p) { v[p.getParameterID()] = p.getDefaultValue(); });
        if (! item.user) {
            for (const auto& f : factory()) if (item.name == f.name) { for (const auto& [id, x] : f.values) v[id] = x; return v; }
            return {};
        }
        const auto xml = juce::parseXML (folder().getChildFile (item.name + ".fourvoice"));
        if (xml == nullptr || ! xml->hasTagName ("FourVoicePreset")) return {};
        eachParameter ([&] (auto& p) {
            if (auto* x = xml->getChildByAttribute ("id", p.getParameterID())) {
                const auto value = (float) x->getDoubleAttribute ("value");
                if (std::isfinite (value)) v[p.getParameterID()] = p.convertTo0to1 (value);
            }
        });
        return v;
    }
    bool load (const Item& item) {
        const auto v = read (item);
        if (! v) return false;
        for (const auto& [id, x] : *v) processor.set (id, x);
        setCurrent (item);
        return true;
    }
    bool save (const juce::String& name) {
        juce::XmlElement xml ("FourVoicePreset");
        xml.setAttribute ("version", 7);
        eachParameter ([&xml] (auto& p) {
            auto* x = xml.createNewChildElement ("PARAM");
            x->setAttribute ("id", p.getParameterID()); x->setAttribute ("value", (double) p.convertFrom0to1 (p.getValue()));
        });
        // Replacing "Pad" with "pad" should rename it too.
        const auto* old = findUser (name);
        const auto oldFile = old != nullptr ? old->file : juce::File();
        const auto file = folder().getChildFile (name + ".fourvoice");
        if (! folder().createDirectory() || ! xml.writeTo (file)) return false;
        if (oldFile != juce::File() && oldFile.getFileName() != file.getFileName()) oldFile.moveFileTo (file);
        refresh(); setCurrent ({ name, true, file }); loadedKey = {};
        return true;
    }
    // Goes to the Trash, so it can be rescued.
    bool remove (const Item& item) {
        const auto file = folder().getChildFile (item.name + ".fourvoice");
        if (! item.user || ! file.moveToTrash()) return false;
        const bool wasCurrent = item == current();
        refresh(); if (wasCurrent) setCurrent ({ "unsaved", false, {} });
        return true;
    }
    bool changed() {
        const auto c = current(); const auto key = c.name + (c.user ? "/user" : "/factory");
        if (key != loadedKey) { loadedKey = key; loaded = read (c).value_or (Values()); }
        if (loaded.empty()) return true;
        bool different = false;
        eachParameter ([&] (auto& p) { different = different || std::abs (p.getValue() - loaded[p.getParameterID()]) > 0.001f; });
        return different;
    }
};
