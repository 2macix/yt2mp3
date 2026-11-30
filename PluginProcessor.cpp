#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>

#if JUCE_WINDOWS
 #include <windows.h>
 #include <shlobj.h>
 #pragma comment(lib, "shell32.lib")
 #pragma comment(lib, "ole32.lib")
#endif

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
        juce::String out;
        auto trimmed = name.trim();

        for (int i = 0; i < trimmed.length(); ++i)
        {
            juce::juce_wchar ch = trimmed[i];
            if (ch < 32 || ch == 127)
                continue;

            if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' ||
                ch == '?'  || ch == '"' || ch == '<' || ch == '>' || ch == '|')
            {
                out += '_';
            }
            else if (ch == 0x201C || ch == 0x201D || ch == 0x201E || ch == 0x00AB || ch == 0x00BB)
            {
                out += '_';
            }
            else
            {
                out += ch;
            }
        }

        while (out.contains("__"))
            out = out.replace("__", "_");

        out = out.trim();
        while (out.endsWithChar('.') || out.endsWithChar(' '))
            out = out.dropLastCharacters(1).trim();

        if (out.length() > 160)
            out = out.substring(0, 160).trim();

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
            auto note = normalizeNote(juce::String(m.str(1)));
            if (note.isNotEmpty())
                return note + "m";
        }

        std::regex reMaj("^([A-Ga-g](?:#|b|sharp|flat)?)\\s*(?:maj|major)?$", std::regex_constants::icase);
        if (std::regex_match(s, m, reMaj))
        {
            auto note = normalizeNote(juce::String(m.str(1)));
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
                double val = std::stod(m.str(1));
                if (val >= 40.0 && val <= 300.0)
                    return juce::String(m.str(1));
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
                auto k = parseKeyToken(juce::String(m.str(1)));
                if (k.isNotEmpty())
                    return k;
            }
            if (std::regex_search(s, m, reInline))
            {
                auto k = parseKeyToken(juce::String(m.str(1)));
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
                auto val = juce::String(m.str(1));
                if (!val.startsWithChar('+') && !val.startsWithChar('-'))
                    val = "+" + val;
                return val + "c";
            }
            if (std::regex_search(s, m, reCents))
                return juce::String(m.str(1)) + "c";

            if (std::regex_search(s, m, reHz))
            {
                int hz = std::stoi(m.str(1));
                if (hz != 440)
                    return juce::String(hz) + "Hz";
            }
        }
        return {};
    }

    bool runProcessDirect(const juce::StringArray& args, juce::String* capturedOutput = nullptr, int timeoutMs = 180000)
    {
        if (args.isEmpty())
            return false;

        juce::ChildProcess proc;
        if (!proc.start(args, 0))
            return false;

        if (capturedOutput != nullptr)
            *capturedOutput = proc.readAllProcessOutput();
        else
            proc.waitForProcessToFinish(timeoutMs);

        proc.waitForProcessToFinish(timeoutMs);
        int exitCode = static_cast<int>(proc.getExitCode());
        return exitCode == 0;
    }

    juce::File findExecutableInSystemOrBin(const juce::File& binDir, const juce::String& baseName)
    {
       #if JUCE_WINDOWS
        auto exeName = baseName + ".exe";
        auto localFile = binDir.getChildFile(exeName);
        if (localFile.existsAsFile())
            return localFile;

        auto appData = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
        auto reaperBinFile = appData.getChildFile("REAPER").getChildFile("YoutubeToReaper").getChildFile("bin").getChildFile(exeName);
        if (reaperBinFile.existsAsFile())
            return reaperBinFile;

        juce::String whereOut;
        if (runProcessDirect({ "where.exe", exeName }, &whereOut, 10000) && whereOut.trim().isNotEmpty())
        {
            auto lines = juce::StringArray::fromLines(whereOut);
            for (const auto& line : lines)
            {
                juce::File f(line.trim());
                if (f.existsAsFile())
                    return f;
            }
        }

        juce::StringArray extraDirs {
            "C:\\ffmpeg\\bin",
            "C:\\yt-dlp",
            juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("scoop\\shims").getFullPathName(),
            juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".deno\\bin").getFullPathName(),
            "C:\\ProgramData\\chocolatey\\bin"
        };
        for (const auto& dir : extraDirs)
        {
            juce::File f = juce::File(dir).getChildFile(exeName);
            if (f.existsAsFile())
                return f;
        }
       #else
        auto localFile = binDir.getChildFile(baseName);
        if (localFile.existsAsFile())
            return localFile;

        auto appSupport = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
        auto reaperBinFile = appSupport.getChildFile("REAPER").getChildFile("YoutubeToReaper").getChildFile("bin").getChildFile(baseName);
        if (reaperBinFile.existsAsFile())
            return reaperBinFile;

        juce::String whichOut;
        if (runProcessDirect({ "/bin/sh", "-c", "PATH=\"$PATH:/opt/homebrew/bin:/usr/local/bin:$HOME/.deno/bin\" which " + baseName + " 2>/dev/null" }, &whichOut, 10000) && whichOut.trim().isNotEmpty())
        {
            juce::File f(whichOut.trim());
            if (f.existsAsFile())
                return f;
        }

        juce::StringArray extraDirs {
            "/opt/homebrew/bin",
            "/usr/local/bin",
            juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".deno/bin").getFullPathName()
        };
        for (const auto& dir : extraDirs)
        {
            juce::File f = juce::File(dir).getChildFile(baseName);
            if (f.existsAsFile())
                return f;
        }
       #endif

        return {};
    }

    bool copyWavBytes(const juce::File& src, const juce::File& dst)
    {
        if (!src.existsAsFile() || src.getSize() <= 0)
            return false;

        dst.getParentDirectory().createDirectory();

        if (dst.existsAsFile())
            dst.deleteFile();

        juce::FileInputStream in(src);
        if (!in.openedOk())
            return false;

        juce::FileOutputStream out(dst);
        if (!out.openedOk())
            return false;

        out.writeFromInputStream(in, -1);
        out.flush();

        return dst.existsAsFile() && dst.getSize() > 0;
    }
}

