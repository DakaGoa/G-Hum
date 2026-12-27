#pragma once
#include "Hum.h"
#include <juce_core/juce_core.h>

namespace ghum
{
// The user's own command-line tools, already signed in. The plugin never sees a key.
enum class Provider { claude, codex, gemini };
constexpr int numProviders = 3;
enum class Style { asHummed, goaLead, bassline };

struct AiRequest
{
    Style style = Style::asHummed;
    juce::String direction; // the user's own words, may be empty
    double bpm = 145;
    int root = -1, scale = -1; // the user's choice; -1 = let the model decide
    std::vector<RawNote> raw;
    Quantised draft;
    std::vector<Clip> takes; // when set, the job is to combine these
};

struct AiReply
{
    std::optional<Clip> clip;
    juce::String error; // set when clip is empty
};

// What several AIs came up with together.
struct TeamReply
{
    std::optional<Clip> clip;
    int by = 0;         // the AIs whose notes are in it, as a set
    juce::String error; // what went wrong; can come with a clip when only some of them failed
};

// A set of AIs is an int with one bit for each Provider. 0 = none.
constexpr int only (Provider p) { return 1 << (int) p; }

juce::String providerName (Provider);
juce::String namesOf (int ais); // "Claude, Codex and Gemini"
juce::File findCli (Provider);
juce::String buildPrompt (const AiRequest&);

// Blocks until the tool answers, fails, times out or shouldStop returns true.
AiReply askAi (Provider, const AiRequest&, const std::function<bool()>& shouldStop);

// Each AI writes its own take, all at the same time. Then the first that delivered combines the takes.
// `ask` is called from several threads at once.
TeamReply askTogether (AiRequest, int ais, const std::function<AiReply (Provider, const AiRequest&)>& ask,
                       const std::function<void (Provider lead, int takes)>& onCombining);
}
