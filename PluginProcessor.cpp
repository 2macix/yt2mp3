#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>

YouTubeToTrackAudioProcessor::YouTubeToTrackAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      Thread ("YTT_Worker")
{
    getBinDir().createDirectory();
    getMediaDir().createDirectory();
    currentTask.store(TaskType::InstallTools);
    busy.store(true);
    startThread();
}

YouTubeToTrackAudioProcessor::~YouTubeToTrackAudioProcessor()
{
    stopThread(15000);
}

void YouTubeToTrackAudioProcessor::prepareToPlay (double, int) {}
void YouTubeToTrackAudioProcessor::releaseResources() {}

bool YouTubeToTrackAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void YouTubeToTrackAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    buffer.clear();
}

juce::AudioProcessorEditor* YouTubeToTrackAudioProcessor::createEditor()
{
    return new YouTubeToTrackAudioProcessorEditor (*this);
}

void YouTubeToTrackAudioProcessor::getStateInformation (juce::MemoryBlock&) {}
void YouTubeToTrackAudioProcessor::setStateInformation (const void*, int) {}

juce::File YouTubeToTrackAudioProcessor::getAppDataDir() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("YouTubeToTrack");
}

juce::File YouTubeToTrackAudioProcessor::getBinDir() const
{
    return getAppDataDir().getChildFile("bin");
}

juce::File YouTubeToTrackAudioProcessor::getMediaDir() const
{
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("YouTubeToTrack");
}

juce::String YouTubeToTrackAudioProcessor::cleanUrl(const juce::String& raw)
{
    auto trimmed = raw.trim();
    if (!trimmed.startsWithIgnoreCase("http://") && !trimmed.startsWithIgnoreCase("https://"))
        return {};

    int spaceIdx = trimmed.indexOfAnyOf(" \r\n\t");
    if (spaceIdx > 0)
        trimmed = trimmed.substring(0, spaceIdx);

    if (trimmed.containsIgnoreCase("youtube.com") || trimmed.containsIgnoreCase("youtu.be"))
    {
        int ampIdx = trimmed.indexOfChar('&');
        if (ampIdx > 0)
            trimmed = trimmed.substring(0, ampIdx);
        if (trimmed.containsIgnoreCase("youtu.be/"))
        {
            int qIdx = trimmed.indexOfChar('?');
            if (qIdx > 0)
                trimmed = trimmed.substring(0, qIdx);
        }
    }
    return trimmed;
}

void YouTubeToTrackAudioProcessor::startDownload(const juce::String& rawUrl)
{
    if (busy.load())
        return;

    auto url = cleanUrl(rawUrl);
    if (url.isEmpty())
    {
        const juce::ScopedLock sl(stateLock);
        statusText = "Nieprawidlowy link (tylko YouTube / SoundCloud).";
        return;
    }

    {
        const juce::ScopedLock sl(stateLock);
        pendingUrl = url;
        tempoText.clear();
        keyText.clear();
        downloadedFile = juce::File();
        statusText = "Pobieranie...";
    }

    currentTask.store(TaskType::Download);
    busy.store(true);
    if (!isThreadRunning())
        startThread();
    else
        notify();
}

juce::String YouTubeToTrackAudioProcessor::getStatusText() const { const juce::ScopedLock sl(stateLock); return statusText; }
juce::String YouTubeToTrackAudioProcessor::getTempoText() const  { const juce::ScopedLock sl(stateLock); return tempoText; }
juce::String YouTubeToTrackAudioProcessor::getKeyText() const    { const juce::ScopedLock sl(stateLock); return keyText; }
juce::File YouTubeToTrackAudioProcessor::getDownloadedFile() const { const juce::ScopedLock sl(stateLock); return downloadedFile; }

void YouTubeToTrackAudioProcessor::run()
{
    while (!threadShouldExit())
    {
        auto task = currentTask.load();
        if (task == TaskType::InstallTools)
        {
            ensureToolsInstalled();
            currentTask.store(TaskType::None);
            busy.store(false);
        }
        else if (task == TaskType::Download)
        {
            juce::String url;
            {
                const juce::ScopedLock sl(stateLock);
                url = pendingUrl;
            }
            processDownloadTask(url);
            currentTask.store(TaskType::None);
            busy.store(false);
        }
        wait(500);
    }
}

