#include "PluginProcessor.h"
#include "PluginEditor.h"

YouTubeToTrackAudioProcessor::YouTubeToTrackAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      workerThread("YouTubeToTrackWorker")
{
    workerThread.startThread();
}

YouTubeToTrackAudioProcessor::~YouTubeToTrackAudioProcessor()
{
    workerThread.stopThread(4000);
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
    for (int i = getTotalNumInputChannels(); i < getTotalNumOutputChannels(); ++i)
        buffer.clear(i, 0, buffer.getNumSamples());
}

bool YouTubeToTrackAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* YouTubeToTrackAudioProcessor::createEditor()
{
    return new YouTubeToTrackAudioProcessorEditor(*this);
}

void YouTubeToTrackAudioProcessor::getStateInformation(juce::MemoryBlock&) {}
void YouTubeToTrackAudioProcessor::setStateInformation(const void*, int) {}

YouTubeToTrackAudioProcessor::StateSnapshot YouTubeToTrackAudioProcessor::getStateSnapshot()
{
    const juce::ScopedLock sl(stateLock);
    return currentState;
}

void YouTubeToTrackAudioProcessor::setStatus(const juce::String& status, bool busy)
{
    const juce::ScopedLock sl(stateLock);
    currentState.statusText = status;
    currentState.isBusy = busy;
}

juce::File YouTubeToTrackAudioProcessor::getBinDirectory()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("YouTubeToTrack")
                   .getChildFile("bin");
    dir.createDirectory();
    return dir;
}

juce::File YouTubeToTrackAudioProcessor::getOutputDirectory()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                   .getChildFile("Downloads")
                   .getChildFile("YouTube to Track");
    dir.createDirectory();
    return dir;
}

juce::String YouTubeToTrackAudioProcessor::cleanUrl(const juce::String& raw)
{
    auto trimmed = raw.trim();
    if (!trimmed.startsWithIgnoreCase("http://") && !trimmed.startsWithIgnoreCase("https://"))
        return {};

    int ampIdx = trimmed.indexOfChar('&');
    if (ampIdx > 0)
        trimmed = trimmed.substring(0, ampIdx);

    return trimmed.trim();
}

juce::String YouTubeToTrackAudioProcessor::sanitizeFilename(const juce::String& raw)
{
    juce::String out = raw;
    const juce::String illegal = "<>:\"/\\|?*";
    for (int i = 0; i < illegal.length(); ++i)
        out = out.replaceCharacter(illegal[i], ' ');

    while (out.contains("  "))
        out = out.replace("  ", " ");

    return out.trim();
}

bool YouTubeToTrackAudioProcessor::downloadAndExtractZip(const juce::String& url, const juce::File& targetDir, const juce::StringArray& filesToKeep)
{
    auto tempZip = targetDir.getChildFile("temp_" + juce::String(juce::Random::getSystemRandom().nextInt(999999)) + ".zip");

    juce::URL downloadUrl(url);
    std::unique_ptr<juce::InputStream> stream(downloadUrl.createInputStream(
        juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
            .withConnectionTimeoutMs(30000)));

    if (stream == nullptr)
        return false;

    {
        juce::FileOutputStream outStream(tempZip);
        if (!outStream.openedOk())
            return false;
        outStream.writeFromInputStream(*stream, -1);
    }

    juce::ZipFile zip(tempZip);
    if (zip.getNumEntries() <= 0)
    {
        tempZip.deleteFile();
        return false;
    }

    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        auto* entry = zip.getEntry(i);
        if (entry == nullptr)
            continue;

        auto entryName = juce::File::createFileWithoutCheckingPath(entry->filename).getFileName();
        for (const auto& wanted : filesToKeep)
        {
            if (entryName.equalsIgnoreCase(wanted))
            {
                auto destFile = targetDir.getChildFile(wanted);
                zip.uncompressEntry(i, targetDir, true);
                auto extracted = targetDir.getChildFile(entry->filename);
                if (extracted.existsAsFile() && extracted != destFile)
                {
                    extracted.moveFileTo(destFile);
                }
               #if !JUCE_WINDOWS
                destFile.setExecutePermission(true);
               #endif
            }
        }
    }

    tempZip.deleteFile();
    return true;
}