YouTubeZapierdalaczAudioProcessor::WorkerThread::WorkerThread(YouTubeZapierdalaczAudioProcessor& p)
    : juce::Thread("YouTubeZapierdalaczWorker"), processor(p)
{
}

void YouTubeZapierdalaczAudioProcessor::WorkerThread::run()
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

YouTubeZapierdalaczAudioProcessor::YouTubeZapierdalaczAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      worker(*this)
{
    getBinDirectory().createDirectory();
    getOutputDirectory().createDirectory();
    worker.startThread();
}

YouTubeZapierdalaczAudioProcessor::~YouTubeZapierdalaczAudioProcessor()
{
    worker.stopThread(5000);
}

juce::File YouTubeZapierdalaczAudioProcessor::getBinDirectory() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("YouTubeZapierdalacz")
        .getChildFile("bin");
}

juce::File YouTubeZapierdalaczAudioProcessor::getOutputDirectory() const
{
   #if JUCE_WINDOWS
    PWSTR pathPtr = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &pathPtr)) && pathPtr != nullptr)
    {
        juce::String customDownloads(pathPtr);
        CoTaskMemFree(pathPtr);
        if (customDownloads.isNotEmpty())
        {
            juce::File dir(customDownloads);
            dir.createDirectory();
            if (dir.isDirectory())
                return dir;
        }
    }

    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        wchar_t rawBuf[2048] = { 0 };
        DWORD bufSize = sizeof(rawBuf);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, L"{374DE290-123F-4565-9164-39C4925E467B}", nullptr, &type, reinterpret_cast<LPBYTE>(rawBuf), &bufSize) == ERROR_SUCCESS)
        {
            RegCloseKey(hKey);
            wchar_t expandedBuf[2048] = { 0 };
            ExpandEnvironmentStringsW(rawBuf, expandedBuf, 2048);
            juce::String regDownloads(expandedBuf);
            if (regDownloads.isNotEmpty())
            {
                juce::File dir(regDownloads);
                dir.createDirectory();
                if (dir.isDirectory())
                    return dir;
            }
        }
        else
        {
            RegCloseKey(hKey);
        }
    }
   #endif

    auto fallback = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
    fallback.createDirectory();
    return fallback;
}

