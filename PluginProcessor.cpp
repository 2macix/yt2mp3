#include "PluginProcessor.h"
#include "PluginEditor.h"

YouTubeToTrackAudioProcessor::YouTubeToTrackAudioProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    {
        const juce::ScopedLock sl (stateLock);
        currentState.toolsReady = checkToolsInstalled();
        currentState.statusText = currentState.toolsReady
            ? "Gotowy. Wklej link lub kliknij Pobierz."
            : "Inicjalizacja narzedzi (yt-dlp / ffmpeg / deno)...";
        currentState.tempoText = "-";
        currentState.keyText = "-";
    }

    workerThread.startThread();
}

YouTubeToTrackAudioProcessor::~YouTubeToTrackAudioProcessor()
{
    workerThread.signalThreadShouldExit();
    workerThread.stopThread (5000);
}

const juce::String YouTubeToTrackAudioProcessor::getName() const { return JucePlugin_Name; }
bool YouTubeToTrackAudioProcessor::acceptsMidi() const { return false; }
bool YouTubeToTrackAudioProcessor::producesMidi() const { return false; }
bool YouTubeToTrackAudioProcessor::isMidiEffect() const { return false; }
double YouTubeToTrackAudioProcessor::getTailLengthSeconds() const { return 0.0; }
int YouTubeToTrackAudioProcessor::getNumPrograms() { return 1; }
int YouTubeToTrackAudioProcessor::getCurrentProgram() { return 0; }
void YouTubeToTrackAudioProcessor::setCurrentProgram (int) {}
const juce::String YouTubeToTrackAudioProcessor::getProgramName (int) { return {}; }
void YouTubeToTrackAudioProcessor::changeProgramName (int, const juce::String&) {}

void YouTubeToTrackAudioProcessor::prepareToPlay (double, int) {}
void YouTubeToTrackAudioProcessor::releaseResources() {}

bool YouTubeToTrackAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;

    return true;
}

void YouTubeToTrackAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());
}

bool YouTubeToTrackAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* YouTubeToTrackAudioProcessor::createEditor()
{
    return new YouTubeToTrackAudioProcessorEditor (*this);
}

void YouTubeToTrackAudioProcessor::getStateInformation (juce::MemoryBlock&) {}
void YouTubeToTrackAudioProcessor::setStateInformation (const void*, int) {}

juce::File YouTubeToTrackAudioProcessor::getBinDirectory() const
{
    auto appData = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
    auto binDir = appData.getChildFile ("YouTubeToTrack").getChildFile ("bin");
    binDir.createDirectory();
    return binDir;
}

juce::File YouTubeToTrackAudioProcessor::getOutputDirectory() const
{
    auto musicDir = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    auto outDir = musicDir.getChildFile ("YouTube to Reaper");
    outDir.createDirectory();
    return outDir;
}

bool YouTubeToTrackAudioProcessor::checkToolsInstalled() const
{
    auto bin = getBinDirectory();
   #if JUCE_WINDOWS
    return bin.getChildFile ("yt-dlp.exe").existsAsFile()
        && bin.getChildFile ("ffmpeg.exe").existsAsFile()
        && bin.getChildFile ("deno.exe").existsAsFile();
   #else
    return bin.getChildFile ("yt-dlp").existsAsFile()
        && bin.getChildFile ("ffmpeg").existsAsFile()
        && bin.getChildFile ("deno").existsAsFile();
   #endif
}

