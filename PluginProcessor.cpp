#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>

//==============================================================================
YouTubeToTrackAudioProcessor::YouTubeToTrackAudioProcessor()
    : AudioProcessor(BusesProperties()
#if ! JucePlugin_IsMidiEffect
 #if ! JucePlugin_IsSynth
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
 #endif
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)
#endif
    ),
      workerThread(*this)
{
    workerThread.startThread();
}

YouTubeToTrackAudioProcessor::~YouTubeToTrackAudioProcessor()
{
    workerThread.signalThreadShouldExit();
    workerThread.stopThread(4000);
}

//==============================================================================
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

//==============================================================================
void YouTubeToTrackAudioProcessor::prepareToPlay(double, int) {}
void YouTubeToTrackAudioProcessor::releaseResources() {}

bool YouTubeToTrackAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

void YouTubeToTrackAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, buffer.getNumSamples());
}

//==============================================================================
bool YouTubeToTrackAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* YouTubeToTrackAudioProcessor::createEditor()
{
    return new YouTubeToTrackAudioProcessorEditor(*this);
}

void YouTubeToTrackAudioProcessor::getStateInformation(juce::MemoryBlock&) {}
void YouTubeToTrackAudioProcessor::setStateInformation(const void*, int) {}

//==============================================================================
void YouTubeToTrackAudioProcessor::requestDownload(const juce::String& rawUrl)
{
    juce::String cleaned = cleanUrl(rawUrl);
    if (cleaned.isEmpty())
        return;

    const juce::ScopedLock sl(stateLock);
    pendingUrl = cleaned;
    hasPendingJob = true;
    workerThread.notify();
}

YouTubeToTrackAudioProcessor::DownloadState YouTubeToTrackAudioProcessor::getStateSnapshot()
{
    const juce::ScopedLock sl(stateLock);
    return currentState;
}

void YouTubeToTrackAudioProcessor::updateState(const DownloadState& newState)
{
    const juce::ScopedLock sl(stateLock);
    currentState = newState;
}

juce::String YouTubeToTrackAudioProcessor::cleanUrl(const juce::String& rawUrl)
{
    juce::String url = rawUrl.trim();
    if (!url.startsWithIgnoreCase("http://") && !url.startsWithIgnoreCase("https://"))
        return {};

    if (url.containsIgnoreCase("youtube.com/watch"))
    {
        int ampPos = url.indexOf("&");
        if (ampPos > 0)
            url = url.substring(0, ampPos);
    }
    else if (url.containsIgnoreCase("youtu.be/"))
    {
        int qPos = url.indexOf("?");
        if (qPos > 0)
            url = url.substring(0, qPos);
    }
    else if (url.containsIgnoreCase("soundcloud.com/"))
    {
        int qPos = url.indexOf("?");
        if (qPos > 0)
            url = url.substring(0, qPos);
    }

    return url;
}

juce::String YouTubeToTrackAudioProcessor::extractBpm(const juce::String& text)
{
    std::string s = text.toStdString();
    std::smatch m;

    std::regex r1(R"((\d{2,3})\s*bpm)", std::regex_constants::icase);
    if (std::regex_search(s, m, r1))
    {
        int val = std::stoi(m[1].str());
        if (val >= 55 && val <= 230)
            return juce::String(val);
    }

    std::regex r2(R"((?:bpm|tempo)\s*[:=\-]?\s*(\d{2,3}))", std::regex_constants::icase);
    if (std::regex_search(s, m, r2))
    {
        int val = std::stoi(m[1].str());
        if (val >= 55 && val <= 230)
            return juce::String(val);
    }

    return {};
}