static bool downloadBinaryToFile(const juce::String& urlStr, const juce::File& targetFile)
{
    juce::URL url(urlStr);
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                       .withConnectionTimeoutMs(30000)
                       .withNumRedirectsToFollow(10);
    std::unique_ptr<juce::InputStream> stream(url.createInputStream(options));
    if (!stream)
        return false;

    targetFile.deleteFile();
    juce::FileOutputStream out(targetFile);
    if (!out.openedOk())
        return false;

    out.writeFromInputStream(*stream, -1);
    out.flush();
    return targetFile.existsAsFile() && targetFile.getSize() > 100000;
}

void YouTubeToTrackAudioProcessor::ensureToolsInstalled()
{
    auto bin = getBinDir();
#if JUCE_WINDOWS
    auto ytdlp = bin.getChildFile("yt-dlp.exe");
    auto ffmpeg = bin.getChildFile("ffmpeg.exe");
    auto deno = bin.getChildFile("deno.exe");

    if (!ytdlp.existsAsFile())
    {
        { const juce::ScopedLock sl(stateLock); statusText = "Pierwszy start: pobieranie yt-dlp..."; }
        downloadBinaryToFile("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe", ytdlp);
    }
    if (!ffmpeg.existsAsFile())
    {
        { const juce::ScopedLock sl(stateLock); statusText = "Pierwszy start: pobieranie ffmpeg..."; }
        auto zipFile = bin.getChildFile("ffmpeg_tmp.zip");
        if (downloadBinaryToFile("https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip", zipFile))
        {
            juce::ZipFile zip(zipFile);
            for (int i = 0; i < zip.getNumEntries(); ++i)
            {
                auto* entry = zip.getEntry(i);
                if (entry != nullptr && entry->filename.endsWithIgnoreCase("bin/ffmpeg.exe"))
                {
                    std::unique_ptr<juce::InputStream> zs(zip.createStreamForEntry(i));
                    if (zs)
                    {
                        juce::FileOutputStream out(ffmpeg);
                        out.writeFromInputStream(*zs, -1);
                    }
                    break;
                }
            }
            zipFile.deleteFile();
        }
    }
    if (!deno.existsAsFile())
    {
        { const juce::ScopedLock sl(stateLock); statusText = "Pierwszy start: pobieranie deno..."; }
        auto zipFile = bin.getChildFile("deno_tmp.zip");
        if (downloadBinaryToFile("https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip", zipFile))
        {
            juce::ZipFile zip(zipFile);
            for (int i = 0; i < zip.getNumEntries(); ++i)
            {
                auto* entry = zip.getEntry(i);
                if (entry != nullptr && entry->filename.equalsIgnoreCase("deno.exe"))
                {
                    std::unique_ptr<juce::InputStream> zs(zip.createStreamForEntry(i));
                    if (zs)
                    {
                        juce::FileOutputStream out(deno);
                        out.writeFromInputStream(*zs, -1);
                    }
                    break;
                }
            }
            zipFile.deleteFile();
        }
    }
#elif JUCE_MAC
    auto ytdlp = bin.getChildFile("yt-dlp");
    auto ffmpeg = bin.getChildFile("ffmpeg");
    auto deno = bin.getChildFile("deno");

    if (!ytdlp.existsAsFile())
    {
        { const juce::ScopedLock sl(stateLock); statusText = "Pierwszy start: pobieranie yt-dlp..."; }
        if (downloadBinaryToFile("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos", ytdlp))
            ytdlp.setExecutePermission(true);
    }
    if (!ffmpeg.existsAsFile())
    {
        { const juce::ScopedLock sl(stateLock); statusText = "Pierwszy start: pobieranie ffmpeg..."; }
        auto zipFile = bin.getChildFile("ffmpeg_mac.zip");
        if (downloadBinaryToFile("https://evermeet.cx/ffmpeg/getrelease/zip", zipFile))
        {
            juce::ZipFile zip(zipFile);
            for (int i = 0; i < zip.getNumEntries(); ++i)
            {
                auto* entry = zip.getEntry(i);
                if (entry != nullptr && entry->filename.equalsIgnoreCase("ffmpeg"))
                {
                    std::unique_ptr<juce::InputStream> zs(zip.createStreamForEntry(i));
                    if (zs)
                    {
                        juce::FileOutputStream out(ffmpeg);
                        out.writeFromInputStream(*zs, -1);
                        ffmpeg.setExecutePermission(true);
                    }
                    break;
                }
            }
            zipFile.deleteFile();
        }
    }
    if (!deno.existsAsFile())
    {
        { const juce::ScopedLock sl(stateLock); statusText = "Pierwszy start: pobieranie deno..."; }
        auto zipFile = bin.getChildFile("deno_mac.zip");
        #if defined(__arm64__) || defined(__aarch64__)
            juce::String denoUrl = "https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip";
        #else
            juce::String denoUrl = "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip";
        #endif
        if (downloadBinaryToFile(denoUrl, zipFile))
        {
            juce::ZipFile zip(zipFile);
            for (int i = 0; i < zip.getNumEntries(); ++i)
            {
                auto* entry = zip.getEntry(i);
                if (entry != nullptr && entry->filename.equalsIgnoreCase("deno"))
                {
                    std::unique_ptr<juce::InputStream> zs(zip.createStreamForEntry(i));
                    if (zs)
                    {
                        juce::FileOutputStream out(deno);
                        out.writeFromInputStream(*zs, -1);
                        deno.setExecutePermission(true);
                    }
                    break;
                }
            }
            zipFile.deleteFile();
        }
    }
#endif

    bool ok = ytdlp.existsAsFile() && ffmpeg.existsAsFile();
    toolsReady.store(ok);
    const juce::ScopedLock sl(stateLock);
    statusText = ok ? "Gotowy. Wklej link lub kliknij Pobierz ze schowka." : "Blad pobierania narzedzi (sprawdz internet).";
}