void YouTubeToTrackAudioProcessor::ensureToolsInstalled()
{
    if (checkToolsInstalled())
    {
        const juce::ScopedLock sl (stateLock);
        currentState.toolsReady = true;
        return;
    }

    {
        const juce::ScopedLock sl (stateLock);
        currentState.isBusy = true;
        currentState.statusText = "Pobieranie narzedzi w tle (jednorazowo)...";
    }

    auto binDir = getBinDirectory();

   #if JUCE_WINDOWS
    juce::String psScript =
        "$ErrorActionPreference = 'Stop'; "
        "$bin = '" + binDir.getFullPathName().replace ("'", "''") + "'; "
        "New-Item -ItemType Directory -Force -Path $bin | Out-Null; "
        "if (-not (Test-Path "$bin\yt-dlp.exe")) { "
        "  Invoke-WebRequest -Uri 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe' -OutFile "$bin\yt-dlp.exe"; "
        "} "
        "if (-not (Test-Path "$bin\ffmpeg.exe")) { "
        "  $ffZip = "$bin\ffmpeg.zip"; "
        "  Invoke-WebRequest -Uri 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip' -OutFile $ffZip; "
        "  Expand-Archive -Path $ffZip -DestinationPath "$bin\ff_tmp" -Force; "
        "  $ffExe = Get-ChildItem -Path "$bin\ff_tmp" -Filter 'ffmpeg.exe' -Recurse | Select-Object -First 1; "
        "  if ($ffExe) { Copy-Item $ffExe.FullName "$bin\ffmpeg.exe" -Force; } "
        "  Remove-Item $ffZip -Force -ErrorAction SilentlyContinue; "
        "  Remove-Item "$bin\ff_tmp" -Recurse -Force -ErrorAction SilentlyContinue; "
        "} "
        "if (-not (Test-Path "$bin\deno.exe")) { "
        "  $dnZip = "$bin\deno.zip"; "
        "  Invoke-WebRequest -Uri 'https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip' -OutFile $dnZip; "
        "  Expand-Archive -Path $dnZip -DestinationPath $bin -Force; "
        "  Remove-Item $dnZip -Force -ErrorAction SilentlyContinue; "
        "}";

    juce::ChildProcess proc;
    if (proc.start (juce::StringArray { "powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", psScript }))
        proc.waitForProcessToFinish (300000);
   #else
    juce::String shScript =
        "set -e; "
        "BIN="" + binDir.getFullPathName() + ""; "
        "mkdir -p "$BIN"; "
        "ARCH=$(uname -m); "
        "if [ ! -f "$BIN/yt-dlp" ]; then "
        "  curl -L -s "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos" -o "$BIN/yt-dlp"; "
        "  chmod +x "$BIN/yt-dlp"; "
        "fi; "
        "if [ ! -f "$BIN/ffmpeg" ]; then "
        "  curl -L -s "https://evermeet.cx/ffmpeg/getrelease/zip" -o "$BIN/ffmpeg.zip"; "
        "  unzip -o -q "$BIN/ffmpeg.zip" -d "$BIN"; "
        "  chmod +x "$BIN/ffmpeg"; "
        "  rm -f "$BIN/ffmpeg.zip"; "
        "fi; "
        "if [ ! -f "$BIN/deno" ]; then "
        "  if [ "$ARCH" = "arm64" ]; then "
        "    curl -L -s "https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip" -o "$BIN/deno.zip"; "
        "  else "
        "    curl -L -s "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip" -o "$BIN/deno.zip"; "
        "  fi; "
        "  unzip -o -q "$BIN/deno.zip" -d "$BIN"; "
        "  chmod +x "$BIN/deno"; "
        "  rm -f "$BIN/deno.zip"; "
        "fi";

    juce::ChildProcess proc;
    if (proc.start (juce::StringArray { "/bin/sh", "-c", shScript }))
        proc.waitForProcessToFinish (300000);
   #endif

    bool ready = checkToolsInstalled();
    const juce::ScopedLock sl (stateLock);
    currentState.toolsReady = ready;
    currentState.isBusy = false;
    currentState.statusText = ready
        ? "Gotowy. Wklej link lub kliknij Pobierz."
        : "Blad pobierania narzedzi. Sprawdz internet.";
}