bool YouTubeToTrackAudioProcessor::ensureDependenciesInstalled()
{
    auto binDir = getBinDirectory();

   #if JUCE_WINDOWS
    auto ytdlp = binDir.getChildFile("yt-dlp.exe");
    auto ffmpeg = binDir.getChildFile("ffmpeg.exe");
    auto deno = binDir.getChildFile("deno.exe");

    if (!ytdlp.existsAsFile())
    {
        setStatus("Pobieranie yt-dlp (pierwsze uruchomienie)...", true);
        juce::URL url("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe");
        if (!url.downloadToFile(ytdlp))
            return false;
    }

    if (!ffmpeg.existsAsFile())
    {
        setStatus("Pobieranie ffmpeg (pierwsze uruchomienie)...", true);
        if (!downloadAndExtractZip(
                "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip",
                binDir,
                { "ffmpeg.exe", "ffprobe.exe" }))
            return false;
    }

    if (!deno.existsAsFile())
    {
        setStatus("Pobieranie deno (pierwsze uruchomienie)...", true);
        if (!downloadAndExtractZip(
                "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip",
                binDir,
                { "deno.exe" }))
            return false;
    }

    return ytdlp.existsAsFile() && ffmpeg.existsAsFile();

   #else
    auto ytdlp = binDir.getChildFile("yt-dlp");
    auto ffmpeg = binDir.getChildFile("ffmpeg");
    auto deno = binDir.getChildFile("deno");

    if (!ytdlp.existsAsFile())
    {
        setStatus("Pobieranie yt-dlp (pierwsze uruchomienie)...", true);
        juce::URL url("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos");
        if (!url.downloadToFile(ytdlp))
            return false;
        ytdlp.setExecutePermission(true);
    }

    if (!ffmpeg.existsAsFile())
    {
        setStatus("Pobieranie ffmpeg (pierwsze uruchomienie)...", true);
        if (!downloadAndExtractZip(
                "https://evermeet.cx/ffmpeg/getrelease/zip",
                binDir,
                { "ffmpeg" }))
            return false;
    }

    if (!deno.existsAsFile())
    {
        setStatus("Pobieranie deno (pierwsze uruchomienie)...", true);
        juce::String denoUrl = "https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip";
       #if JUCE_INTEL
        denoUrl = "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip";
       #endif
        if (!downloadAndExtractZip(denoUrl, binDir, { "deno" }))
            return false;
    }

    return ytdlp.existsAsFile() && ffmpeg.existsAsFile();
   #endif
}

juce::String YouTubeToTrackAudioProcessor::extractBpm(const juce::String& text)
{
    auto lower = text.toLowerCase();
    juce::StringArray tokens;
    tokens.addTokens(lower, " \t\r\n()[]{}|,-_/\\:;\"'?!", "");

    for (int i = 0; i < tokens.size(); ++i)
    {
        auto tok = tokens[i];
        if (tok.endsWith("bpm"))
        {
            auto numPart = tok.dropLastCharacters(3);
            int val = numPart.getIntValue();
            if (val >= 55 && val <= 230)
                return juce::String(val);
        }
        if (tok == "bpm" || tok == "tempo")
        {
            if (i > 0)
            {
                int prev = tokens[i - 1].getIntValue();
                if (prev >= 55 && prev <= 230)
                    return juce::String(prev);
            }
            if (i + 1 < tokens.size())
            {
                int next = tokens[i + 1].getIntValue();
                if (next >= 55 && next <= 230)
                    return juce::String(next);
            }
        }
    }
    return {};
}

juce::String YouTubeToTrackAudioProcessor::parseKeyToken(const juce::String& rawToken)
{
    auto t = rawToken.trim();
    if (t.isEmpty() || t.length() > 14)
        return {};

    t = t.replace("♯", "#").replace("♭", "b");

    juce::String note;
    int pos = 0;
    juce::juce_wchar first = juce::CharacterFunctions::toUpperCase(t[0]);
    if (first < 'A' || first > 'G')
        return {};

    note += first;
    pos = 1;

    if (pos < t.length() && (t[pos] == '#' || t[pos] == 'b'))
    {
        note += t[pos];
        pos++;
    }

    auto rest = t.substring(pos).toLowerCase();
    if (rest.isEmpty())
        return note;

    if (rest == "m" || rest == "min" || rest == "minor" || rest == "moll")
        return note + "m";

    if (rest == "maj" || rest == "major" || rest == "dur")
        return note;

    return {};
}

