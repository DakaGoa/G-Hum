#include "AiCli.h"
#include <algorithm>
#include <future>

#if ! JUCE_WINDOWS
 #error "AiCli.cpp starts the AI tools with the Windows API. Port runTool() for other systems."
#endif

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace ghum
{
static constexpr int timeoutMs = 180000;

juce::String providerName (Provider p)
{
    switch (p)
    {
        case Provider::claude: return "Claude";
        case Provider::codex:  return "Codex";
        case Provider::gemini: return "Gemini";
    }
    return {};
}

juce::String namesOf (int ais)
{
    juce::StringArray names;
    for (int i = 0; i < numProviders; ++i)
        if (ais & 1 << i)
            names.add (providerName ((Provider) i));
    const auto last = names[names.size() - 1];
    names.remove (names.size() - 1);
    return names.isEmpty() ? last : names.joinIntoString (", ") + " and " + last;
}

static juce::String toolName (Provider p) { return providerName (p).toLowerCase(); }

juce::File findCli (Provider p)
{
    auto folders = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), ";", "\"");
    // A DAW can be running with an older PATH than the installer wrote, so look where they install too.
    const auto local = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    const auto roaming = juce::SystemStats::getEnvironmentVariable ("APPDATA", {});
    const auto home = juce::SystemStats::getEnvironmentVariable ("USERPROFILE", {});
    folders.addArray ({ home + "\\.local\\bin", local + "\\Microsoft\\WinGet\\Links",
                        local + "\\Programs\\OpenAI\\Codex\\bin", roaming + "\\npm" });

    for (const auto* extension : { ".exe", ".cmd" })
        for (const auto& folder : folders)
            if (juce::File::isAbsolutePath (folder.trim()))
                if (const auto file = juce::File (folder.trim()).getChildFile (toolName (p) + extension); file.existsAsFile())
                    return file;
    return {};
}

//==============================================================================
static juce::String styleRules (Style style)
{
    switch (style)
    {
        case Style::asHummed:
            return "TASK: Transcribe the melody the singer meant.\n"
                   "- Keep the singer's notes, order and phrasing. Do not add ornaments, harmony or extra notes.\n"
                   "- Fix what humming gets wrong: rushed or late onsets, notes a semitone off, an octave slip.\n"
                   "- Keep every measured note of half a step or longer. Repeated notes on one pitch were sung separately, so do not merge them.\n"
                   "- Repeated figures were meant to be the same: make their rhythm and pitches agree.\n"
                   "- Keep the draft's bar count unless it is clearly wrong.\n";
        case Style::goaLead:
            return "TASK: Turn the hummed motif into a goa trance lead line, in the manner of mid-90s goa.\n"
                   "- The hummed melody must stay recognisable: its main notes stay on the beats where they were sung.\n"
                   "- Fill the gaps with a rolling 16th-note line: root or fifth pedal notes, neighbour notes, octave jumps, short runs through the flat second.\n"
                   "- Use velocity as accents: 115-127 on accents, 65-95 elsewhere, in a pattern that pushes against the 4/4 kick.\n"
                   "- For a slide, let a note's length run 0.25 past the start of the next note.\n"
                   "- Length 2, 4 or 8 bars. If the hum is one bar long, answer it with a variation. Change something in the last half bar so the loop turns over.\n"
                   "- One note at a time apart from slides. Keep pitches between 48 and 88.\n";
        case Style::bassline:
            return "TASK: Write a goa trance bassline that supports the hummed melody.\n"
                   "- The kick plays on steps 0, 4, 8 and 12 of every bar. Leave those steps empty and play the three 16ths between them, or a syncopated variant of that.\n"
                   "- Take the root of each half bar from the melody's strongest notes. Mostly root notes; use the octave, the fifth or the flat second as passing notes.\n"
                   "- Short notes, length 0.5 to 0.9. Pitches between 28 and 47.\n"
                   "- Same number of bars as the draft, and at least 2.\n";
    }
    return {};
}