juce::String YouTubeToTrackAudioProcessor::extractKey(const juce::String& text)
{
    std::string s = text.toStdString();
    std::smatch m;

    std::regex r1(R"((?:key|scale|tonacja)\s*[:=\-]?\s*([A-G](?:#|b)?)\s*(minor|min|moll|major|maj|dur|m)?)", std::regex_constants::icase);
    if (std::regex_search(s, m, r1))
    {
        juce::String root(m[1].str());
        root = root.substring(0, 1).toUpperCase() + root.substring(1);
        juce::String qual = juce::String(m[2].str()).toLowerCase();
        if (qual == "minor" || qual == "min" || qual == "moll" || qual == "m")
            return root + "m";
        return root;
    }

    std::regex r2(R"((?:^|[\s,\(\)\[\]\-\|\/"])([A-G](?:#|b)?)\s*(minor|min|moll|major|maj|dur|m)(?:$|[\s,\(\)\[\]\-\|\/"]))", std::regex_constants::icase);
    if (std::regex_search(s, m, r2))
    {
        juce::String root(m[1].str());
        root = root.substring(0, 1).toUpperCase() + root.substring(1);
        juce::String qual = juce::String(m[2].str()).toLowerCase();
        if (qual == "minor" || qual == "min" || qual == "moll" || qual == "m")
            return root + "m";
        return root;
    }

    return {};
}

juce::String YouTubeToTrackAudioProcessor::extractDetune(const juce::String& text)
{
    std::string s = text.toStdString();
    std::smatch m;

    std::regex r1(R"(detun(?:e|ed)?(?:\s+by)?\s*[:=\-]?\s*([+\-]?\d{1,3})\s*(?:c|cents?|centy|cent[oó]w)?)", std::regex_constants::icase);
    if (std::regex_search(s, m, r1))
    {
        juce::String val(m[1].str());
        if (!val.startsWithChar('+') && !val.startsWithChar('-'))
            val = "+" + val;
        return val + "c";
    }

    std::regex r2(R"(([+\-]\d{1,3})\s*(?:c|cents?|centy))", std::regex_constants::icase);
    if (std::regex_search(s, m, r2))
        return juce::String(m[1].str()) + "c";

    std::regex r3(R"((4[0-9]{2})\s*hz)", std::regex_constants::icase);
    if (std::regex_search(s, m, r3))
        return juce::String(m[1].str()) + "Hz";

    return {};
}

juce::String YouTubeToTrackAudioProcessor::sanitizeFilename(const juce::String& name)
{
    juce::String out = name;
    const juce::String illegal = "<>:"/\\|?*";
    for (int i = 0; i < illegal.length(); ++i)
        out = out.replaceCharacter(illegal[i], ' ');

    while (out.contains("  "))
        out = out.replace("  ", " ");

    return out.trim();
}

juce::File YouTubeToTrackAudioProcessor::getBinDirectory()
{
    auto appData = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    auto dir = appData.getChildFile("YouTubeToTrack").getChildFile("bin");
    dir.createDirectory();
    return dir;
}

juce::File YouTubeToTrackAudioProcessor::getOutputDirectory()
{
    auto homeDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    auto dir = homeDir.getChildFile("Downloads").getChildFile("YouTube to Track");
    dir.createDirectory();
    return dir;
}

bool YouTubeToTrackAudioProcessor::ensureDependenciesInstalled()
{
    auto binDir = getBinDirectory();

#if JUCE_WINDOWS
    auto ytdlpExe  = binDir.getChildFile("yt-dlp.exe");
    auto ffmpegExe = binDir.getChildFile("ffmpeg.exe");
    auto denoExe   = binDir.getChildFile("deno.exe");

    if (ytdlpExe.existsAsFile() && ffmpegExe.existsAsFile() && denoExe.existsAsFile())
        return true;

    DownloadState st = getStateSnapshot();
    st.isBusy = true;
    st.statusText = "Pobieranie narzedzi (pierwszy start)...";
    updateState(st);

    juce::String psScript;
    psScript << "$ErrorActionPreference = 'Stop'; "
             << "$bin = '" << binDir.getFullPathName().replace("'", "''") << "'; "
             << "if (!(Test-Path "$bin\yt-dlp.exe")) { Invoke-WebRequest -Uri 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe' -OutFile "$bin\yt-dlp.exe" }; "
             << "if (!(Test-Path "$bin\ffmpeg.exe")) { "
             << "  $zip = "$env:TEMP\ffmpeg_yt.zip"; "
             << "  Invoke-WebRequest -Uri 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip' -OutFile $zip; "
             << "  Expand-Archive -Path $zip -DestinationPath "$env:TEMP\ffmpeg_yt_ext" -Force; "
             << "  $ff = Get-ChildItem -Path "$env:TEMP\ffmpeg_yt_ext" -Filter 'ffmpeg.exe' -Recurse | Select-Object -First 1; "
             << "  if ($ff) { Copy-Item $ff.FullName "$bin\ffmpeg.exe" -Force }; "
             << "  Remove-Item $zip -Force -ErrorAction SilentlyContinue; "
             << "  Remove-Item "$env:TEMP\ffmpeg_yt_ext" -Recurse -Force -ErrorAction SilentlyContinue; "
             << "}; "
             << "if (!(Test-Path "$bin\deno.exe")) { "
             << "  $dzip = "$env:TEMP\deno_yt.zip"; "
             << "  Invoke-WebRequest -Uri 'https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip' -OutFile $dzip; "
             << "  Expand-Archive -Path $dzip -DestinationPath $bin -Force; "
             << "  Remove-Item $dzip -Force -ErrorAction SilentlyContinue; "
             << "};";

    juce::ChildProcess proc;
    if (proc.start(juce::StringArray { "powershell", "-NoProfile", "-WindowStyle", "Hidden", "-Command", psScript }))
        proc.waitForProcessToFinish(300000);

    return ytdlpExe.existsAsFile() && ffmpegExe.existsAsFile();

#elif JUCE_MAC
    auto ytdlpBin  = binDir.getChildFile("yt-dlp");
    auto ffmpegBin = binDir.getChildFile("ffmpeg");
    auto denoBin   = binDir.getChildFile("deno");

    if (ytdlpBin.existsAsFile() && ffmpegBin.existsAsFile() && denoBin.existsAsFile())
        return true;

    DownloadState st = getStateSnapshot();
    st.isBusy = true;
    st.statusText = "Pobieranie narzedzi (pierwszy start)...";
    updateState(st);

    juce::String shScript;
    shScript << "set -e; "
             << "BIN="" << binDir.getFullPathName() << ""; "
             << "if [ ! -f "$BIN/yt-dlp" ]; then curl -L "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos" -o "$BIN/yt-dlp" && chmod +x "$BIN/yt-dlp"; fi; "
             << "if [ ! -f "$BIN/ffmpeg" ]; then curl -L "https://evermeet.cx/ffmpeg/getrelease/zip" -o /tmp/ffmpeg_yt.zip && unzip -o /tmp/ffmpeg_yt.zip -d "$BIN" && chmod +x "$BIN/ffmpeg" && rm -f /tmp/ffmpeg_yt.zip; fi; "
             << "if [ ! -f "$BIN/deno" ]; then "
             << "  ARCH=$(uname -m); "
             << "  if [ "$ARCH" = "arm64" ]; then DURL="https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip"; "
             << "  else DURL="https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip"; fi; "
             << "  curl -L "$DURL" -o /tmp/deno_yt.zip && unzip -o /tmp/deno_yt.zip -d "$BIN" && chmod +x "$BIN/deno" && rm -f /tmp/deno_yt.zip; "
             << "fi;";

    juce::ChildProcess proc;
    if (proc.start(juce::StringArray { "/bin/bash", "-c", shScript }))
        proc.waitForProcessToFinish(300000);

    return ytdlpBin.existsAsFile() && ffmpegBin.existsAsFile();
#else
    return false;
#endif
}

void YouTubeToTrackAudioProcessor::runDownloadJob(const juce::String& url)
{
    DownloadState st;
    st.isBusy = true;
    st.statusText = "Sprawdzanie narzedzi...";
    updateState(st);

    if (!ensureDependenciesInstalled())
    {
        st.isBusy = false;
        st.statusText = "Blad pobierania yt-dlp / ffmpeg";
        updateState(st);
        return;
    }

    st.statusText = "Pobieranie z YouTube...";
    updateState(st);

    auto binDir = getBinDirectory();
    auto outDir = getOutputDirectory();
    juce::String jobId = "ytt_" + juce::String(juce::Time::currentTimeMillis());

#if JUCE_WINDOWS
    auto ytdlpExe  = binDir.getChildFile("yt-dlp.exe");
    auto ffmpegExe = binDir.getChildFile("ffmpeg.exe");
    auto denoExe   = binDir.getChildFile("deno.exe");
#else
    auto ytdlpExe  = binDir.getChildFile("yt-dlp");
    auto ffmpegExe = binDir.getChildFile("ffmpeg");
    auto denoExe   = binDir.getChildFile("deno");
#endif

    juce::String outTemplate = outDir.getChildFile("%(title)s [" + jobId + "].%(ext)s").getFullPathName();

    juce::StringArray args;
    args.add(ytdlpExe.getFullPathName());
    args.add("--no-playlist");
    args.add("-f");
    args.add("bestaudio/best");
    args.add("-x");
    args.add("--audio-format");
    args.add("wav");
    args.add("--ffmpeg-location");
    args.add(ffmpegExe.getFullPathName());
    args.add("--postprocessor-args");
    args.add("ExtractAudio:-ar 48000 -acodec pcm_s24le");
    args.add("--write-info-json");
    args.add("--no-warnings");
    args.add("-o");
    args.add(outTemplate);

    if (denoExe.existsAsFile())
    {
        args.add("--js-runtimes");
        args.add("deno:" + denoExe.getFullPathName());
    }

    args.add(url);

    juce::ChildProcess proc;
    if (!proc.start(args))
    {
        st.isBusy = false;
        st.statusText = "Nie udalo sie uruchomic yt-dlp";
        updateState(st);
        return;
    }

    proc.waitForProcessToFinish(180000);

    juce::File wavFile;
    juce::File jsonFile;

    for (const auto& entry : juce::RangedDirectoryIterator(outDir, false, "*" + jobId + "*"))
    {
        auto f = entry.getFile();
        if (f.hasFileExtension(".wav"))
            wavFile = f;
        else if (f.getFileName().endsWithIgnoreCase(".info.json"))
            jsonFile = f;
    }

    if (!wavFile.existsAsFile() || wavFile.getSize() < 1024)
    {
        if (jsonFile.existsAsFile()) jsonFile.deleteFile();
        st.isBusy = false;
        st.statusText = "Blad pobierania pliku audio";
        updateState(st);
        return;
    }

    juce::String titleText;
    juce::String descText;

    if (jsonFile.existsAsFile())
    {
        auto parsed = juce::JSON::parse(jsonFile);
        if (auto* obj = parsed.getDynamicObject())
        {
            titleText = obj->getProperty("title").toString();
            descText  = obj->getProperty("description").toString();
        }
        jsonFile.deleteFile();
    }

    if (titleText.isEmpty())
    {
        titleText = wavFile.getFileNameWithoutExtension().replace(" [" + jobId + "]", "");
    }

    juce::String bpm    = extractBpm(titleText);
    if (bpm.isEmpty())    bpm    = extractBpm(descText);

    juce::String key    = extractKey(titleText);
    if (key.isEmpty())    key    = extractKey(descText);

    juce::String detune = extractDetune(titleText);
    if (detune.isEmpty()) detune = extractDetune(descText);

    juce::StringArray tagParts;
    if (bpm.isNotEmpty())    tagParts.add(bpm + " BPM");
    if (key.isNotEmpty())    tagParts.add(key);
    if (detune.isNotEmpty()) tagParts.add(detune);

    juce::String cleanTitle = sanitizeFilename(titleText);
    if (cleanTitle.isEmpty()) cleanTitle = "YouTube_Audio";

    juce::String finalBaseName = cleanTitle;
    if (tagParts.size() > 0)
        finalBaseName += " [" + tagParts.joinIntoString(" | ") + "]";

    juce::File finalFile = outDir.getChildFile(finalBaseName + ".wav");
    if (finalFile.existsAsFile())
        finalFile.deleteFile();

    if (wavFile.moveFileTo(finalFile))
        wavFile = finalFile;

    st.isBusy = false;
    st.statusText = "Gotowe! Przeciagnij do DAW:";
    st.bpmText = bpm.isNotEmpty() ? (bpm + " BPM") : "-";
    st.keyText = key.isNotEmpty()
                   ? (detune.isNotEmpty() ? (key + " (" + detune + ")") : key)
                   : (detune.isNotEmpty() ? ("x (" + detune + ")") : "-");
    st.readyFile = wavFile;
    updateState(st);
}

//==============================================================================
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

        if (urlToProcess.isNotEmpty())
        {
            owner.runDownloadJob(urlToProcess);
        }
        else
        {
            wait(250);
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeToTrackAudioProcessor();
}