void YouTubeToTrackAudioProcessor::startDownload (const juce::String& rawUrl)
{
    auto cleaned = cleanYouTubeUrl (rawUrl);
    if (cleaned.isEmpty())
    {
        const juce::ScopedLock sl (stateLock);
        currentState.statusText = "Wklej poprawny link YouTube / SoundCloud.";
        return;
    }

    {
        const juce::ScopedLock sl (stateLock);
        if (currentState.isBusy)
            return;

        pendingUrl = cleaned;
        currentState.isBusy = true;
        currentState.statusText = "Pobieranie i konwersja (24-bit / 48 kHz WAV)...";
        currentState.readyFilePath = {};
        currentState.readyFileName = {};
    }

    hasNewDownloadJob.store (true);
    workerThread.notify();
}

PluginStateSnapshot YouTubeToTrackAudioProcessor::getStateSnapshot() const
{
    const juce::ScopedLock sl (stateLock);
    return currentState;
}

void YouTubeToTrackAudioProcessor::WorkerThread::run()
{
    processor.ensureToolsInstalled();

    while (! threadShouldExit())
    {
        if (processor.hasNewDownloadJob.exchange (false))
        {
            juce::String urlToRun;
            {
                const juce::ScopedLock sl (processor.stateLock);
                urlToRun = processor.pendingUrl;
            }

            if (urlToRun.isNotEmpty())
                processor.processDownloadJob (urlToRun);
        }

        wait (150);
    }
}

void YouTubeToTrackAudioProcessor::processDownloadJob (const juce::String& url)
{
    if (! checkToolsInstalled())
        ensureToolsInstalled();

    auto binDir = getBinDirectory();
    auto outDir = getOutputDirectory();
    auto jobId = juce::String::toHexString (juce::Random::getSystemRandom().nextInt64());

   #if JUCE_WINDOWS
    auto ytdlpExe  = binDir.getChildFile ("yt-dlp.exe");
    auto ffmpegExe = binDir.getChildFile ("ffmpeg.exe");
    auto denoExe   = binDir.getChildFile ("deno.exe");
   #else
    auto ytdlpExe  = binDir.getChildFile ("yt-dlp");
    auto ffmpegExe = binDir.getChildFile ("ffmpeg");
    auto denoExe   = binDir.getChildFile ("deno");
   #endif

    auto outTemplate = outDir.getChildFile ("%(title)s [" + jobId + "].%(ext)s").getFullPathName();

    juce::StringArray args;
    args.add (ytdlpExe.getFullPathName());
    args.add ("--no-playlist");
    args.add ("--newline");
    args.add ("--js-runtimes");
    args.add ("deno:" + denoExe.getFullPathName());
    args.add ("--ffmpeg-location");
    args.add (ffmpegExe.getFullPathName());
    args.add ("--write-info-json");
    args.add ("-x");
    args.add ("--audio-format");
    args.add ("wav");
    args.add ("--audio-quality");
    args.add ("0");
    args.add ("--postprocessor-args");
    args.add ("ExtractAudio:-ar 48000 -sample_fmt s32 -c:a pcm_s24le");
    args.add ("-o");
    args.add (outTemplate);
    args.add (url);

    juce::ChildProcess proc;
    if (proc.start (args))
    {
        proc.waitForProcessToFinish (240000);
    }

    juce::File downloadedWav;
    juce::File infoJsonFile;

    auto files = outDir.findChildFiles (juce::File::findFiles, false, "*" + jobId + "*");
    for (const auto& f : files)
    {
        if (f.hasFileExtension (".wav"))
            downloadedWav = f;
        else if (f.getFileName().endsWithIgnoreCase (".info.json"))
            infoJsonFile = f;
    }

    if (! downloadedWav.existsAsFile())
    {
        const juce::ScopedLock sl (stateLock);
        currentState.isBusy = false;
        currentState.statusText = "Nie udalo sie pobrac pliku. Sprawdz link.";
        return;
    }

    juce::String videoTitle;
    juce::String videoDescription;

    if (infoJsonFile.existsAsFile())
    {
        auto parsedJson = juce::JSON::parse (infoJsonFile);
        if (auto* obj = parsedJson.getDynamicObject())
        {
            videoTitle = obj->getProperty ("title").toString();
            videoDescription = obj->getProperty ("description").toString();
        }
        infoJsonFile.deleteFile();
    }

    if (videoTitle.isEmpty())
    {
        videoTitle = downloadedWav.getFileNameWithoutExtension();
        videoTitle = videoTitle.upToLastOccurrenceOf (" [" + jobId + "]", false, false);
    }

    int bpm = extractBpm (videoTitle, videoDescription);
    juce::String key = extractKey (videoTitle, videoDescription);
    juce::String detune = extractDetune (videoTitle, videoDescription);

    juce::StringArray bracketParts;
    if (bpm > 0)
        bracketParts.add (juce::String (bpm) + " BPM");

    juce::String keyWithDetune;
    if (key.isNotEmpty() && detune.isNotEmpty())
        keyWithDetune = key + " (" + detune + ")";
    else if (key.isNotEmpty())
        keyWithDetune = key;
    else if (detune.isNotEmpty())
        keyWithDetune = "x (" + detune + ")";

    if (keyWithDetune.isNotEmpty())
        bracketParts.add (keyWithDetune);

    juce::String cleanBaseName = sanitizeFileName (videoTitle);
    if (cleanBaseName.isEmpty())
        cleanBaseName = "YouTube_Beat";

    juce::String finalBaseName = cleanBaseName;
    if (! bracketParts.isEmpty())
        finalBaseName += " [" + bracketParts.joinIntoString (" | ") + "]";

    juce::File finalWav = outDir.getChildFile (finalBaseName + ".wav");
    if (finalWav.existsAsFile() && finalWav != downloadedWav)
        finalWav.deleteFile();

    if (downloadedWav.moveFileTo (finalWav))
        downloadedWav = finalWav;

    {
        const juce::ScopedLock sl (stateLock);
        currentState.isBusy = false;
        currentState.statusText = "Gotowe! Przeciagnij plik ponizej do DAW:";
        currentState.titleText = videoTitle;
        currentState.tempoText = (bpm > 0) ? (juce::String (bpm) + " BPM") : "Brak";
        currentState.keyText = keyWithDetune.isNotEmpty() ? keyWithDetune : "Brak";
        currentState.readyFilePath = downloadedWav.getFullPathName();
        currentState.readyFileName = downloadedWav.getFileName();
    }
}