juce::String buildPrompt (const AiRequest& r)
{
    const double stepsPerSecond = r.bpm / 60 * 4;
    juce::String raw;
    for (const auto& n : r.raw)
        raw << "[" << juce::String (n.start * stepsPerSecond - r.draft.offsetSteps, 2) << ", " << juce::String (n.length * stepsPerSecond, 2)
            << ", " << juce::String (n.pitch, 2) << ", " << juce::roundToInt (n.velocity * 127) << "]\n";

    juce::StringArray scaleNames;
    for (const auto& s : scales())
        scaleNames.add (s.name);

    juce::String key = "Choose the key and scale that fit the melody best.";
    if (r.root >= 0 || (r.scale >= 0 && r.scale < (int) scales().size()))
        key = "The producer fixed this, so keep to it: "
            + (r.root >= 0 ? "key " + noteNames[r.root] : juce::String ("any key"))
            + (r.scale >= 0 && r.scale < (int) scales().size() ? ", scale " + juce::String (scales()[(size_t) r.scale].name) : juce::String()) + ".";
    if (r.scale >= (int) scales().size())
        key << " Chromatic notes are welcome; do not force the melody into a scale.";

    juce::String prompt;
    prompt << "You turn a hummed melody into MIDI for a goa trance synthesizer. Do not use any tools. Reply with one JSON object and nothing else.\n\n"
           << "Time is counted in 16th-note steps. Step 0 is the first beat, 16 steps make a bar of 4/4. Pitch is a MIDI note number (60 = C4). Tempo: "
           << juce::String (r.bpm, 1) << " BPM.\n\n"
           << styleRules (r.style) << "\nKEY: " << key << "\n"
           << "Scale names to use: " << scaleNames.joinIntoString (", ") << ".\n\n"
           << "MEASURED from the recording by a pitch tracker, one note per line as [start step, length in steps, pitch, velocity]. "
              "Fractions are how far the singer was off, not intent. Tuning is already corrected by the singer's average offset.\n"
           << raw << "\n"
           << "DRAFT made by plain rounding, for reference:\n" << r.draft.clip.toJson() << "\n\n";

    if (! r.takes.empty())
    {
        prompt << "TAKES: " << (int) r.takes.size() << " arrangers did this task on their own. Now combine their takes into the final version. "
               << (r.style == Style::asHummed
                       ? "Where they agree, keep it. Where they differ, the MEASURED notes decide.\n"
                       : "Use the strongest take as the backbone and bring in the best ideas of the others. Leave out what clashes. "
                         "The result is one coherent line that still follows the TASK, not the takes played on top of each other.\n");
        for (const auto& take : r.takes)
            prompt << take.toJson() << "\n";
        prompt << "\n";
    }

    if (r.direction.trim().isNotEmpty())
        prompt << "The producer adds, about the music: " << r.direction.trim().substring (0, 400) << "\n\n";

    prompt << "Reply in exactly this shape:\n"
           << R"({"title":"two or three words","key":"E","scale":"Phrygian dominant","bars":2,"notes":[{"step":0,"length":1,"pitch":64,"velocity":110}]})"
           << "\n";
    return prompt;
}

static const char* const replySchema = R"({
  "type": "object", "additionalProperties": false,
  "required": ["title", "key", "scale", "bars", "notes"],
  "properties": {
    "title": {"type": "string"}, "key": {"type": "string"}, "scale": {"type": "string"}, "bars": {"type": "integer"},
    "notes": {"type": "array", "items": {
      "type": "object", "additionalProperties": false,
      "required": ["step", "length", "pitch", "velocity"],
      "properties": {"step": {"type": "number"}, "length": {"type": "number"}, "pitch": {"type": "integer"}, "velocity": {"type": "integer"}}
    }}
  }
})";

//==============================================================================
struct ToolResult
{
    enum { finished, couldNotStart, timedOut, stopped } outcome = finished;
    DWORD exitCode = 0;
    juce::String output, errors;
};

struct Handle
{
    HANDLE h = nullptr;
    ~Handle() { if (h != nullptr && h != INVALID_HANDLE_VALUE) CloseHandle (h); }
};

