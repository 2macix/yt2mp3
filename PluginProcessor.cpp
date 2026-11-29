#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>

namespace
{
    juce::String cleanUrl(const juce::String& raw)
    {
        auto u = raw.trim();
        if (u.isEmpty())
            return {};

        auto pos = u.indexOf("&");
        if (pos > 0)
            u = u.substring(0, pos);

        if (u.startsWithIgnoreCase("http://") || u.startsWithIgnoreCase("https://"))
            return u;

        return {};
    }

    juce::String sanitizeFilename(const juce::String& name)
    {
        juce::String out = name;
        const char* invalid = "\\/:*?\"<>|";
        for (const char* p = invalid; *p != 0; ++p)
            out = out.replaceCharacter(*p, '_');

        out = out.trim();
        while (out.endsWithChar('.'))
            out = out.dropLastCharacters(1).trim();

        if (out.isEmpty())
            out = "YouTube_Audio";

        return out;
    }

    juce::String normalizeNote(const juce::String& noteRaw)
    {
        auto n = noteRaw.trim();
        if (n.isEmpty())
            return {};

        auto first = juce::String::charToString(juce::CharacterFunctions::toUpperCase(n[0]));
        auto rest = n.substring(1).toLowerCase();
        rest = rest.replace("sharp", "#").replace("flat", "b");

        if (rest == "#" || rest == "b")
            return first + rest;

        return first;
    }

    juce::String parseKeyToken(const juce::String& tokenRaw)
    {
        auto t = tokenRaw.trim();
        if (t.isEmpty())
            return {};

        t = t.replaceCharacters(".,;:()[]{}<>\"'\\/|-_", "                   ").trim();
        if (t.isEmpty())
            return {};

        std::string s = t.toStdString();
        std::smatch m;

        std::regex reMin("^([A-Ga-g](?:#|b|sharp|flat)?)\\s*(?:m|min|minor)$", std::regex_constants::icase);
        if (std::regex_match(s, m, reMin))
        {
            auto note = normalizeNote(juce::String(m[1].str()));
            if (note.isNotEmpty())
                return note + "m";
        }

        std::regex reMaj("^([A-Ga-g](?:#|b|sharp|flat)?)\\s*(?:maj|major)?$", std::regex_constants::icase);
        if (std::regex_match(s, m, reMaj))
        {
            auto note = normalizeNote(juce::String(m[1].str()));
            if (note.isNotEmpty())
                return note;
        }

        return {};
    }

    juce::String extractBpm(const juce::String& title, const juce::String& desc)
    {
        std::regex re1("(?:bpm|tempo)\\s*[:=-]?\\s*(\\d{2,3}(?:\\.\\d{1,2})?)", std::regex_constants::icase);
        std::regex re2("(\\d{2,3}(?:\\.\\d{1,2})?)\\s*bpm", std::regex_constants::icase);

        for (const auto& src : { title, desc })
        {
            std::string s = src.toStdString();
            std::smatch m;
            if (std::regex_search(s, m, re1) || std::regex_search(s, m, re2))
            {
                double val = std::stod(m[1].str());
                if (val >= 40.0 && val <= 300.0)
                    return juce::String(m[1].str());
            }
        }
        return {};
    }

    juce::String extractKey(const juce::String& title, const juce::String& desc)
    {
        std::regex reLabel("(?:key|tonacja|scale)\\s*[:=-]?\\s*([A-Ga-g](?:#|b|sharp|flat)?\\s*(?:minor|major|min|maj|m)?)", std::regex_constants::icase);
        std::regex reInline("\\b([A-Ga-g](?:#|b)?(?:minor|major|min|maj|m))\\b", std::regex_constants::icase);

        for (const auto& src : { title, desc })
        {
            std::string s = src.toStdString();
            std::smatch m;
            if (std::regex_search(s, m, reLabel))
            {
                auto k = parseKeyToken(juce::String(m[1].str()));
                if (k.isNotEmpty())
                    return k;
            }
            if (std::regex_search(s, m, reInline))
            {
                auto k = parseKeyToken(juce::String(m[1].str()));
                if (k.isNotEmpty())
                    return k;
            }
        }
        return {};
    }

