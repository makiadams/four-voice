// Everything the little guy says. Keep lines under 32 characters so they fit his bubble.
#pragma once

namespace quips {
inline const std::map<juce::String, juce::StringArray>& all() {
    static const std::map<juce::String, juce::StringArray> q {
        { "chaos", { "this is fine", "who let you touch that", "i can't feel my brackets" } }, { "calm", { "ok. breathing again" } },
        { "drive", { "crunchy", "my ears. nice" } }, { "fold", { "origami bass" } },
        { "bits", { "i am made of dots now", "very 1989 of you" } }, { "rate", { "crispy" } },
        { "chorus", { "now there are more of me", "very 80s. approved" } }, { "flanger", { "whoosh", "jet landing in 3, 2" } },
        { "grain", { "you broke it into crumbs", "tiny sounds, big feelings" } },
        { "echo", { "echo. echo. echo", "i heard you the first time" } }, { "feedback", { "careful. this one bites" } },
        { "sync", { "on the grid", "tick. tick. tick" } },
        { "space", { "it got big in here", "hello? anyone?" } }, { "shimmer", { "oh, we're ascending", "angels on the line" } },
        { "laser", { "pew pew", "pew", "who brought lasers" } },
        { "dark", { "who turned off the lights", "very underwater" } }, { "bright", { "sunglasses on" } },
        { "spread", { "everybody scatter", "personal space, finally" } }, { "mono", { "group hug" } },
        { "drift", { "i'm getting seasick", "whoa. floaty" } }, { "glide", { "wheee", "smooth operator" } }, { "bend", { "bendy" } },
        { "quiet", { "what? speak up" } }, { "loud", { "neighbors: notified" } },
        { "attack", { "take your time", "any minute now" } }, { "pad", { "that tail has a tail" } }, { "pluck", { "plink" } },
        { "mod", { "now it's moving", "ooh, wired up" } },
        { "hint", { "psst. hold shift as you drag", "shift + drag = mod mode", "try holding shift mid-drag" } },
        { "random", { "bold choice", "i meant to do that", "keep that one", "hmm. again" } },
        { "undo", { "we never speak of it", "time travel" } }, { "kill", { "...", "peace at last" } },
        { "chord", { "big chord energy", "all four of us!", "ok maestro" } }, { "fast", { "slow down, mozart" } },
        { "low", { "felt that in my feet" } }, { "high", { "only dogs heard that" } },
        { "wake", { "huh? i'm up", "i wasn't asleep" } }, { "color", { "new outfit", "this is so my color" } },
        { "preset", { "ooh, this one", "good pick" } }, { "save", { "i will remember this", "saved. treasure it", "one for the album" } },
        { "delete", { "it had a family", "gone forever" } }, { "hello", { "oh hey. play something" } }, { "back", { "i have thoughts again" } } };
    return q;
}
}