juce::String YouTubeToTrackAudioProcessor::extractKey(const juce::String& text)
{
    auto cleaned = text.replace("\"", " ").replace("'", " ").replace("\\", " ");
    juce::StringArray tokens;
    tokens.addTokens(cleaned, " \t\r\n()[]{}|,-_/:;?!", "");

    for (int i = 0; i < tokens.size(); ++i)
    {
        auto low = tokens[i].toLowerCase();
        if (low == "key" || low == "scale" || low == "tonacja")
        {
            if (i + 1 < tokens.size())
            {
                auto k = parseKeyToken(tokens[i + 1]);
                if (k.isNotEmpty())
                    return k;
                if (i + 2 < tokens.size())
                {
                    auto k2 = parseKeyToken(tokens[i + 1] + tokens[i + 2]);
                    if (k2.isNotEmpty())
                        return k2;
                }
            }
        }
    }

    for (int i = 0; i < tokens.size(); ++i)
    {
        auto tok = tokens[i];
        auto low = tok.toLowerCase();

        if (low.endsWith("min") || low.endsWith("minor") || low.endsWith("maj") || low.endsWith("major")
            || (tok.length() >= 2 && tok.length() <= 3 && low.endsWith("m") && low != "bpm" && low != "am" && low != "pm"))
        {
            auto k = parseKeyToken(tok);
            if (k.isNotEmpty())
                return k;
        }

        if (i + 1 < tokens.size())
        {
            auto nextLow = tokens[i + 1].toLowerCase();
            if (nextLow == "min" || nextLow == "minor" || nextLow == "maj" || nextLow == "major" || nextLow == "moll" || nextLow == "dur")
            {
                auto k = parseKeyToken(tok + tokens[i + 1]);
                if (k.isNotEmpty())
                    return k;
            }
        }
    }

    return {};
}

juce::String YouTubeToTrackAudioProcessor::extractDetune(const juce::String& text)
{
    auto lower = text.toLowerCase();
    juce::StringArray tokens;
    tokens.addTokens(lower, " \t\r\n()[]{}|,-_/:;\"'?!", "");

    for (int i = 0; i < tokens.size(); ++i)
    {
        auto tok = tokens[i];
        if (tok.contains("detune"))
        {
            for (int j = i + 1; j <= juce::jmin(i + 4, tokens.size() - 1); ++j)
            {
                auto next = tokens[j];
                if (next.endsWith("c") || next.endsWith("cents") || next.endsWith("cent"))
                {
                    auto num = next.initialSectionContainingOnly("+-0123456789");
                    if (num.isNotEmpty())
                        return (num.startsWith("+") || num.startsWith("-") ? num : "+" + num) + "c";
                }
                auto num = next.initialSectionContainingOnly("+-0123456789");
                if (num.isNotEmpty() && num != "+" && num != "-")
                {
                    int val = num.getIntValue();
                    if (val >= -100 && val <= 100 && val != 0)
                        return (num.startsWith("+") || num.startsWith("-") ? num : "+" + num) + "c";
                }
            }
        }

        if (tok.endsWith("hz"))
        {
            int hz = tok.dropLastCharacters(2).getIntValue();
            if (hz >= 415 && hz <= 466 && hz != 440)
                return juce::String(hz) + "Hz";
        }
    }

    return {};
}

void YouTubeToTrackAudioProcessor::startDownloadFromClipboardOrUrl(const juce::String& manualUrl)
{
    juce::String rawClip = juce::SystemClipboard::getTextFromClipboard();
    juce::String url = cleanUrl(manualUrl.isNotEmpty() ? manualUrl : rawClip);

    if (url.isEmpty())
    {
        setStatus("Wklej poprawny link YouTube / SoundCloud", false);
        return;
    }

    // Zachowaj oryginalny schowek
    if (rawClip.isNotEmpty())
        juce::SystemClipboard::copyTextToClipboard(rawClip);

    {
        const juce::ScopedLock sl(stateLock);
        currentState.urlToProcess = url;
        currentState.isBusy = true;
        currentState.statusText = "Przygotowanie pobierania...";
        currentState.bpmText = "-";
        currentState.keyText = "-";
        currentState.readyFile = juce::File();
    }

    workerThread.notify();
}

