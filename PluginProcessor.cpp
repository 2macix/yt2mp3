#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>
#include <vector>
#include <algorithm>
#include <cmath>

namespace {

juce::String cleanUrl(const juce::String& raw)
{
    auto url = raw.trim().unquoted();
    if (!url.startsWithIgnoreCase("http://") && !url.startsWithIgnoreCase("https://"))
        return {};

    if (url.containsIgnoreCase("youtu.be/"))
    {
        int q = url.indexOfChar('?');
        if (q >= 0) url = url.substring(0, q);
        int amp = url.indexOfChar('&');
        if (amp >= 0) url = url.substring(0, amp);
        return url;
    }

    if (url.containsIgnoreCase("youtube.com"))
    {
        if (url.containsIgnoreCase("/shorts/"))
        {
            int q = url.indexOfChar('?');
            if (q >= 0) url = url.substring(0, q);
            int amp = url.indexOfChar('&');
            if (amp >= 0) url = url.substring(0, amp);
            return url;
        }

        int vPos = url.indexOf("v=");
        if (vPos >= 0)
        {
            auto sub = url.substring(vPos + 2);
            int amp = sub.indexOfChar('&');
            if (amp >= 0) sub = sub.substring(0, amp);
            int hash = sub.indexOfChar('#');
            if (hash >= 0) sub = sub.substring(0, hash);
            if (sub.isNotEmpty())
                return "https://www.youtube.com/watch?v=" + sub;
        }
    }

    int listPos = url.indexOf("?list=");
    if (listPos < 0) listPos = url.indexOf("&list=");
    if (listPos >= 0)
        url = url.substring(0, listPos);

    return url;
}

juce::String sanitizeFilename(const juce::String& name)
{
    juce::String out;
    const juce::String invalid = "\\/:*?\"<>|";
    for (int i = 0; i < name.length(); ++i)
    {
        auto c = name[i];
        if (c < 32 || invalid.containsChar(c))
            out += ' ';
        else
            out += c;
    }
    while (out.contains("  "))
        out = out.replace("  ", " ");
    return out.trim();
}

juce::String normalizeNote(const juce::String& rawNote)
{
    auto n = rawNote.trim().toLowerCase();
    if (n.isEmpty()) return {};

    juce::String letter = juce::String::charToString(juce::CharacterFunctions::toUpperCase(n[0]));
    if (!juce::String("ABCDEFG").contains(letter))
        return {};

    auto rest = n.substring(1).trim();
    juce::String accidental;
    if (rest.startsWith("#") || rest.startsWith("sharp") || rest.startsWith("is"))
        accidental = "#";
    else if (rest.startsWith("b") || rest.startsWith("flat") || rest.startsWith("es"))
        accidental = "b";

    return letter + accidental;
}

juce::String parseKeyToken(const juce::String& rawToken)
{
    auto t = rawToken.trim();
    if (t.isEmpty()) return {};

    t = t.replaceCharacter(0x266f, '#');
    t = t.replaceCharacter(0x266d, 'b');

    std::string s = t.toStdString();
    std::smatch m;

    // 1. Explicit minor/major words or abbreviations: F# minor, Cmin, Bb major, Amaj, D moll, G dur
    std::regex explicitRe(
        R"(^([A-Ga-g](?:\s*(?:#|b|sharp|flat))?)\s*(minor|min|moll|mi|major|maj|dur|ma)$)",
        std::regex::icase);
    if (std::regex_match(s, m, explicitRe))
    {
        auto note = normalizeNote(juce::String(m[1].str()));
        if (note.isEmpty()) return {};
        auto qual = juce::String(m[2].str()).toLowerCase();
        bool isMinor = (qual == "minor" || qual == "min" || qual == "moll" || qual == "mi");
        return note + (isMinor ? "m" : "");
    }

    // 2. Shorthand minor: F#m, Bbm, Cm (case-sensitive 'm' so 'M' isn't confused)
    std::regex shortMinorRe(R"(^([A-Ga-g](?:#|b)?)m$)");
    if (std::regex_match(s, m, shortMinorRe))
    {
        auto note = normalizeNote(juce::String(m[1].str()));
        if (note.isNotEmpty())
            return note + "m";
    }

    // 3. Bare note with accidental or single capital letter: F#, Bb, C
    std::regex bareRe(R"(^([A-G](?:#|b)?)$)");
    if (std::regex_match(s, m, bareRe))
    {
        return normalizeNote(juce::String(m[1].str()));
    }

    return {};
}

int extractBpm(const juce::String& text)
{
    if (text.isEmpty()) return 0;
    std::string s = text.toStdString();
    std::smatch m;

    // Pattern 1: "145 BPM" or "145BPM"
    std::regex r1(R"((?:^|[^0-9])([5-9][0-9]|1[0-9]{2}|2[0-4][0-9])\s*bpm(?:[^a-zA-Z]|$))", std::regex::icase);
    if (std::regex_search(s, m, r1))
    {
        int val = std::stoi(m[1].str());
        if (val >= 50 && val <= 240) return val;
    }

    // Pattern 2: "BPM: 145" or "Tempo: 145"
    std::regex r2(R"((?:bpm|tempo)\s*[:=\-]\s*([5-9][0-9]|1[0-9]{2}|2[0-4][0-9])(?:[^0-9]|$))", std::regex::icase);
    if (std::regex_search(s, m, r2))
    {
        int val = std::stoi(m[1].str());
        if (val >= 50 && val <= 240) return val;
    }

    return 0;
}

juce::String extractKey(const juce::String& text)
{
    if (text.isEmpty()) return {};
    auto cleaned = text;
    cleaned = cleaned.replaceCharacter(0x266f, '#');
    cleaned = cleaned.replaceCharacter(0x266d, 'b');

    std::string s = cleaned.toStdString();
    std::smatch m;

    // 1. Labeled key: "Key: Cmin", "Scale - F# minor", "Tonacja: Bbm"
    std::regex labeledRe(
        R"((?:key|scale|tonacja)\s*[:=\-]\s*([A-Ga-g](?:\s*(?:#|b|sharp|flat))?\s*(?:minor|min|moll|mi|major|maj|dur|ma|m)?)(?:[^a-zA-Z#]|$))",
        std::regex::icase);
    if (std::regex_search(s, m, labeledRe))
    {
        auto parsed = parseKeyToken(juce::String(m[1].str()));
        if (parsed.isNotEmpty()) return parsed;
    }

    // 2. Unlabeled explicit quality: "145BPM Cmin", "F# minor", "Bb major", "bmin"
    std::regex unlabeledExplicitRe(
        R"((?:^|[^a-zA-Z])([A-Ga-g](?:\s*(?:#|b|sharp|flat))?\s*(?:minor|min|moll|major|maj|dur))(?:[^a-zA-Z]|$))",
        std::regex::icase);
    if (std::regex_search(s, m, unlabeledExplicitRe))
    {
        auto parsed = parseKeyToken(juce::String(m[1].str()));
        if (parsed.isNotEmpty()) return parsed;
    }

    // 3. Unlabeled shorthand minor: "F#m", "C#m", "Bbm", "Cm"
    std::regex shortRe(R"((?:^|[^a-zA-Z])([A-Ga-g](?:#|b)?m)(?:[^a-zA-Z]|$))");
    if (std::regex_search(s, m, shortRe))
    {
        auto parsed = parseKeyToken(juce::String(m[1].str()));
        if (parsed.isNotEmpty()) return parsed;
    }

    return {};
}

juce::String extractDetune(const juce::String& text)
{
    if (text.isEmpty()) return {};
    std::string s = text.toStdString();
    std::smatch m;

    // Cents: "+25c", "-15 cents", "detuned by +25", "pitch +30"
    std::regex centsRe1(R"(([+-]\s*[0-9]{1,2})\s*(?:c|cent|cents)(?:[^a-zA-Z]|$))", std::regex::icase);
    if (std::regex_search(s, m, centsRe1))
    {
        auto val = juce::String(m[1].str()).removeCharacters(" ");
        return val + "c";
    }

    std::regex centsRe2(R"((?:detune|detuned|pitch|tune|tuned)(?:\s+by)?\s*[:=\-]?\s*([+-]\s*[0-9]{1,2})(?:[^0-9a-zA-Z]|$))", std::regex::icase);
    if (std::regex_search(s, m, centsRe2))
    {
        auto val = juce::String(m[1].str()).removeCharacters(" ");
        return val + "c";
    }

    // Hz tuning: "432Hz", "444 Hz"
    std::regex hzRe(R"((4[2-5][0-9](?:\.[0-9]+)?)\s*hz(?:[^a-zA-Z]|$))", std::regex::icase);
    if (std::regex_search(s, m, hzRe))
    {
        auto val = juce::String(m[1].str()).trim();
        if (val != "440" && val != "440.0")
            return val + "Hz";
    }

    return {};
}

juce::String extractJsonStringField(const juce::String& jsonText, const juce::String& fieldName)
{
    auto needle = "\"" + fieldName + "\"";
    int pos = jsonText.indexOf(needle);
    if (pos < 0) return {};

    int colon = jsonText.indexOfChar(pos + needle.length(), ':');
    if (colon < 0) return {};

    int quoteStart = jsonText.indexOfChar(colon + 1, '"');
    if (quoteStart < 0) return {};

    juce::String result;
    int len = jsonText.length();
    for (int i = quoteStart + 1; i < len; ++i)
    {
        auto c = jsonText[i];
        if (c == '\\' && i + 1 < len)
        {
            auto next = jsonText[i + 1];
            if (next == '"') { result += '"'; ++i; }
            else if (next == '\\') { result += '\\'; ++i; }
            else if (next == '/') { result += '/'; ++i; }
            else if (next == 'n') { result += '\n'; ++i; }
            else if (next == 'r') { result += '\r'; ++i; }
            else if (next == 't') { result += '\t'; ++i; }
            else if (next == 'u' && i + 5 < len)
            {
                auto hex = jsonText.substring(i + 2, i + 6);
                int code = hex.getHexValue32();
                if (code > 0)
                    result += juce::String::charToString((juce::juce_wchar) code);
                i += 5;
            }
            else
            {
                result += next;
                ++i;
            }
        }
        else if (c == '"')
        {
            break;
        }
        else
        {
            result += c;
        }
    }
    return result;
}

bool runShellCommand(const juce::String& command, juce::String* capturedOutput = nullptr)
{
    juce::ChildProcess proc;
#if JUCE_WINDOWS
    juce::StringArray args { "cmd.exe", "/c", command };
#else
    juce::StringArray args { "/bin/sh", "-c", command };
#endif
    if (!proc.start(args))
        return false;

    auto out = proc.readAllProcessOutput();
    proc.waitForProcessToFinish(300000);
    if (capturedOutput != nullptr)
        *capturedOutput = out;
    return proc.getExitCode() == 0;
}

} // namespace