juce::String YouTubeToTrackAudioProcessor::cleanYouTubeUrl (const juce::String& rawUrl)
{
    auto url = rawUrl.trim();
    if (! url.startsWithIgnoreCase ("http://") && ! url.startsWithIgnoreCase ("https://"))
        return {};

    if (url.containsIgnoreCase ("youtube.com/watch"))
    {
        int ampIdx = url.indexOfChar ('&');
        if (ampIdx > 0)
            url = url.substring (0, ampIdx);
    }
    else if (url.containsIgnoreCase ("youtu.be/"))
    {
        int qIdx = url.indexOfChar ('?');
        if (qIdx > 0)
            url = url.substring (0, qIdx);
        int ampIdx = url.indexOfChar ('&');
        if (ampIdx > 0)
            url = url.substring (0, ampIdx);
    }

    return url;
}

juce::String YouTubeToTrackAudioProcessor::sanitizeFileName (const juce::String& name)
{
    juce::String out;
    const juce::String forbidden = "<>:\"/\\|?*";
    for (int i = 0; i < name.length(); ++i)
    {
        auto c = name[i];
        if (c >= 32 && ! forbidden.containsChar (c))
            out += c;
        else
            out += ' ';
    }
    return out.trim();
}

int YouTubeToTrackAudioProcessor::extractBpm (const juce::String& title, const juce::String& description)
{
    auto searchIn = [] (const juce::String& text) -> int
    {
        auto lower = text.toLowerCase();
        auto tokens = juce::StringArray::fromTokens (lower, " \t\r\n,;|()[]{}-_:/\\\"'", "");

        for (int i = 0; i < tokens.size(); ++i)
        {
            auto t = tokens[i];
            if (t.endsWith ("bpm") && t.length() > 3)
            {
                int val = t.dropLastCharacters (3).getIntValue();
                if (val >= 60 && val <= 220)
                    return val;
            }
            if (t == "bpm")
            {
                if (i > 0)
                {
                    int prev = tokens[i - 1].getIntValue();
                    if (prev >= 60 && prev <= 220)
                        return prev;
                }
                if (i + 1 < tokens.size())
                {
                    int next = tokens[i + 1].getIntValue();
                    if (next >= 60 && next <= 220)
                        return next;
                }
            }
            if ((t == "tempo" || t == "speed") && i + 1 < tokens.size())
            {
                int next = tokens[i + 1].getIntValue();
                if (next >= 60 && next <= 220)
                    return next;
            }
        }
        return 0;
    };

    int bpm = searchIn (title);
    if (bpm > 0)
        return bpm;
    return searchIn (description);
}

