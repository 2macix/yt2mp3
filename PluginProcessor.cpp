#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    juce::String cleanUrl(const juce::String& raw)
    {
        auto url = raw.trim();
        if (url.contains("youtube.com/watch"))
        {
            auto idx = url.indexOfChar('&');
            if (idx > 0)
                url = url.substring(0, idx);
        }
        else if (url.contains("youtu.be/"))
        {
            auto idx = url.indexOfChar('?');
            if (idx > 0)
                url = url.substring(0, idx);
        }
        return url;
    }

    int extractBpm(const juce::String& text)
    {
        juce::StringArray patterns = {
            "([0-9]{2,3})\\s*[Bb][Pp][Mm]",
            "[Bb][Pp][Mm]\\s*[:\\-]?\\s*([0-9]{2,3})",
            "[Tt][Ee][Mm][Pp][Oo]\\s*[:\\-]?\\s*([0-9]{2,3})"
        };

        for (auto& pat : patterns)
        {
            std::regex re(pat.toStdString());
            std::smatch m;
            std::string s = text.toStdString();
            if (std::regex_search(s, m, re) && m.size() > 1)
            {
                int val = std::stoi(m[1].str());
                if (val >= 55 && val <= 240)
                    return val;
            }
        }
        return 0;
    }

    juce::String normalizeKey(const juce::String& noteRaw, const juce::String& scaleRaw)
    {
        if (noteRaw.isEmpty())
            return {};

        juce::String note = noteRaw.substring(0, 1).toUpperCase();
        if (noteRaw.length() > 1)
        {
            auto acc = noteRaw.substring(1, 2).toLowerCase();
            if (acc == "#" || acc == "b")
                note += acc;
        }

        auto sc = scaleRaw.trim().toLowerCase();
        if (sc.startsWith("min") || sc == "m" || sc == "moll")
            return note + "m";
        if (sc.startsWith("maj") || sc == "dur" || sc.isEmpty())
            return note;

        return {};
    }

    juce::String extractKey(const juce::String& text)
    {
        std::string s = text.toStdString();

        // Labeled key: "Key: Cmin", "Scale: F# minor", "Tonacja: Bbm"
        {
            std::regex re("(?:key|scale|tonacja)\\s*[:\\-]?\\s*([A-Ga-g][#b]?)\\s*(minor|major|min|maj|moll|dur|m)?\\b", std::regex::icase);
            std::smatch m;
            if (std::regex_search(s, m, re) && m.size() >= 2)
            {
                auto res = normalizeKey(juce::String(m[1].str()), m.size() >= 3 ? juce::String(m[2].str()) : juce::String());
                if (res.isNotEmpty())
                    return res;
            }
        }

        // Unlabeled explicit minor/major/min/maj: "145BPM Cmin", "F# minor", "Bb major"
        {
            std::regex re("(?:^|[^A-Za-z])([A-Ga-g][#b]?)\\s*(minor|major|min|maj|moll|dur)\\b", std::regex::icase);
            std::smatch m;
            if (std::regex_search(s, m, re) && m.size() >= 3)
            {
                auto res = normalizeKey(juce::String(m[1].str()), juce::String(m[2].str()));
                if (res.isNotEmpty())
                    return res;
            }
        }

        // Unlabeled shorthand minor with sharp/flat or standalone: "F#m", "Bbm", "Cm"
        {
            std::regex re("(?:^|[\\s\\(\\[\\|\\-_,])([A-Ga-g][#b]m)(?=$|[\\s\\)\\]\\|\\-_,])");
            std::smatch m;
            if (std::regex_search(s, m, re) && m.size() >= 2)
            {
                juce::String tok(m[1].str());
                return normalizeKey(tok.dropLastCharacters(1), "m");
            }
        }

        return {};
    }

    juce::String extractDetune(const juce::String& text)
    {
        std::string s = text.toStdString();

        // Cents: "detuned by +25", "detune -30 cents", "+25 cents", "-15c"
        {
            std::regex re("(?:detun(?:e|ed)?(?:\\s+by)?\\s*[:\\-]?\\s*)?([+\\-]\\s*[0-9]{1,3})\\s*(?:cents?|ct|c\\b)?", std::regex::icase);
            std::smatch m;
            if (std::regex_search(s, m, re) && m.size() >= 2)
            {
                juce::String full(m[0].str());
                juce::String val(m[1].str());
                val = val.removeCharacters(" ");
                if (full.toLowerCase().contains("detun") || full.toLowerCase().contains("cent") || full.toLowerCase().endsWith("c"))
                {
                    int num = val.getIntValue();
                    if (num != 0 && std::abs(num) <= 200)
                        return (num > 0 ? "+" : "") + juce::String(num) + "c";
                }
            }
        }

        // Hz tuning: "432 Hz", "444hz", "tuned to 432"
        {
            std::regex re("(?:tuned\\s+to\\s*)?\\b(4[1-6][0-9])\\s*hz\\b", std::regex::icase);
            std::smatch m;
            if (std::regex_search(s, m, re) && m.size() >= 2)
                return juce::String(m[1].str()) + "Hz";
        }

        return {};
    }

    juce::String sanitizeFilename(const juce::String& name)
    {
        juce::String out = name;
        const juce::String invalid = "\\/:*?\"<>|";
        for (int i = 0; i < invalid.length(); ++i)
            out = out.replaceCharacter(invalid[i], '_');
        return out.trim();
    }

    bool runHiddenProcess(const juce::String& commandLine, juce::String* output = nullptr, int timeoutMs = 180000)
    {
        juce::ChildProcess proc;
        if (!proc.start(commandLine))
            return false;

        if (output != nullptr)
            *output = proc.readAllProcessOutput();
        else
            proc.waitForProcessToFinish(timeoutMs);

        return proc.getExitCode() == 0;
    }
}

