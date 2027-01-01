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
            { "06 pluck", { { "cutoff", 0.3f }, { "cutoffMod", 0.8f }, { "pd", 0.3f }, { "dMix", 0.4f }, { "dFeed", 0.55f }, { "d", 0.2f }, { "s", 0.15f }, { "md", 0.22f } } } };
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