juce::String YouTubeToTrackAudioProcessor::extractKey (const juce::String& title, const juce::String& description)
{
    auto parseToken = [] (const juce::String& raw) -> juce::String
    {
        auto t = raw.trim().toLowerCase();
        t = t.replace ("♯", "#").replace ("♭", "b");

        if (t.length() < 2 || t.length() > 12)
            return {};

        juce::String note;
        int idx = 0;
        juce::juce_wchar first = t[0];
        if (first < 'a' || first > 'g')
            return {};

        note += juce::CharacterFunctions::toUpperCase (first);
        idx = 1;

        if (idx < t.length() && (t[idx] == '#' || t[idx] == 'b'))
        {
            note += t[idx];
            idx++;
        }

        auto rest = t.substring (idx);
        if (rest == "m" || rest == "min" || rest == "minor" || rest == "moll")
            return note + "m";
        if (rest == "maj" || rest == "major" || rest == "dur")
            return note;

        return {};
    };

    auto searchIn = [&] (const juce::String& text) -> juce::String
    {
        auto tokens = juce::StringArray::fromTokens (text, " \t\r\n,;|()[]{}<>:/\\\"'", "");
        for (int i = 0; i < tokens.size(); ++i)
        {
            auto parsed = parseToken (tokens[i]);
            if (parsed.isNotEmpty())
                return parsed;

            if (i + 1 < tokens.size())
            {
                auto combined = parseToken (tokens[i] + tokens[i + 1]);
                if (combined.isNotEmpty())
                    return combined;
            }
        }
        return {};
    };

    auto k = searchIn (title);
    if (k.isNotEmpty())
        return k;
    return searchIn (description);
}

juce::String YouTubeToTrackAudioProcessor::extractDetune (const juce::String& title, const juce::String& description)
{
    auto searchIn = [] (const juce::String& text) -> juce::String
    {
        auto lower = text.toLowerCase();
        auto tokens = juce::StringArray::fromTokens (lower, " \t\r\n,;|()[]{}:/\\\"'", "");

        for (int i = 0; i < tokens.size(); ++i)
        {
            auto t = tokens[i];
            if (t.contains ("detune"))
            {
                for (int j = juce::jmax (0, i - 2); j <= juce::jmin (tokens.size() - 1, i + 4); ++j)
                {
                    auto cand = tokens[j];
                    if (cand.endsWith ("c") || cand.endsWith ("cents"))
                        cand = cand.upToFirstOccurrenceOf ("c", false, false);
                    int val = cand.getIntValue();
                    if (val != 0 && std::abs (val) <= 100)
                        return (val > 0 ? "+" : "") + juce::String (val) + "c";
                }
            }
            if (t.endsWith ("hz") && t.length() > 2)
            {
                int hz = t.dropLastCharacters (2).getIntValue();
                if (hz >= 415 && hz <= 466 && hz != 440)
                    return juce::String (hz) + "Hz";
            }
            if (t == "hz" && i > 0)
            {
                int hz = tokens[i - 1].getIntValue();
                if (hz >= 415 && hz <= 466 && hz != 440)
                    return juce::String (hz) + "Hz";
            }
        }
        return {};
    };

    auto d = searchIn (title);
    if (d.isNotEmpty())
        return d;
    return searchIn (description);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeToTrackAudioProcessor();
}