int YouTubeToTrackAudioProcessor::extractBpm(const juce::String& text)
{
    std::string s = text.toStdString();
    std::vector<std::regex> patterns = {
        std::regex(R"(bpm\s*[:\-=]?\s*(\d{2,3}))", std::regex::icase),
        std::regex(R"((\d{2,3})\s*bpm)", std::regex::icase),
        std::regex(R"(tempo\s*[:\-=]?\s*(\d{2,3}))", std::regex::icase),
        std::regex(R"([\(\[](\d{2,3})[\)\]])")
    };
    for (const auto& rx : patterns)
    {
        std::smatch m;
        if (std::regex_search(s, m, rx) && m.size() > 1)
        {
            int val = std::stoi(m[1].str());
            if (val >= 60 && val <= 220)
                return val;
        }
    }
    return 0;
}

juce::String YouTubeToTrackAudioProcessor::extractKey(const juce::String& text)
{
    std::string s = text.toStdString();
    std::regex rx(R"((?:^|[^A-Za-z])([A-G][#b]?)\s*(minor|min|moll|major|maj|dur|m)(?:$|[^A-Za-z]))", std::regex::icase);
    std::smatch m;
    if (std::regex_search(s, m, rx) && m.size() > 2)
    {
        juce::String note(m[1].str());
        note = note.substring(0, 1).toUpperCase() + note.substring(1);
        juce::String qual = juce::String(m[2].str()).toLowerCase();
        if (qual == "m" || qual == "min" || qual == "minor" || qual == "moll")
            return note + "m";
        if (qual == "maj" || qual == "major" || qual == "dur")
            return note + " maj";
    }
    return {};
}

juce::String YouTubeToTrackAudioProcessor::extractDetune(const juce::String& text)
{
    std::string s = text.toStdString();
    std::regex rxCents(R"((?:detuned?\s*(?:by)?\s*[:\-=]?\s*)([+-]?\d+)\s*(?:cents?|c)?)", std::regex::icase);
    std::smatch m;
    if (std::regex_search(s, m, rxCents) && m.size() > 1)
    {
        int val = std::stoi(m[1].str());
        if (val != 0 && std::abs(val) <= 100)
            return (val > 0 ? "+" : "") + juce::String(val) + "c";
    }
    std::regex rxHz(R"((4\d\d)\s*hz)", std::regex::icase);
    if (std::regex_search(s, m, rxHz) && m.size() > 1)
    {
        int hz = std::stoi(m[1].str());
        if (hz >= 415 && hz <= 466 && hz != 440)
            return juce::String(hz) + "Hz";
    }
    return {};
}