    juce::String extractDetune(const juce::String& title, const juce::String& desc)
    {
        std::regex reDetune("detun(?:e|ed)?\\s*(?:by)?\\s*[:=-]?\\s*([+-]?\\d+(?:\\.\\d+)?)\\s*(?:cents?|c)?", std::regex_constants::icase);
        std::regex reCents("([+-]\\d+)\\s*(?:cents?|c)\\b", std::regex_constants::icase);
        std::regex reHz("\\b(4[2-5][0-9])\\s*hz\\b", std::regex_constants::icase);

        for (const auto& src : { title, desc })
        {
            std::string s = src.toStdString();
            std::smatch m;
            if (std::regex_search(s, m, reDetune))
            {
                auto val = juce::String(m[1].str());
                if (!val.startsWithChar('+') && !val.startsWithChar('-'))
                    val = "+" + val;
                return val + "c";
            }
            if (std::regex_search(s, m, reCents))
                return juce::String(m[1].str()) + "c";

            if (std::regex_search(s, m, reHz))
            {
                int hz = std::stoi(m[1].str());
                if (hz != 440)
                    return juce::String(hz) + "Hz";
            }
        }
        return {};
    }

    juce::String extractJsonStringField(const juce::String& json, const juce::String& fieldName)
    {
        auto needle = "\"" + fieldName + "\"";
        int idx = json.indexOf(needle);
        if (idx < 0)
            return {};

        idx = json.indexOf(idx + needle.length(), ":");
        if (idx < 0)
            return {};

        idx = json.indexOf(idx + 1, "\"");
        if (idx < 0)
            return {};

        juce::String result;
        bool escaped = false;
        for (int i = idx + 1; i < json.length(); ++i)
        {
            juce::juce_wchar ch = json[i];
            if (escaped)
            {
                if (ch == 'n') result += '\n';
                else if (ch == 'r') result += '\r';
                else if (ch == 't') result += '\t';
                else result += ch;
                escaped = false;
            }
            else if (ch == '\\')
            {
                escaped = true;
            }
            else if (ch == '\"')
            {
                break;
            }
            else
            {
                result += ch;
            }
        }
        return result;
    }

    bool runShellCommand(const juce::String& cmd)
    {
        juce::ChildProcess proc;
       #if JUCE_WINDOWS
        juce::StringArray args { "cmd.exe", "/c", cmd };
       #else
        juce::StringArray args { "/bin/sh", "-c", cmd };
       #endif
        if (!proc.start(args, 0))
            return false;

        proc.waitForProcessToFinish(180000);
        return proc.getExitCode() == 0;
    }
}

YouTubeToTrackAudioProcessor::WorkerThread::WorkerThread(YouTubeToTrackAudioProcessor& p)
    : juce::Thread("YouTubeToTrackWorker"), processor(p)
{
}

void YouTubeToTrackAudioProcessor::WorkerThread::run()
{
    processor.ensureToolsInstalled();

    while (!threadShouldExit())
    {
        juce::String urlToProcess;
        {
            const juce::ScopedLock sl(processor.stateLock);
            if (processor.hasPendingJob)
            {
                urlToProcess = processor.pendingUrl;
                processor.hasPendingJob = false;
            }
        }

        if (urlToProcess.isNotEmpty())
            processor.processDownloadJob(urlToProcess);
        else
            wait(150);
    }
}

YouTubeToTrackAudioProcessor::YouTubeToTrackAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      worker(*this)
{
    getBinDirectory().createDirectory();
    getOutputDirectory().createDirectory();
    worker.startThread();
}

YouTubeToTrackAudioProcessor::~YouTubeToTrackAudioProcessor()
{
    worker.stopThread(5000);
}

juce::File YouTubeToTrackAudioProcessor::getBinDirectory() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("YouTubeToTrack")
        .getChildFile("bin");
}

juce::File YouTubeToTrackAudioProcessor::getOutputDirectory() const
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("Downloads")
        .getChildFile("YouTube to Track");
}

void YouTubeToTrackAudioProcessor::updateState(const juce::String& status, bool busy, bool ready,
                                               const juce::String& bpm, const juce::String& key,
                                               const juce::String& detune, const juce::File& file)
{
    const juce::ScopedLock sl(stateLock);
    currentState.statusText = status;
    currentState.isBusy = busy;
    currentState.isReady = ready;
    if (bpm.isNotEmpty()) currentState.bpmText = bpm;
    if (key.isNotEmpty()) currentState.keyText = key;
    if (detune.isNotEmpty()) currentState.detuneText = detune;
    if (file.existsAsFile()) currentState.readyFile = file;
}

YouTubeToTrackAudioProcessor::StateSnapshot YouTubeToTrackAudioProcessor::getStateSnapshot() const
{
    const juce::ScopedLock sl(stateLock);
    return currentState;
}