void YouTubeToTrackAudioProcessor::processJob(const juce::String& url)
{
    if (!ensureDependenciesInstalled())
    {
        setStatus("Blad pobierania narzedzi (yt-dlp / ffmpeg)", false);
        return;
    }

    auto binDir = getBinDirectory();
    auto outDir = getOutputDirectory();
    auto jobId = "yt_" + juce::String(juce::Time::currentTimeMillis());

   #if JUCE_WINDOWS
    auto ytdlp = binDir.getChildFile("yt-dlp.exe");
   #else
    auto ytdlp = binDir.getChildFile("yt-dlp");
   #endif

    setStatus("Pobieranie i konwersja do 24-bit WAV...", true);

    auto outTemplate = outDir.getChildFile("%(title)s [" + jobId + "].%(ext)s").getFullPathName();

    juce::StringArray args;
    args.add(ytdlp.getFullPathName());
    args.add("--no-playlist");
    args.add("--ffmpeg-location");
    args.add(binDir.getFullPathName());
    args.add("--write-info-json");
    args.add("-x");
    args.add("--audio-format");
    args.add("wav");
    args.add("--audio-quality");
    args.add("0");
    args.add("--postprocessor-args");
    args.add("ExtractAudio:-acodec pcm_s24le -ar 48000");
    args.add("-o");
    args.add(outTemplate);
    args.add(url);

    juce::ChildProcess proc;
    if (!proc.start(args))
    {
        setStatus("Nie udalo sie uruchomic yt-dlp", false);
        return;
    }

    auto processOutput = proc.readAllProcessOutput();
    proc.waitForProcessToFinish(180000);

    juce::File downloadedWav;
    juce::File infoJson;

    for (const auto& f : outDir.findChildFiles(juce::File::findFiles, false))
    {
        if (f.getFileName().contains("[" + jobId + "]"))
        {
            if (f.hasFileExtension("wav"))
                downloadedWav = f;
            else if (f.getFileName().endsWithIgnoreCase(".info.json"))
                infoJson = f;
        }
    }

    if (!downloadedWav.existsAsFile())
    {
        setStatus("Blad pobierania z linku", false);
        return;
    }

    juce::String title = downloadedWav.getFileNameWithoutExtension().replace(" [" + jobId + "]", "");
    juce::String description;

    if (infoJson.existsAsFile())
    {
        auto jsonVar = juce::JSON::parse(infoJson);
        if (auto* obj = jsonVar.getDynamicObject())
        {
            if (obj->hasProperty("title"))
                title = obj->getProperty("title").toString();
            if (obj->hasProperty("description"))
                description = obj->getProperty("description").toString();
        }
        infoJson.deleteFile();
    }

    auto combinedMeta = title + "\n" + description;
    auto bpm = extractBpm(combinedMeta);
    auto key = extractKey(combinedMeta);
    auto detune = extractDetune(combinedMeta);

    juce::StringArray tags;
    if (bpm.isNotEmpty())
        tags.add(bpm + " BPM");

    juce::String keyDisplay = "-";
    if (key.isNotEmpty() && detune.isNotEmpty())
    {
        tags.add(key);
        tags.add(detune);
        keyDisplay = key + " (" + detune + ")";
    }
    else if (key.isNotEmpty())
    {
        tags.add(key);
        keyDisplay = key;
    }
    else if (detune.isNotEmpty())
    {
        tags.add(detune);
        keyDisplay = "x (" + detune + ")";
    }

    auto cleanTitle = sanitizeFilename(title);
    if (cleanTitle.isEmpty())
        cleanTitle = "YouTube_Audio";

    juce::String finalBaseName = cleanTitle;
    if (tags.size() > 0)
        finalBaseName += " [" + tags.joinIntoString(" | ") + "]";

    auto finalWav = outDir.getChildFile(finalBaseName + ".wav");
    if (finalWav.existsAsFile())
        finalWav.deleteFile();

    if (downloadedWav.moveFileTo(finalWav))
        downloadedWav = finalWav;

    {
        const juce::ScopedLock sl(stateLock);
        currentState.isBusy = false;
        currentState.statusText = "Gotowe! Przeciagnij plik do DAW";
        currentState.bpmText = bpm.isNotEmpty() ? (bpm + " BPM") : "-";
        currentState.keyText = keyDisplay;
        currentState.readyFile = downloadedWav;
    }
}

void YouTubeToTrackAudioProcessor::WorkerThread::run()
{
    while (!threadShouldExit())
    {
        juce::String urlToRun;
        {
            const juce::ScopedLock sl(owner.stateLock);
            urlToRun = owner.currentState.urlToProcess;
            owner.currentState.urlToProcess.clear();
        }

        if (urlToRun.isNotEmpty())
            owner.processJob(urlToRun);
        else
            wait(250);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeToTrackAudioProcessor();
}