//==============================================================================
YouTubeToTrackAudioProcessor::YouTubeToTrackAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    worker = std::make_unique<WorkerThread>(*this);
    worker->startThread();
}

YouTubeToTrackAudioProcessor::~YouTubeToTrackAudioProcessor()
{
    if (worker != nullptr)
    {
        worker->signalThreadShouldExit();
        worker->notify();
        worker->stopThread(10000);
    }
}

void YouTubeToTrackAudioProcessor::prepareToPlay(double, int) {}
void YouTubeToTrackAudioProcessor::releaseResources() {}

void YouTubeToTrackAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());
}

juce::AudioProcessorEditor* YouTubeToTrackAudioProcessor::createEditor()
{
    return new YouTubeToTrackAudioProcessorEditor(*this);
}

void YouTubeToTrackAudioProcessor::getStateInformation(juce::MemoryBlock&) {}
void YouTubeToTrackAudioProcessor::setStateInformation(const void*, int) {}

juce::File YouTubeToTrackAudioProcessor::getToolsDirectory() const
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("YouTubeToTrack")
                   .getChildFile("bin");
    if (!dir.exists())
        dir.createDirectory();
    return dir;
}

juce::File YouTubeToTrackAudioProcessor::getOutputDirectory() const
{
    auto dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                   .getChildFile("Downloads")
                   .getChildFile("YouTube to Track");
    if (!dir.exists())
        dir.createDirectory();
    return dir;
}