void YouTubeToTrackAudioProcessor::startDownload(const juce::String& rawUrl)
{
    auto cleaned = cleanUrl(rawUrl);
    if (cleaned.isEmpty())
    {
        updateState("Wklej poprawny link https://...", false, false);
        return;
    }

    {
        const juce::ScopedLock sl(stateLock);
        currentState.statusText = "Przygotowywanie pobierania...";
        currentState.isBusy = true;
        currentState.isReady = false;
        currentState.bpmText = "-";
        currentState.keyText = "-";
        currentState.detuneText = "";
        currentState.readyFile = juce::File();
        pendingUrl = cleaned;
        hasPendingJob = true;
    }
    worker.notify();
}

void YouTubeToTrackAudioProcessor::ensureToolsInstalled()
{
    auto binDir = getBinDirectory();
    binDir.createDirectory();

   #if JUCE_WINDOWS
    auto ytdlp = binDir.getChildFile("yt-dlp.exe");
    auto ffmpeg = binDir.getChildFile("ffmpeg.exe");
    auto deno = binDir.getChildFile("deno.exe");

    if (!ytdlp.existsAsFile() || !ffmpeg.existsAsFile() || !deno.existsAsFile())
    {
        updateState("Pierwsze uruchomienie: pobieranie narzedzi...", true, false);
        auto binPath = binDir.getFullPathName();

        if (!ytdlp.existsAsFile())
        {
            runShellCommand("powershell -NoProfile -Command \"[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe' -OutFile '" + ytdlp.getFullPathName() + "'\"");
        }

        if (!ffmpeg.existsAsFile())
        {
            auto zipFile = binDir.getChildFile("ffmpeg.zip");
            auto extractDir = binDir.getChildFile("ff_tmp");
            runShellCommand("powershell -NoProfile -Command \"[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip' -OutFile '" + zipFile.getFullPathName() + "'; Expand-Archive -Path '" + zipFile.getFullPathName() + "' -DestinationPath '" + extractDir.getFullPathName() + "' -Force\"");
            auto found = extractDir.findChildFiles(juce::File::findFiles, true, "ffmpeg.exe");
            if (found.size() > 0)
                found[0].copyFileTo(ffmpeg);
            zipFile.deleteFile();
            extractDir.deleteRecursively();
        }

        if (!deno.existsAsFile())
        {
            auto zipFile = binDir.getChildFile("deno.zip");
            runShellCommand("powershell -NoProfile -Command \"[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri 'https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip' -OutFile '" + zipFile.getFullPathName() + "'; Expand-Archive -Path '" + zipFile.getFullPathName() + "' -DestinationPath '" + binPath + "' -Force\"");
            zipFile.deleteFile();
        }
    }
   #else
    auto ytdlp = binDir.getChildFile("yt-dlp");
    auto ffmpeg = binDir.getChildFile("ffmpeg");
    auto deno = binDir.getChildFile("deno");

    if (!ytdlp.existsAsFile() || !ffmpeg.existsAsFile() || !deno.existsAsFile())
    {
        updateState("Pierwsze uruchomienie: pobieranie narzedzi...", true, false);
        auto binPath = binDir.getFullPathName();

        if (!ytdlp.existsAsFile())
        {
            runShellCommand("curl -L 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos' -o '" + ytdlp.getFullPathName() + "' && chmod +x '" + ytdlp.getFullPathName() + "'");
        }

        if (!ffmpeg.existsAsFile())
        {
            auto zipFile = binDir.getChildFile("ffmpeg.zip");
            runShellCommand("curl -L 'https://evermeet.cx/ffmpeg/getrelease/zip' -o '" + zipFile.getFullPathName() + "' && unzip -o '" + zipFile.getFullPathName() + "' -d '" + binPath + "' && chmod +x '" + ffmpeg.getFullPathName() + "'");
            zipFile.deleteFile();
        }

        if (!deno.existsAsFile())
        {
            auto zipFile = binDir.getChildFile("deno.zip");
            runShellCommand("uname -m | grep -q arm64 && URL='https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip' || URL='https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip'; curl -L \"$URL\" -o '" + zipFile.getFullPathName() + "' && unzip -o '" + zipFile.getFullPathName() + "' -d '" + binPath + "' && chmod +x '" + deno.getFullPathName() + "'");
            zipFile.deleteFile();
        }
    }
   #endif

    updateState("Gotowy - wklej link z YouTube", false, false);
}