// The command line holds only fixed text. The prompt travels through a file on stdin,
// so nothing the user types can reach a shell.
static ToolResult runTool (const juce::String& commandLine, const juce::File& folder, const juce::String& prompt, const std::function<bool()>& shouldStop)
{
    ToolResult result;
    const auto inFile = folder.getChildFile ("prompt.txt"), outFile = folder.getChildFile ("out.txt"), errFile = folder.getChildFile ("err.txt");
    if (! inFile.replaceWithText (prompt, false, false, "\n"))
    {
        result.outcome = ToolResult::couldNotStart;
        return result;
    }

    SECURITY_ATTRIBUTES inherit { sizeof (inherit), nullptr, TRUE };
    const auto open = [&] (const juce::File& f, DWORD access, DWORD mode)
    {
        return CreateFileW (f.getFullPathName().toWideCharPointer(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, mode, FILE_ATTRIBUTE_NORMAL, nullptr);
    };

    PROCESS_INFORMATION process {};
    Handle job;
    {
        Handle in  { open (inFile, GENERIC_READ, OPEN_EXISTING) };
        Handle out { open (outFile, GENERIC_WRITE, CREATE_ALWAYS) };
        Handle err { open (errFile, GENERIC_WRITE, CREATE_ALWAYS) };

        // Pass on these three handles only, not whatever else the DAW has open.
        HANDLE passed[] { in.h, out.h, err.h };
        SIZE_T size = 0;
        InitializeProcThreadAttributeList (nullptr, 1, 0, &size);
        std::vector<char> storage (size);
        auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (storage.data());
        InitializeProcThreadAttributeList (attributes, 1, 0, &size);
        UpdateProcThreadAttribute (attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, passed, sizeof (passed), nullptr, nullptr);

        STARTUPINFOEXW startup {};
        startup.StartupInfo.cb = sizeof (startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = in.h;
        startup.StartupInfo.hStdOutput = out.h;
        startup.StartupInfo.hStdError = err.h;
        startup.lpAttributeList = attributes;

        std::wstring command (commandLine.toWideCharPointer());
        const BOOL started = CreateProcessW (nullptr, command.data(), nullptr, nullptr, TRUE,
                                             CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                                             nullptr, folder.getFullPathName().toWideCharPointer(), &startup.StartupInfo, &process);
        DeleteProcThreadAttributeList (attributes);
        if (! started)
        {
            result.outcome = ToolResult::couldNotStart;
            return result;
        }
    }
    Handle processHandle { process.hProcess }, threadHandle { process.hThread };

    // Closing the job ends the tool and every helper process it started.
    job.h = CreateJobObjectW (nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject (job.h, JobObjectExtendedLimitInformation, &limits, sizeof (limits));
    AssignProcessToJobObject (job.h, process.hProcess);
    ResumeThread (process.hThread);

    const auto began = juce::Time::getMillisecondCounter();
    while (WaitForSingleObject (process.hProcess, 50) == WAIT_TIMEOUT)
    {
        if (shouldStop && shouldStop())                                       result.outcome = ToolResult::stopped;
        else if (juce::Time::getMillisecondCounter() - began > timeoutMs)     result.outcome = ToolResult::timedOut;
        else continue;
        TerminateJobObject (job.h, 1);
        WaitForSingleObject (process.hProcess, 2000);
        break;
    }

    GetExitCodeProcess (process.hProcess, &result.exitCode);
    result.output = outFile.loadFileAsString();
    result.errors = errFile.loadFileAsString();
    return result;
}

static juce::String commandFor (Provider p, const juce::File& tool, const juce::File& folder)
{
    const auto quoted = [] (const juce::File& f) { return "\"" + f.getFullPathName() + "\""; };
    juce::String command = quoted (tool);

    switch (p)
    {
        case Provider::claude: // no tools, plugins, hooks or MCP servers: this is a text question
            command << " -p --safe-mode --strict-mcp-config --no-session-persistence --model sonnet --effort low --output-format text"
                       " --system-prompt \"You are a precise music transcriber. You answer with JSON only.\" --tools \"\"";
            break;
        case Provider::codex:
            command << " exec --skip-git-repo-check --ephemeral --ignore-user-config --ignore-rules --sandbox read-only --color never"
                       " -c model_reasoning_effort=low --output-schema " << quoted (folder.getChildFile ("schema.json")) << " -";
            break;
        case Provider::gemini:
            command << " --output-format text -p \"Follow the instructions given on stdin. Reply with the JSON object only.\"";
            break;
    }

    if (tool.hasFileExtension ("cmd")) // npm installs a batch file, which only cmd.exe can start
        command = quoted (juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("cmd.exe")) + " /d /s /c \"" + command + "\"";
    return command;
}

AiReply askAi (Provider provider, const AiRequest& request, const std::function<bool()>& shouldStop)
{
    const auto name = providerName (provider);
    const auto tool = findCli (provider);
    if (tool == juce::File())
        return { {}, name + " isn't installed. Install its command-line tool and sign in once in a terminal (" + toolName (provider) + ")." };

    // An empty folder of its own, so the tool finds no project files or instructions.
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("G-Hum-" + juce::Uuid().toString());
    if (! folder.createDirectory())
        return { {}, "Can't write to the temporary folder." };
    const juce::ScopeGuard cleanUp { [&] { folder.deleteRecursively(); } };
    folder.getChildFile ("schema.json").replaceWithText (replySchema);

    const auto result = runTool (commandFor (provider, tool, folder), folder, buildPrompt (request), shouldStop);
    switch (result.outcome)
    {
        case ToolResult::couldNotStart: return { {}, "Windows couldn't start " + name + "." };
        case ToolResult::timedOut:      return { {}, name + " took longer than 3 minutes, so it was stopped." };
        case ToolResult::stopped:       return { {}, "Stopped." };
        case ToolResult::finished:      break;
    }

    if (auto clip = parseClip (result.output))
        return { std::move (clip), {} };

    // Say what the tool said: usually "not signed in" or a usage limit.
    auto said = juce::StringArray::fromLines ((result.output.trim().isNotEmpty() ? result.output : result.errors).trim());
    said.removeEmptyStrings();
    const auto detail = said.isEmpty() ? "exit code " + juce::String ((int) result.exitCode) : said[said.size() - 1].substring (0, 160);
    return { {}, result.exitCode == 0 ? name + " answered without usable notes." : name + " failed: " + detail };
}

TeamReply askTogether (AiRequest request, int ais, const std::function<AiReply (Provider, const AiRequest&)>& ask,
                       const std::function<void (Provider lead, int takes)>& onCombining)
{
    std::vector<std::pair<Provider, std::future<AiReply>>> working;
    for (int i = 0; i < numProviders; ++i)
        if (ais & 1 << i)
            working.emplace_back ((Provider) i, std::async (std::launch::async, [&ask, &request, i] { return ask ((Provider) i, request); }));

    std::vector<Provider> authors;
    std::vector<Clip> takes;
    juce::StringArray problems;
    for (auto& [provider, answer] : working)
    {
        auto reply = answer.get();
        if (reply.clip)
        {
            authors.push_back (provider);
            takes.push_back (std::move (*reply.clip));
        }
        else
            problems.add (reply.error);
    }
    if (takes.empty())
        return { {}, 0, problems.joinIntoString (" ") };

    int by = 0;
    for (auto p : authors) by |= only (p);
    const auto sameNotes = [&] (const Clip& c)
    {
        return c.bars == takes[0].bars
            && std::equal (c.notes.begin(), c.notes.end(), takes[0].notes.begin(), takes[0].notes.end(),
                           [] (auto& a, auto& b) { return a.step == b.step && a.length == b.length && a.pitch == b.pitch; });
    };
    if (std::all_of (takes.begin(), takes.end(), sameNotes)) // one take, or nothing to combine
        return { std::move (takes[0]), by, problems.joinIntoString (" ") };

    onCombining (authors[0], (int) takes.size());
    request.takes = takes; // everyone has finished reading it
    auto combined = ask (authors[0], request);
    if (combined.clip)
        return { std::move (combined.clip), by, problems.joinIntoString (" ") };
    problems.add ("The takes couldn't be combined. " + combined.error);
    return { std::move (takes[0]), only (authors[0]), problems.joinIntoString (" ") };
}
}