void YouTubeToTrackAudioProcessor::triggerDownload(const juce::String& rawUrl)
{
    auto cleaned = cleanUrl(rawUrl);
    if (cleaned.isEmpty())
    {
        const juce::ScopedLock sl(stateLock);
        currentState.isBusy = false;
        currentState.hasError = true;
        currentState.statusText = "Nieprawidlowy link YouTube / SoundCloud";
        return;
    }

    {
        const juce::ScopedLock sl(stateLock);
        pendingUrl = cleaned;
        hasPendingJob = true;
        currentState.isBusy = true;
        currentState.hasError = false;
        currentState.statusText = "Przygotowywanie pobierania...";
    }

    if (worker != nullptr)
        worker->notify();
}

YouTubeToTrackAudioProcessor::DownloadState YouTubeToTrackAudioProcessor::getStateSnapshot() const
{
    const juce::ScopedLock sl(stateLock);
    return currentState;
}

bool YouTubeToTrackAudioProcessor::ensureDependenciesInstalled()
{
    auto binDir = getToolsDirectory();
    auto binPath = binDir.getFullPathName();

#if JUCE_WINDOWS
    auto ytdlpExe = binDir.getChildFile("yt-dlp.exe");
    auto ffmpegExe = binDir.getChildFile("ffmpeg.exe");
    auto denoExe = binDir.getChildFile("deno.exe");

    if (!ytdlpExe.existsAsFile())
    {
        {
            const juce::ScopedLock sl(stateLock);
            currentState.statusText = "Pierwsze uruchomienie: pobieram yt-dlp...";
        }
        juce::String cmd = "powershell -NoProfile -ExecutionPolicy Bypass -Command \""
                           "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; "
                           "Invoke-WebRequest -Uri 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe' "
                           "-OutFile '" + ytdlpExe.getFullPathName().replace("'", "''") + "'\"";
        if (!runShellCommand(cmd) || !ytdlpExe.existsAsFile())
            return false;
    }

    if (!ffmpegExe.existsAsFile())
    {
        {
            const juce::ScopedLock sl(stateLock);
            currentState.statusText = "Pierwsze uruchomienie: pobieram ffmpeg...";
        }
        auto zipFile = binDir.getChildFile("ffmpeg.zip");
        auto extractDir = binDir.getChildFile("ffmpeg_tmp");
        juce::String cmd = "powershell -NoProfile -ExecutionPolicy Bypass -Command \""
                           "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; "
                           "Invoke-WebRequest -Uri 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip' "
                           "-OutFile '" + zipFile.getFullPathName().replace("'", "''") + "'; "
                           "Expand-Archive -Path '" + zipFile.getFullPathName().replace("'", "''") + "' -DestinationPath '" + extractDir.getFullPathName().replace("'", "''") + "' -Force; "
                           "Get-ChildItem -Path '" + extractDir.getFullPathName().replace("'", "''") + "' -Recurse -Filter 'ffmpeg.exe' | Select-Object -First 1 | Copy-Item -Destination '" + ffmpegExe.getFullPathName().replace("'", "''") + "' -Force; "
                           "Remove-Item -Path '" + zipFile.getFullPathName().replace("'", "''") + "' -Force -ErrorAction SilentlyContinue; "
                           "Remove-Item -Path '" + extractDir.getFullPathName().replace("'", "''") + "' -Recurse -Force -ErrorAction SilentlyContinue\"";
        if (!runShellCommand(cmd) || !ffmpegExe.existsAsFile())
            return false;
    }

    if (!denoExe.existsAsFile())
    {
        {
            const juce::ScopedLock sl(stateLock);
            currentState.statusText = "Pierwsze uruchomienie: pobieram deno...";
        }
        auto zipFile = binDir.getChildFile("deno.zip");
        juce::String cmd = "powershell -NoProfile -ExecutionPolicy Bypass -Command \""
                           "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; "
                           "Invoke-WebRequest -Uri 'https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip' "
                           "-OutFile '" + zipFile.getFullPathName().replace("'", "''") + "'; "
                           "Expand-Archive -Path '" + zipFile.getFullPathName().replace("'", "''") + "' -DestinationPath '" + binPath.replace("'", "''") + "' -Force; "
                           "Remove-Item -Path '" + zipFile.getFullPathName().replace("'", "''") + "' -Force -ErrorAction SilentlyContinue\"";
        runShellCommand(cmd);
    }

    return ytdlpExe.existsAsFile() && ffmpegExe.existsAsFile();
#else
    auto ytdlpBin = binDir.getChildFile("yt-dlp");
    auto ffmpegBin = binDir.getChildFile("ffmpeg");
    auto denoBin = binDir.getChildFile("deno");

    if (!ytdlpBin.existsAsFile())
    {
        {
            const juce::ScopedLock sl(stateLock);
            currentState.statusText = "Pierwsze uruchomienie: pobieram yt-dlp...";
        }
        juce::String cmd = "curl -L -s 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos' -o '"
                           + ytdlpBin.getFullPathName() + "' && chmod +x '" + ytdlpBin.getFullPathName() + "'";
        if (!runShellCommand(cmd) || !ytdlpBin.existsAsFile())
            return false;
    }

    if (!ffmpegBin.existsAsFile())
    {
        {
            const juce::ScopedLock sl(stateLock);
            currentState.statusText = "Pierwsze uruchomienie: pobieram ffmpeg...";
        }
        auto zipFile = binDir.getChildFile("ffmpeg.zip");
        juce::String cmd = "curl -L -s 'https://evermeet.cx/ffmpeg/getrelease/zip' -o '" + zipFile.getFullPathName()
                           + "' && unzip -o -q '" + zipFile.getFullPathName() + "' -d '" + binPath
                           + "' && chmod +x '" + ffmpegBin.getFullPathName() + "' && rm -f '" + zipFile.getFullPathName() + "'";
        if (!runShellCommand(cmd) || !ffmpegBin.existsAsFile())
            return false;
    }

    if (!denoBin.existsAsFile())
    {
        {
            const juce::ScopedLock sl(stateLock);
            currentState.statusText = "Pierwsze uruchomienie: pobieram deno...";
        }
        auto zipFile = binDir.getChildFile("deno.zip");
        juce::String archUrl = "https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip";
        if (juce::SystemStats::getCpuModel().containsIgnoreCase("Intel"))
            archUrl = "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip";

        juce::String cmd = "curl -L -s '" + archUrl + "' -o '" + zipFile.getFullPathName()
                           + "' && unzip -o -q '" + zipFile.getFullPathName() + "' -d '" + binPath
                           + "' && chmod +x '" + denoBin.getFullPathName() + "' && rm -f '" + zipFile.getFullPathName() + "'";
        runShellCommand(cmd);
    }

    return ytdlpBin.existsAsFile() && ffmpegBin.existsAsFile();
#endif
}