void YouTubeToTrackAudioProcessor::processDownloadJob(const juce::String& url)
{
    auto binDir = getBinDirectory();
    auto outDir = getOutputDirectory();
    outDir.createDirectory();

   #if JUCE_WINDOWS
    auto ytdlp = binDir.getChildFile("yt-dlp.exe");
   #else
    auto ytdlp = binDir.getChildFile("yt-dlp");
   #endif

    if (!ytdlp.existsAsFile())
    {
        updateState("Brak yt-dlp - sprawdz polaczenie z internetem", false, false);
        return;
    }

    auto jobId = "yt2trk_" + juce::String(juce::Time::currentTimeMillis());
    auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(jobId);
    tempDir.createDirectory();

    updateState("Pobieranie i konwersja do 24-bit WAV...", true, false);

    auto outTemplate = tempDir.getChildFile("%(title)s.%(ext)s").getFullPathName();
    juce::String cmd = "\"" + ytdlp.getFullPathName() + "\""
        + " --no-playlist --no-part --force-overwrites --write-info-json"
        + " --ffmpeg-location \"" + binDir.getFullPathName() + "\""
        + " -x --audio-format wav"
        + " --postprocessor-args \"ExtractAudio:-acodec pcm_s24le -ar 48000\""
        + " -o \"" + outTemplate + "\""
        + " \"" + url + "\"";

    bool ok = runShellCommand(cmd);
    auto wavFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.wav");

    if (!ok || wavFiles.isEmpty())
    {
        tempDir.deleteRecursively();
        updateState("Blad pobierania - sprawdz link", false, false);
        return;
    }

    auto downloadedWav = wavFiles[0];
    juce::String titleText = downloadedWav.getFileNameWithoutExtension();
    juce::String descText;

    auto jsonFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.info.json");
    if (jsonFiles.size() > 0)
    {
        auto rawJson = jsonFiles[0].loadFileAsString();
        auto parsedTitle = extractJsonStringField(rawJson, "title");
        if (parsedTitle.isNotEmpty())
            titleText = parsedTitle;
        descText = extractJsonStringField(rawJson, "description");
    }

    auto bpm = extractBpm(titleText, descText);
    auto key = extractKey(titleText, descText);
    auto detune = extractDetune(titleText, descText);

    juce::StringArray metaParts;
    if (bpm.isNotEmpty())
        metaParts.add(bpm + " BPM");

    if (key.isNotEmpty() && detune.isNotEmpty())
        metaParts.add(key + " (" + detune + ")");
    else if (key.isNotEmpty())
        metaParts.add(key);
    else if (detune.isNotEmpty())
        metaParts.add("x (" + detune + ")");

    auto cleanTitle = sanitizeFilename(titleText);
    juce::String finalName = cleanTitle;
    if (metaParts.size() > 0)
        finalName += " [" + metaParts.joinIntoString(" | ") + "]";

    auto finalFile = outDir.getChildFile(finalName + ".wav");
    if (finalFile.existsAsFile())
        finalFile.deleteFile();

    downloadedWav.moveFileTo(finalFile);
    tempDir.deleteRecursively();

    juce::String bpmDisplay = bpm.isNotEmpty() ? (bpm + " BPM") : "Nie wykryto";
    juce::String keyDisplay = "Nie wykryto";
    if (key.isNotEmpty() && detune.isNotEmpty())
        keyDisplay = key + " (" + detune + ")";
    else if (key.isNotEmpty())
        keyDisplay = key;
    else if (detune.isNotEmpty())
        keyDisplay = "x (" + detune + ")";

    updateState("Gotowe! Przeciagnij plik ponizej do DAW", false, true, bpmDisplay, keyDisplay, detune, finalFile);
}

const juce::String YouTubeToTrackAudioProcessor::getName() const { return "YouTube to Track"; }
bool YouTubeToTrackAudioProcessor::acceptsMidi() const { return false; }
bool YouTubeToTrackAudioProcessor::producesMidi() const { return false; }
bool YouTubeToTrackAudioProcessor::isMidiEffect() const { return false; }
double YouTubeToTrackAudioProcessor::getTailLengthSeconds() const { return 0.0; }
int YouTubeToTrackAudioProcessor::getNumPrograms() { return 1; }
int YouTubeToTrackAudioProcessor::getCurrentProgram() { return 0; }
void YouTubeToTrackAudioProcessor::setCurrentProgram(int) {}
const juce::String YouTubeToTrackAudioProcessor::getProgramName(int) { return {}; }
void YouTubeToTrackAudioProcessor::changeProgramName(int, const juce::String&) {}

void YouTubeToTrackAudioProcessor::prepareToPlay(double, int) {}
void YouTubeToTrackAudioProcessor::releaseResources() {}

void YouTubeToTrackAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());
}

bool YouTubeToTrackAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* YouTubeToTrackAudioProcessor::createEditor()
{
    return new YouTubeToTrackAudioProcessorEditor(*this);
}

void YouTubeToTrackAudioProcessor::getStateInformation(juce::MemoryBlock&) {}
void YouTubeToTrackAudioProcessor::setStateInformation(const void*, int) {}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeToTrackAudioProcessor();
}