YouTubeToTrackAudioProcessor::YouTubeToTrackAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    workerThread = std::make_unique<WorkerThread>(*this);
    workerThread->startThread();
}

YouTubeToTrackAudioProcessor::~YouTubeToTrackAudioProcessor()
{
    if (workerThread != nullptr)
    {
        workerThread->signalThreadShouldExit();
        workerThread->notify();
        workerThread->stopThread(5000);
    }
}

const juce::String YouTubeToTrackAudioProcessor::getName() const { return JucePlugin_Name; }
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
    buffer.clear();
}

bool YouTubeToTrackAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* YouTubeToTrackAudioProcessor::createEditor()
{
    return new YouTubeToTrackAudioProcessorEditor(*this);
}

void YouTubeToTrackAudioProcessor::getStateInformation(juce::MemoryBlock&) {}
void YouTubeToTrackAudioProcessor::setStateInformation(const void*, int) {}

juce::File YouTubeToTrackAudioProcessor::getBinDirectory() const
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("YouTubeToTrack")
                   .getChildFile("bin");
    dir.createDirectory();
    return dir;
}

juce::File YouTubeToTrackAudioProcessor::getOutputDirectory() const
{
    auto dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                   .getChildFile("Downloads")
                   .getChildFile("YouTube to Track");
    dir.createDirectory();
    return dir;
}

void YouTubeToTrackAudioProcessor::triggerDownload(const juce::String& url)
{
    auto cleaned = cleanUrl(url);
    if (cleaned.isEmpty())
        return;

    {
        const juce::ScopedLock sl(stateLock);
        pendingUrl = cleaned;
        hasPendingJob = true;
    }

    if (workerThread != nullptr)
        workerThread->notify();
}

YouTubeToTrackAudioProcessor::DownloadState YouTubeToTrackAudioProcessor::getStateSnapshot() const
{
    const juce::ScopedLock sl(stateLock);
    return currentState;
}

void YouTubeToTrackAudioProcessor::setStatus(const juce::String& text, bool busy, bool ready, bool toolsOk)
{
    const juce::ScopedLock sl(stateLock);
    currentState.statusText = text;
    currentState.isBusy = busy;
    currentState.toolsReady = toolsOk;
    if (!ready)
        currentState.isReady = false;
}