void YouTubeToTrackAudioProcessor::WorkerThread::run()
{
    while (!threadShouldExit())
    {
        juce::String urlToProcess;
        {
            const juce::ScopedLock sl(owner.stateLock);
            if (owner.hasPendingJob)
            {
                urlToProcess = owner.pendingUrl;
                owner.hasPendingJob = false;
            }
        }

        if (urlToProcess.isEmpty())
        {
            wait(250);
            continue;
        }

        if (!owner.ensureDependenciesInstalled())
        {
            const juce::ScopedLock sl(owner.stateLock);
            owner.currentState.isBusy = false;
            owner.currentState.hasError = true;
            owner.currentState.statusText = "Blad pobierania narzedzi (sprawdz internet)";
            continue;
        }

        {
            const juce::ScopedLock sl(owner.stateLock);
            owner.currentState.statusText = "Pobieram i konwertuje do 24-bit / 48 kHz WAV...";
        }

        auto binDir = owner.getToolsDirectory();
        auto outDir = owner.getOutputDirectory();
        auto jobId = "yt_" + juce::String(juce::Time::getMillisecondCounterHiRes(), 0);
        auto outTemplate = outDir.getChildFile("%(title)s [" + jobId + "].%(ext)s").getFullPathName();

#if JUCE_WINDOWS
        auto ytdlpPath = binDir.getChildFile("yt-dlp.exe").getFullPathName();
        auto cmd = "set \"PATH=" + binDir.getFullPathName() + ";%PATH%\" && \"" + ytdlpPath + "\" "
                   "--no-playlist --write-info-json -f bestaudio/best -x --audio-format wav "
                   "--postprocessor-args \"ExtractAudio:-ar 48000 -acodec pcm_s24le\" "
                   "-o \"" + outTemplate + "\" \"" + urlToProcess + "\"";
#else
        auto ytdlpPath = binDir.getChildFile("yt-dlp").getFullPathName();
        auto cmd = "export PATH=\"" + binDir.getFullPathName() + ":$PATH\" && \"" + ytdlpPath + "\" "
                   "--no-playlist --write-info-json -f bestaudio/best -x --audio-format wav "
                   "--postprocessor-args \"ExtractAudio:-ar 48000 -acodec pcm_s24le\" "
                   "-o \"" + outTemplate + "\" \"" + urlToProcess + "\"";
#endif

        juce::String outputLog;
        bool ok = runShellCommand(cmd, &outputLog);

        juce::File foundWav;
        juce::File foundJson;
        for (const auto& entry : juce::RangedDirectoryIterator(outDir, false, "*" + jobId + "*"))
        {
            auto f = entry.getFile();
            if (f.hasFileExtension(".wav"))
                foundWav = f;
            else if (f.getFileName().endsWithIgnoreCase(".info.json"))
                foundJson = f;
        }

        if (!ok || !foundWav.existsAsFile())
        {
            if (foundJson.existsAsFile()) foundJson.deleteFile();
            const juce::ScopedLock sl(owner.stateLock);
            owner.currentState.isBusy = false;
            owner.currentState.hasError = true;
            owner.currentState.statusText = "Blad pobierania pliku z podanego linku";
            continue;
        }

        juce::String titleText = foundWav.getFileNameWithoutExtension().replace(" [" + jobId + "]", "");
        juce::String descText;

        if (foundJson.existsAsFile())
        {
            auto jsonContent = foundJson.loadFileAsString();
            auto jsonTitle = extractJsonStringField(jsonContent, "title");
            if (jsonTitle.isNotEmpty())
                titleText = jsonTitle;
            descText = extractJsonStringField(jsonContent, "description");
            foundJson.deleteFile();
        }

        int bpm = extractBpm(titleText);
        if (bpm == 0) bpm = extractBpm(descText);

        auto key = extractKey(titleText);
        if (key.isEmpty()) key = extractKey(descText);

        auto detune = extractDetune(titleText);
        if (detune.isEmpty()) detune = extractDetune(descText);

        juce::StringArray tags;
        if (bpm > 0) tags.add(juce::String(bpm) + " BPM");
        if (key.isNotEmpty() && detune.isNotEmpty())
            tags.add(key + " (" + detune + ")");
        else if (key.isNotEmpty())
            tags.add(key);
        else if (detune.isNotEmpty())
            tags.add(detune);

        auto baseCleanName = sanitizeFilename(titleText);
        if (baseCleanName.isEmpty())
            baseCleanName = "YouTube Track";

        juce::String finalBaseName = baseCleanName;
        if (tags.size() > 0)
            finalBaseName += " [" + tags.joinIntoString(" | ") + "]";

        auto finalWav = outDir.getChildFile(finalBaseName + ".wav");
        int counter = 2;
        while (finalWav.existsAsFile() && finalWav != foundWav)
        {
            finalWav = outDir.getChildFile(finalBaseName + " (" + juce::String(counter++) + ").wav");
        }

        if (foundWav != finalWav)
        {
            if (!foundWav.moveFileTo(finalWav))
                finalWav = foundWav;
        }

        juce::String tempoDisplay = (bpm > 0) ? (juce::String(bpm) + " BPM") : "Brak";
        juce::String keyDisplay = "Brak";
        if (key.isNotEmpty() && detune.isNotEmpty())
            keyDisplay = key + " (" + detune + ")";
        else if (key.isNotEmpty())
            keyDisplay = key;
        else if (detune.isNotEmpty())
            keyDisplay = "x (" + detune + ")";

        {
            const juce::ScopedLock sl(owner.stateLock);
            owner.currentState.isBusy = false;
            owner.currentState.hasError = false;
            owner.currentState.statusText = "Gotowe! Przeciagnij plik ponizej do DAW:";
            owner.currentState.tempoText = tempoDisplay;
            owner.currentState.keyText = keyDisplay;
            owner.currentState.readyFile = finalWav;
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeToTrackAudioProcessor();
}