void YouTubeZapierdalaczAudioProcessor::updateState(const juce::String& status, bool busy, bool ready,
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

YouTubeZapierdalaczAudioProcessor::StateSnapshot YouTubeZapierdalaczAudioProcessor::getStateSnapshot() const
{
    const juce::ScopedLock sl(stateLock);
    return currentState;
}

void YouTubeZapierdalaczAudioProcessor::startDownload(const juce::String& rawUrl)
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

void YouTubeZapierdalaczAudioProcessor::ensureToolsInstalled()
{
    auto binDir = getBinDirectory();
    binDir.createDirectory();

    auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
    auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
    auto deno = findExecutableInSystemOrBin(binDir, "deno");

    if (ytdlp.existsAsFile() && ffmpeg.existsAsFile() && deno.existsAsFile())
    {
        updateState("Gotowy - wklej link z YouTube", false, false);
        return;
    }

    updateState("Pierwsze uruchomienie: pobieranie narzedzi...", true, false);
    auto binPath = binDir.getFullPathName();

   #if JUCE_WINDOWS
    if (!ytdlp.existsAsFile())
    {
        auto target = binDir.getChildFile("yt-dlp.exe");
        runProcessDirect({ "curl.exe", "-fL", "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe", "-o", target.getFullPathName() });
    }

    if (!ffmpeg.existsAsFile())
    {
        auto target = binDir.getChildFile("ffmpeg.exe");
        auto zipFile = binDir.getChildFile("ffmpeg.zip");
        auto extractDir = binDir.getChildFile("ff_tmp");
        extractDir.createDirectory();
        if (runProcessDirect({ "curl.exe", "-fL", "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip", "-o", zipFile.getFullPathName() }))
        {
            runProcessDirect({ "tar.exe", "-xf", zipFile.getFullPathName(), "-C", extractDir.getFullPathName() });
            auto found = extractDir.findChildFiles(juce::File::findFiles, true, "ffmpeg.exe");
            if (found.size() > 0)
                found[0].copyFileTo(target);
        }
        zipFile.deleteFile();
        extractDir.deleteRecursively();
    }

    if (!deno.existsAsFile())
    {
        auto zipFile = binDir.getChildFile("deno.zip");
        if (runProcessDirect({ "curl.exe", "-fL", "https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip", "-o", zipFile.getFullPathName() }))
            runProcessDirect({ "tar.exe", "-xf", zipFile.getFullPathName(), "-C", binPath });
        zipFile.deleteFile();
    }
   #else
    if (!ytdlp.existsAsFile())
    {
        auto target = binDir.getChildFile("yt-dlp");
        runProcessDirect({ "/bin/sh", "-c", "curl -fL 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos' -o '" + target.getFullPathName() + "' && chmod +x '" + target.getFullPathName() + "'" });
    }

    if (!ffmpeg.existsAsFile())
    {
        auto target = binDir.getChildFile("ffmpeg");
        auto zipFile = binDir.getChildFile("ffmpeg.zip");
        runProcessDirect({ "/bin/sh", "-c", "curl -fL 'https://evermeet.cx/ffmpeg/getrelease/zip' -o '" + zipFile.getFullPathName() + "' && unzip -o '" + zipFile.getFullPathName() + "' -d '" + binPath + "' && chmod +x '" + target.getFullPathName() + "'" });
        zipFile.deleteFile();
    }

    if (!deno.existsAsFile())
    {
        auto target = binDir.getChildFile("deno");
        auto zipFile = binDir.getChildFile("deno.zip");
        runProcessDirect({ "/bin/sh", "-c", "uname -m | grep -q arm64 && URL='https://github.com/denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip' || URL='https://github.com/denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip'; curl -fL \"$URL\" -o '" + zipFile.getFullPathName() + "' && unzip -o '" + zipFile.getFullPathName() + "' -d '" + binPath + "' && chmod +x '" + target.getFullPathName() + "'" });
        zipFile.deleteFile();
    }
   #endif

    updateState("Gotowy - wklej link z YouTube", false, false);
}

void YouTubeZapierdalaczAudioProcessor::processDownloadJob(const juce::String& url)
{
    auto binDir = getBinDirectory();
    auto outDir = getOutputDirectory();
    outDir.createDirectory();

    auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
    auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
    auto deno = findExecutableInSystemOrBin(binDir, "deno");

    if (!ytdlp.existsAsFile())
    {
        ensureToolsInstalled();
        ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
        ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
        deno = findExecutableInSystemOrBin(binDir, "deno");
    }

    if (!ytdlp.existsAsFile())
    {
        updateState("Brak yt-dlp - sprawdz polaczenie z internetem", false, false);
        return;
    }

    auto jobId = "ytzap_" + juce::String(juce::Time::currentTimeMillis());
    auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(jobId);
    tempDir.createDirectory();

    updateState("Pobieranie...", true, false);

    auto outTemplate = tempDir.getChildFile("raw_audio.%(ext)s").getFullPathName();
    auto titleFile = tempDir.getChildFile("title.txt");
    auto descFile = tempDir.getChildFile("desc.txt");

    juce::StringArray args;
    args.add(ytdlp.getFullPathName());
    args.add("--no-playlist");
    args.add("--no-part");
    args.add("--force-overwrites");
    args.add("--encoding");
    args.add("utf-8");
    args.add("--print-to-file");
    args.add("%(title)s");
    args.add(titleFile.getFullPathName());
    args.add("--print-to-file");
    args.add("%(description)s");
    args.add(descFile.getFullPathName());

    if (ffmpeg.existsAsFile())
    {
        args.add("--ffmpeg-location");
        args.add(ffmpeg.getParentDirectory().getFullPathName());
    }

    if (deno.existsAsFile())
    {
        args.add("--js-runtimes");
        args.add("deno:" + deno.getFullPathName());
    }

    args.add("-x");
    args.add("--audio-format");
    args.add("wav");
    args.add("--postprocessor-args");
    args.add("ExtractAudio:-acodec pcm_s24le -ar 48000");
    args.add("-o");
    args.add(outTemplate);
    args.add(url);

    juce::String rawOutput;
    bool ok = runProcessDirect(args, &rawOutput, 180000);
    auto wavFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.wav");

    if (!ok || wavFiles.isEmpty())
    {
        auto logFile = binDir.getParentDirectory().getChildFile("last_error.log");
        logFile.replaceWithText(rawOutput);
        tempDir.deleteRecursively();
        updateState("Blad pobierania - sprawdz link", false, false);
        return;
    }

    auto downloadedWav = wavFiles[0];
    juce::String titleText;
    juce::String descText;

    if (titleFile.existsAsFile())
        titleText = titleFile.loadFileAsString().trim();

    if (descFile.existsAsFile())
        descText = descFile.loadFileAsString().trim();

    if (titleText.isEmpty() || titleText == "NA")
        titleText = "YouTube_Audio_" + juce::String(juce::Time::currentTimeMillis());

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
    bool savedOk = copyWavBytes(downloadedWav, finalFile);

    if (!savedOk)
    {
        finalFile = outDir.getChildFile("YouTube_Audio_" + juce::String(juce::Time::currentTimeMillis()) + ".wav");
        savedOk = copyWavBytes(downloadedWav, finalFile);
    }

    if (!savedOk)
    {
        auto fallbackDownloads = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
        fallbackDownloads.createDirectory();
        finalFile = fallbackDownloads.getChildFile(finalName + ".wav");
        savedOk = copyWavBytes(downloadedWav, finalFile);
    }

    if (!savedOk || !finalFile.existsAsFile())
    {
        auto logFile = binDir.getParentDirectory().getChildFile("last_error.log");
        logFile.replaceWithText("Nie udalo sie zapisac pliku.\nDocelowy folder: " + outDir.getFullPathName() +
                                 "\nPlik zrodlowy: " + downloadedWav.getFullPathName() +
                                 " (rozmiar: " + juce::String(downloadedWav.getSize()) + ")");
        tempDir.deleteRecursively();
        updateState("Blad zapisu w: " + outDir.getFullPathName(), false, false);
        return;
    }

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

const juce::String YouTubeZapierdalaczAudioProcessor::getName() const { return "YouTube Zapierdalacz"; }
bool YouTubeZapierdalaczAudioProcessor::acceptsMidi() const { return false; }
bool YouTubeZapierdalaczAudioProcessor::producesMidi() const { return false; }
bool YouTubeZapierdalaczAudioProcessor::isMidiEffect() const { return false; }
double YouTubeZapierdalaczAudioProcessor::getTailLengthSeconds() const { return 0.0; }
int YouTubeZapierdalaczAudioProcessor::getNumPrograms() { return 1; }
int YouTubeZapierdalaczAudioProcessor::getCurrentProgram() { return 0; }
void YouTubeZapierdalaczAudioProcessor::setCurrentProgram(int) {}
const juce::String YouTubeZapierdalaczAudioProcessor::getProgramName(int) { return {}; }
void YouTubeZapierdalaczAudioProcessor::changeProgramName(int, const juce::String&) {}

void YouTubeZapierdalaczAudioProcessor::prepareToPlay(double, int) {}
void YouTubeZapierdalaczAudioProcessor::releaseResources() {}

void YouTubeZapierdalaczAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());
}

bool YouTubeZapierdalaczAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* YouTubeZapierdalaczAudioProcessor::createEditor()
{
    return new YouTubeZapierdalaczAudioProcessorEditor(*this);
}

void YouTubeZapierdalaczAudioProcessor::getStateInformation(juce::MemoryBlock&) {}
void YouTubeZapierdalaczAudioProcessor::setStateInformation(const void*, int) {}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new YouTubeZapierdalaczAudioProcessor();
}