void YouTubeToTrackAudioProcessor::ensureDependenciesInstalled()
{
    auto binDir = getBinDirectory();

#if JUCE_WINDOWS
    auto ytdlp = binDir.getChildFile("yt-dlp.exe");
    auto ffmpeg = binDir.getChildFile("ffmpeg.exe");
    auto deno = binDir.getChildFile("deno.exe");

    if (ytdlp.existsAsFile() && ffmpeg.existsAsFile() && deno.existsAsFile())
    {
        setStatus("Gotowy (wklej link lub kliknij Pobierz ze schowka)", false, false, true);
        return;
    }

    setStatus("Pierwsze uruchomienie: pobieram yt-dlp, ffmpeg i deno...", true, false, false);

    auto psScript = binDir.getChildFile("setup_tools.ps1");
    juce::String scriptContent;
    scriptContent << "$ProgressPreference = 'SilentlyContinue'\n"
                  << "$bin = '" << binDir.getFullPathName().replace("'", "''") << "'\n"
                  << "if (!(Test-Path \"$bin\\yt-dlp.exe\")) {\n"
                  << "  Invoke-WebRequest -Uri 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe' -OutFile \"$bin\\yt-dlp.exe\"\n"
                  << "}\n"
                  << "if (!(Test-Path \"$bin\\ffmpeg.exe\")) {\n"
                  << "  $ffZip = \"$bin\\ffmpeg.zip\"\n"
                  << "  Invoke-WebRequest -Uri 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip' -OutFile $ffZip\n"
                  << "  Expand-Archive -Path $ffZip -DestinationPath \"$bin\\ff_tmp\" -Force\n"
                  << "  Get-ChildItem -Path \"$bin\\ff_tmp\" -Filter 'ffmpeg.exe' -Recurse | Select-Object -First 1 | Copy-Item -Destination \"$bin\\ffmpeg.exe\" -Force\n"
                  << "  Remove-Item -Path $ffZip -Force -ErrorAction SilentlyContinue\n"
                  << "  Remove-Item -Path \"$bin\\ff_tmp\" -Recurse -Force -ErrorAction SilentlyContinue\n"
                  << "}\n"
                  << "if (!(Test-Path \"$bin\\deno.exe\")) {\n"
                  << "  $denoZip = \"$bin\\deno.zip\"\n"
                  << "  Invoke-WebRequest -Uri 'https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip' -OutFile $denoZip\n"
                  << "  Expand-Archive -Path $denoZip -DestinationPath $bin -Force\n"
                  << "  Remove-Item -Path $denoZip -Force -ErrorAction SilentlyContinue\n"
                  << "}\n";

    psScript.replaceWithText(scriptContent);
    runHiddenProcess("powershell -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" + psScript.getFullPathName() + "\"", nullptr, 300000);
    psScript.deleteFile();

#elif JUCE_MAC
    auto ytdlp = binDir.getChildFile("yt-dlp");
    auto ffmpeg = binDir.getChildFile("ffmpeg");
    auto deno = binDir.getChildFile("deno");

    if (ytdlp.existsAsFile() && ffmpeg.existsAsFile() && deno.existsAsFile())
    {
        setStatus("Gotowy (wklej link lub kliknij Pobierz ze schowka)", false, false, true);
        return;
    }

    setStatus("Pierwsze uruchomienie: pobieram yt-dlp, ffmpeg i deno...", true, false, false);

    auto shScript = binDir.getChildFile("setup_tools.sh");
    juce::String scriptContent;
    scriptContent << "#!/bin/bash\n"
                  << "BIN=\"" << binDir.getFullPathName() << "\"\n"
                  << "ARCH=$(uname -m)\n"
                  << "if [ ! -f \"$BIN/yt-dlp\" ]; then\n"
                  << "  curl -L -s \"https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos\" -o \"$BIN/yt-dlp\"\n"
                  << "  chmod +x \"$BIN/yt-dlp\"\n"
                  << "fi\n"
                  << "if [ ! -f \"$BIN/ffmpeg\" ]; then\n"
                  << "  curl -L -s \"https://evermeet.cx/ffmpeg/getrelease/zip\" -o \"$BIN/ffmpeg.zip\"\n"
                  << "  unzip -o -q \"$BIN/ffmpeg.zip\" -d \"$BIN\"\n"
                  << "  chmod +x \"$BIN/ffmpeg\"\n"
                  << "  rm -f \"$BIN/ffmpeg.zip\"\n"
                  << "fi\n"
                  << "if [ ! -f \"$BIN/deno\" ]; then\n"
                  << "  if [ \"$ARCH\" = \"arm64\" ]; then\n"
                  << "    DENO_URL=\"https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip\"\n"
                  << "  else\n"
                  << "    DENO_URL=\"https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip\"\n"
                  << "  fi\n"
                  << "  curl -L -s \"$DENO_URL\" -o \"$BIN/deno.zip\"\n"
                  << "  unzip -o -q \"$BIN/deno.zip\" -d \"$BIN\"\n"
                  << "  chmod +x \"$BIN/deno\"\n"
                  << "  rm -f \"$BIN/deno.zip\"\n"
                  << "fi\n";

    shScript.replaceWithText(scriptContent);
    runHiddenProcess("/bin/bash \"" + shScript.getFullPathName() + "\"", nullptr, 300000);
    shScript.deleteFile();
#endif

    if (ytdlp.existsAsFile() && ffmpeg.existsAsFile())
        setStatus("Gotowy (wklej link lub kliknij Pobierz ze schowka)", false, false, true);
    else
        setStatus("Blad pobierania narzedzi - sprawdz polaczenie z internetem", false, false, false);
}