void YouTubeToTrackAudioProcessor::processDownloadTask(const juce::String& url)
{
    auto bin = getBinDir();
    auto media = getMediaDir();
    media.createDirectory();

#if JUCE_WINDOWS
    auto ytdlp = bin.getChildFile("yt-dlp.exe");
    auto ffmpeg = bin.getChildFile("ffmpeg.exe");
    auto deno = bin.getChildFile("deno.exe");
#else
    auto ytdlp = bin.getChildFile("yt-dlp");
    auto ffmpeg = bin.getChildFile("ffmpeg");
    auto deno = bin.getChildFile("deno");
#endif

    juce::String jobId = juce::String(juce::Time::currentTimeMillis());
    auto infoBase = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ytt_" + jobId);
    auto infoJson = juce::File(infoBase.getFullPathName() + ".info.json");
    juce::String outTemplate = media.getChildFile("%(title)s [" + jobId + "].%(ext)s").getFullPathName();

    juce::StringArray args;
    args.add(ytdlp.getFullPathName());
    args.add("--ignore-config");
    args.add("--no-playlist");
    args.add("--no-warnings");
    args.add("--force-overwrites");
    args.add("--windows-filenames");
    args.add("--write-info-json");
    args.add("--clean-info-json");
    args.add("-o");
    args.add("infojson:" + infoBase.getFullPathName());
    args.add("-f");
    args.add("bestaudio/best");
    args.add("--extract-audio");
    args.add("--audio-format");
    args.add("wav");
    args.add("--audio-quality");
    args.add("0");
    args.add("--postprocessor-args");
    args.add("ExtractAudio:-ar 48000 -acodec pcm_s24le");
    args.add("--ffmpeg-location");
    args.add(ffmpeg.getFullPathName());
    if (deno.existsAsFile())
    {
        args.add("--js-runtimes");
        args.add("deno:" + deno.getFullPathName());
    }
    args.add("-o");
    args.add(outTemplate);
    args.add(url);

    juce::ChildProcess proc;
    if (!proc.start(args))
    {
        const juce::ScopedLock sl(stateLock);
        statusText = "Blad uruchamiania yt-dlp.";
        return;
    }

    proc.waitForProcessToFinish(300000);

    juce::File foundWav;
    for (const auto& entry : juce::RangedDirectoryIterator(media, false, "*.wav"))
    {
        if (entry.getFile().getFileName().contains("[" + jobId + "]"))
        {
            foundWav = entry.getFile();
            break;
        }
    }

    if (!foundWav.existsAsFile())
    {
        infoJson.deleteFile();
        const juce::ScopedLock sl(stateLock);
        statusText = "Nie udalo sie pobrac pliku WAV.";
        return;
    }

    juce::String title, description;
    if (infoJson.existsAsFile())
    {
        auto parsed = juce::JSON::parse(infoJson);
        if (auto* obj = parsed.getDynamicObject())
        {
            title = obj->getProperty("title").toString();
            description = obj->getProperty("description").toString();
        }
        infoJson.deleteFile();
    }

    int bpm = extractBpm(title);
    if (bpm == 0) bpm = extractBpm(description);

    juce::String key = extractKey(title);
    if (key.isEmpty()) key = extractKey(description);

    juce::String detune = extractDetune(title);
    if (detune.isEmpty()) detune = extractDetune(description);

    juce::StringArray tagParts;
    if (bpm > 0) tagParts.add(juce::String(bpm) + " BPM");
    if (key.isNotEmpty()) tagParts.add(key);
    if (detune.isNotEmpty()) tagParts.add(detune);

    juce::String cleanBaseName = foundWav.getFileNameWithoutExtension().replace(" [" + jobId + "]", "");
    if (tagParts.size() > 0)
        cleanBaseName += " [" + tagParts.joinIntoString(" | ") + "]";

    auto finalFile = media.getChildFile(cleanBaseName + ".wav");
    finalFile.deleteFile();
    if (!foundWav.moveFileTo(finalFile))
        finalFile = foundWav;

    const juce::ScopedLock sl(stateLock);
    downloadedFile = finalFile;
    tempoText = bpm > 0 ? ("Tempo: " + juce::String(bpm) + " BPM") : "";
    if (key.isNotEmpty() || detune.isNotEmpty())
    {
        juce::String k = key.isNotEmpty() ? key : "x";
        if (detune.isNotEmpty())
            k += " (" + detune + ")";
        keyText = "Tonacja: " + k;
    }
    statusText = "Gotowe! Przeciagnij kafelek na sciezke:";
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeToTrackAudioProcessor();
}