void YouTubeToTrackAudioProcessor::processDownloadJob(const juce::String& url)
{
    auto binDir = getBinDirectory();
    auto outDir = getOutputDirectory();

#if JUCE_WINDOWS
    auto ytdlp = binDir.getChildFile("yt-dlp.exe");
    auto ffmpeg = binDir.getChildFile("ffmpeg.exe");
    auto deno = binDir.getChildFile("deno.exe");
#else
    auto ytdlp = binDir.getChildFile("yt-dlp");
    auto ffmpeg = binDir.getChildFile("ffmpeg");
    auto deno = binDir.getChildFile("deno");
#endif

    if (!ytdlp.existsAsFile() || !ffmpeg.existsAsFile())
    {
        ensureDependenciesInstalled();
        if (!ytdlp.existsAsFile() || !ffmpeg.existsAsFile())
            return;
    }

    setStatus("Pobieranie i konwersja 24-bit / 48 kHz WAV...", true, false, true);

    auto jobId = juce::String(juce::Time::currentTimeMillis());
    auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("yt2track_" + jobId);
    tempDir.createDirectory();

    auto outTemplate = tempDir.getChildFile("%(title)s.%(ext)s").getFullPathName();

    juce::StringArray args;
    args.add(ytdlp.getFullPathName());
    args.add("--no-playlist");
    args.add("--ffmpeg-location");
    args.add(binDir.getFullPathName());
    if (deno.existsAsFile())
    {
        args.add("--js-runtimes");
        args.add("deno:" + deno.getFullPathName());
    }
    args.add("--write-info-json");
    args.add("-x");
    args.add("--audio-format");
    args.add("wav");
    args.add("--postprocessor-args");
    args.add("ExtractAudio:-acodec pcm_s24le -ar 48000");
    args.add("-o");
    args.add(outTemplate);
    args.add(url);

    juce::ChildProcess proc;
    if (!proc.start(args))
    {
        setStatus("Nie udalo sie uruchomic yt-dlp", false, false, true);
        tempDir.deleteRecursively();
        return;
    }

    proc.waitForProcessToFinish(240000);

    juce::Array<juce::File> wavFiles;
    tempDir.findChildFiles(wavFiles, juce::File::findFiles, false, "*.wav");

    if (wavFiles.isEmpty())
    {
        setStatus("Blad pobierania - sprawdz link", false, false, true);
        tempDir.deleteRecursively();
        return;
    }

    auto downloadedWav = wavFiles.getFirst();
    juce::String baseTitle = downloadedWav.getFileNameWithoutExtension();
    juce::String description;

    juce::Array<juce::File> jsonFiles;
    tempDir.findChildFiles(jsonFiles, juce::File::findFiles, false, "*.info.json");
    if (!jsonFiles.isEmpty())
    {
        auto parsed = juce::JSON::parse(jsonFiles.getFirst());
        if (auto* obj = parsed.getDynamicObject())
        {
            auto t = obj->getProperty("title").toString();
            if (t.isNotEmpty())
                baseTitle = t;
            description = obj->getProperty("description").toString();
        }
    }

    juce::String combined = baseTitle + "\n" + description;
    int bpm = extractBpm(combined);
    juce::String key = extractKey(combined);
    juce::String detune = extractDetune(combined);

    juce::StringArray tags;
    if (bpm > 0)
        tags.add(juce::String(bpm) + " BPM");
    if (key.isNotEmpty())
        tags.add(key);
    if (detune.isNotEmpty())
        tags.add(detune);

    juce::String finalBaseName = sanitizeFilename(baseTitle);
    if (!tags.isEmpty())
        finalBaseName += " [" + tags.joinIntoString(" | ") + "]";

    auto finalWav = outDir.getChildFile(finalBaseName + ".wav");
    if (finalWav.existsAsFile())
        finalWav.deleteFile();

    if (!downloadedWav.moveFileTo(finalWav))
    {
        downloadedWav.copyFileTo(finalWav);
    }

    tempDir.deleteRecursively();

    juce::String bpmDisplay = bpm > 0 ? (juce::String(bpm) + " BPM") : "-";
    juce::String keyDisplay;
    if (key.isNotEmpty() && detune.isNotEmpty())
        keyDisplay = key + " (" + detune + ")";
    else if (key.isNotEmpty())
        keyDisplay = key;
    else if (detune.isNotEmpty())
        keyDisplay = "x (" + detune + ")";
    else
        keyDisplay = "-";

    {
        const juce::ScopedLock sl(stateLock);
        currentState.statusText = "Gotowe! Przeciagnij ponizszy plik do DAW:";
        currentState.bpmText = bpmDisplay;
        currentState.keyText = keyDisplay;
        currentState.readyFile = finalWav;
        currentState.isBusy = false;
        currentState.isReady = true;
        currentState.toolsReady = true;
    }
}

void YouTubeToTrackAudioProcessor::WorkerThread::run()
{
    owner.ensureDependenciesInstalled();

    while (!threadShouldExit())
    {
        juce::String urlToRun;
        {
            const juce::ScopedLock sl(owner.stateLock);
            if (owner.hasPendingJob)
            {
                urlToRun = owner.pendingUrl;
                owner.hasPendingJob = false;
            }
        }

        if (urlToRun.isNotEmpty())
            owner.processDownloadJob(urlToRun);
        else
            wait(250);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeToTrackAudioProcessor();
}
