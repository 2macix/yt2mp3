#if defined(_WIN32) || defined(_WIN64)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shlobj.h>
#endif

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_dsp/juce_dsp.h>
#include <keyfinder.h>
#include <regex>
#include <cmath>
#include <vector>
#include <algorithm>
#include <functional>

namespace
{
    struct AudioAnalysisResult
    {
        int bpm { 0 };
        juce::String key;
    };

    bool gInstallAttemptedInSession = false;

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

    juce::String extractBpmFromText(const juce::String& title, const juce::String& desc)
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

    juce::String extractDetuneFromText(const juce::String& title, const juce::String& desc)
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

    juce::String keyFinderEnumToString(KeyFinder::key_t k)
    {
        switch (k)
        {
            case KeyFinder::A_MAJOR:      return "A";
            case KeyFinder::A_MINOR:      return "Am";
            case KeyFinder::B_FLAT_MAJOR: return "Bb";
            case KeyFinder::B_FLAT_MINOR: return "Bbm";
            case KeyFinder::B_MAJOR:      return "B";
            case KeyFinder::B_MINOR:      return "Bm";
            case KeyFinder::C_MAJOR:      return "C";
            case KeyFinder::C_MINOR:      return "Cm";
            case KeyFinder::D_FLAT_MAJOR: return "C#";
            case KeyFinder::D_FLAT_MINOR: return "C#m";
            case KeyFinder::D_MAJOR:      return "D";
            case KeyFinder::D_MINOR:      return "Dm";
            case KeyFinder::E_FLAT_MAJOR: return "Eb";
            case KeyFinder::E_FLAT_MINOR: return "Ebm";
            case KeyFinder::E_MAJOR:      return "E";
            case KeyFinder::E_MINOR:      return "Em";
            case KeyFinder::F_MAJOR:      return "F";
            case KeyFinder::F_MINOR:      return "Fm";
            case KeyFinder::G_FLAT_MAJOR: return "F#";
            case KeyFinder::G_FLAT_MINOR: return "F#m";
            case KeyFinder::G_MAJOR:      return "G";
            case KeyFinder::G_MINOR:      return "Gm";
            case KeyFinder::A_FLAT_MAJOR: return "Ab";
            case KeyFinder::A_FLAT_MINOR: return "Abm";
            case KeyFinder::SILENCE:
            default:                      return {};
        }
    }

    int estimateBpmNativeCpp(const std::vector<float>& monoSamples, double sampleRate)
    {
        if (monoSamples.size() < static_cast<size_t>(sampleRate * 4.0) || sampleRate <= 0.0)
            return 0;

        const int hop = 256;
        const int win = 512;
        const int numFrames = static_cast<int>((monoSamples.size() - win) / hop);
        if (numFrames < 64)
            return 0;

        juce::dsp::FFT fft(9); // 2^9 = 512
        std::vector<float> fftBuf(1024, 0.0f);
        std::vector<float> prevMag(257, 0.0f);
        std::vector<double> onsetEnv(numFrames, 0.0);

        const int binLowMin = juce::jmax(1, static_cast<int>(std::floor(40.0 * win / sampleRate)));
        const int binLowMax = juce::jmin(256, static_cast<int>(std::ceil(250.0 * win / sampleRate)));
        const int binHiMin  = juce::jmax(1, static_cast<int>(std::floor(800.0 * win / sampleRate)));
        const int binHiMax  = juce::jmin(256, static_cast<int>(std::ceil(4500.0 * win / sampleRate)));

        for (int f = 0; f < numFrames; ++f)
        {
            const size_t offset = static_cast<size_t>(f) * hop;
            std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);

            for (int n = 0; n < win; ++n)
            {
                float w = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * n / (win - 1)));
                fftBuf[static_cast<size_t>(n)] = monoSamples[offset + static_cast<size_t>(n)] * w;
            }

            fft.performFrequencyOnlyForwardTransform(fftBuf.data());

            double fluxLow = 0.0;
            double fluxHi = 0.0;

            for (int b = binLowMin; b <= binLowMax; ++b)
            {
                float m = std::log1p(fftBuf[static_cast<size_t>(b)]);
                float diff = m - prevMag[static_cast<size_t>(b)];
                if (diff > 0.0f)
                    fluxLow += diff;
                prevMag[static_cast<size_t>(b)] = m;
            }

            for (int b = binHiMin; b <= binHiMax; ++b)
            {
                float m = std::log1p(fftBuf[static_cast<size_t>(b)]);
                float diff = m - prevMag[static_cast<size_t>(b)];
                if (diff > 0.0f)
                    fluxHi += diff;
                prevMag[static_cast<size_t>(b)] = m;
            }

            onsetEnv[static_cast<size_t>(f)] = 0.60 * fluxLow + 0.40 * fluxHi;
        }

        double meanEnv = 0.0;
        for (double v : onsetEnv)
            meanEnv += v;
        meanEnv /= static_cast<double>(numFrames);

        for (double& v : onsetEnv)
            v -= meanEnv;

        const double envRate = sampleRate / static_cast<double>(hop);
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;

        auto evalCombMag = [&](double bpm) -> double
        {
            double w1 = twoPi * (bpm / 60.0) / envRate;
            double w05 = twoPi * (bpm / 120.0) / envRate;
            double w2 = twoPi * (bpm / 30.0) / envRate;

            double re1 = 0.0, im1 = 0.0;
            double re05 = 0.0, im05 = 0.0;
            double re2 = 0.0, im2 = 0.0;

            for (int n = 0; n < numFrames; ++n)
            {
                double x = onsetEnv[static_cast<size_t>(n)];
                re1  += x * std::cos(w1 * n);
                im1  -= x * std::sin(w1 * n);
                re05 += x * std::cos(w05 * n);
                im05 -= x * std::sin(w05 * n);
                re2  += x * std::cos(w2 * n);
                im2  -= x * std::sin(w2 * n);
            }

            double m1 = std::hypot(re1, im1);
            double m05 = std::hypot(re05, im05);
            double m2 = std::hypot(re2, im2);
            double bias = (bpm >= 105.0 && bpm <= 178.0) ? 1.06 : 0.84;
            return (1.35 * m1 + 0.80 * m05 + 0.55 * m2) * bias;
        };

        double bestScore = -1.0;
        double bestBpm = 120.0;

        for (double cand = 95.0; cand <= 196.0; cand += 0.25)
        {
            double sc = evalCombMag(cand);
            if (sc > bestScore)
            {
                bestScore = sc;
                bestBpm = cand;
            }
        }

        double fineScore = -1.0;
        double fineBpm = bestBpm;
        for (double cand = bestBpm - 1.5; cand <= bestBpm + 1.5; cand += 0.02)
        {
            double sc = evalCombMag(cand);
            if (sc > fineScore)
            {
                fineScore = sc;
                fineBpm = cand;
            }
        }

        if (fineBpm > 195.0)
            fineBpm *= 0.5;

        return juce::roundToInt(fineBpm);
    }

    AudioAnalysisResult analyzeAudioNative(const juce::File& audioFile)
    {
        AudioAnalysisResult res;
        if (!audioFile.existsAsFile())
            return res;

        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();

        std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(audioFile));
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
            return res;

        const double sr = reader->sampleRate;
        const int numCh = static_cast<int>(reader->numChannels);
        const juce::int64 maxSamples = static_cast<juce::int64>(sr * 120.0);
        const juce::int64 totalSamples = reader->lengthInSamples;
        const juce::int64 samplesToRead = totalSamples < maxSamples ? totalSamples : maxSamples;
        const juce::int64 startSample = totalSamples > samplesToRead ? (totalSamples - samplesToRead) / 5 : 0;

        juce::AudioBuffer<float> buffer(numCh, static_cast<int>(samplesToRead));
        if (!reader->read(&buffer, 0, static_cast<int>(samplesToRead), startSample, true, true))
            return res;

std::vector mono(static_cast<size_t>(samplesToRead), 0.0f);
for (int ch = 0; ch < numCh; ++ch)
{
const float* src = buffer.getReadPointer(ch);
for (juce::int64 i = 0; i < samplesToRead; ++i)
mono[static_cast<size_t>(i)] += src[i];
}
if (numCh > 1)
{
const float invCh = 1.0f / static_cast(numCh);
for (float& s : mono)
s *= invCh;
}
// 1. Natywna analiza tonacji silnikiem libKeyFinder (C++)
try
{
KeyFinder::AudioData kfAudio;
kfAudio.setFrameRate(static_cast(sr));
kfAudio.setChannels(1);
kfAudio.addToSampleCount(static_cast(mono.size()));
for (size_t i = 0; i < mono.size(); ++i)
kfAudio.setSample(static_cast(i), static_cast(mono[i]));
KeyFinder::KeyFinder kf;
KeyFinder::key_t detectedKey = kf.keyOfAudio(kfAudio);
res.key = keyFinderEnumToString(detectedKey);
}
catch (...)
{
res.key = {};
}
// 2. Natywna analiza tempa BPM w C++
res.bpm = estimateBpmNativeCpp(mono, sr);
return res;
}
int runProcessWithLiveTimer(const juce::StringArray& args, juce::String& outputOut,
const std::function<void(double)>& onTick)
{
juce::ChildProcess proc;
if (!proc.start(args, 0))
return -1;
const double startSec = juce::Time::getMillisecondCounterHiRes() * 0.001;
while (proc.isRunning())
{
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
if (onTick)
onTick(elapsed);
juce::Thread::sleep(100);
}
outputOut = proc.readAllProcessOutput();
proc.waitForProcessToFinish(5000);
return (int) proc.getExitCode();
}
int runProcessDirect(const juce::StringArray& args, juce::String& outputOut)
{
return runProcessWithLiveTimer(args, outputOut, nullptr);
}
juce::String captureShellOutput(const juce::String& cmd)
{
juce::ChildProcess proc;
#if JUCE_WINDOWS
juce::StringArray args { "cmd.exe", "/c", cmd };
#else
juce::StringArray args { "/bin/sh", "-c", cmd };
#endif
if (!proc.start(args, 0))
return {};
auto out = proc.readAllProcessOutput().trim();
proc.waitForProcessToFinish(10000);
if (proc.getExitCode() == 0)
return out;
return {};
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
auto whereOut = captureShellOutput("where " + exeName + " 2>nul");
if (whereOut.isNotEmpty())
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
"C:/ffmpeg/bin",
"C:/yt-dlp",
juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("scoop/shims").getFullPathName(),
juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".deno/bin").getFullPathName(),
juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".local/bin").getFullPathName(),
"C:/ProgramData/chocolatey/bin"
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
auto whichOut = captureShellOutput("export PATH=$PATH:/opt/homebrew/bin:/usr/local/bin:$HOME/.deno/bin:$HOME/.local/bin; which " + baseName + " 2>/dev/null");
if (whichOut.isNotEmpty())
{
juce::File f(whichOut.trim());
if (f.existsAsFile())
return f;
}
juce::StringArray extraDirs {
"/opt/homebrew/bin",
"/usr/local/bin",
juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".deno/bin").getFullPathName(),
juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".local/bin").getFullPathName()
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
#if JUCE_WINDOWS
void downloadFileCurlWindows(const juce::String& url, const juce::File& targetFile, juce::String& logOut)
{
juce::String out;
int code = runProcessDirect({ "curl.exe", "-fL", "--ssl-no-revoke", "--retry", "2", url, "-o", targetFile.getFullPathName() }, out);
logOut << "URL: " << url << "\nExit: " << code << "\nOut: " << out << "\n\n";
}
void downloadAndExtractZipCurlWindows(const juce::String& url, const juce::File& extractDir, juce::String& logOut)
{
auto zipFile = extractDir.getParentDirectory().getChildFile("dl_" + juce::String(juce::Time::currentTimeMillis()) + ".zip");
extractDir.createDirectory();
downloadFileCurlWindows(url, zipFile, logOut);
if (zipFile.existsAsFile() && zipFile.getSize() > 1000)
{
juce::String tarOut;
int tCode = runProcessDirect({ "tar", "-xf", zipFile.getFullPathName(), "-C", extractDir.getFullPathName() }, tarOut);
logOut << "Tar exit: " << tCode << " " << tarOut << "\n\n";
}
zipFile.deleteFile();
}
#endif
struct StatusTickHelper
{
static void call(YouTubeZapierdalaczAudioProcessor* self, double startSec, const char* prefix, double)
{
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
self->setStatusLine(juce::String(prefix) + " (" + juce::String(elapsed, 1) + " s)");
}
};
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
juce::File localFileToAnalyze;
{
const juce::ScopedLock sl(processor.stateLock);
if (processor.hasPendingLocalAnalysis)
{
localFileToAnalyze = processor.pendingLocalFile;
processor.hasPendingLocalAnalysis = false;
}
else if (processor.hasPendingDownload)
{
urlToProcess = processor.pendingUrl;
processor.hasPendingDownload = false;
}
}
if (localFileToAnalyze.existsAsFile())
processor.processLocalAnalysisJob(localFileToAnalyze);
else if (urlToProcess.isNotEmpty())
processor.processDownloadJob(urlToProcess);
else
wait(120);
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
PWSTR pszPath = nullptr;
if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &pszPath)) && pszPath != nullptr)
{
juce::File dlDir(juce::String(pszPath).trim());
CoTaskMemFree(pszPath);
if (dlDir.getFullPathName().isNotEmpty())
{
dlDir.createDirectory();
return dlDir;
}
}
#endif
auto fallback = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
fallback.createDirectory();
return fallback;
}
void YouTubeZapierdalaczAudioProcessor::setStatusLine(const juce::String& status)
{
updateState(status, true, false);
}
void YouTubeZapierdalaczAudioProcessor::updateState(const juce::String& status, bool busy, bool ready,
const juce::String& bpm, const juce::String& key,
const juce::File& file)
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = status;
currentState.isBusy = busy;
currentState.isReady = ready;
if (bpm.isNotEmpty()) currentState.bpmText = bpm;
if (key.isNotEmpty()) currentState.keyText = key;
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
currentState.statusText = "Pobieranie... (0.0 s)";
currentState.isBusy = true;
currentState.isReady = false;
currentState.bpmText = "-";
currentState.keyText = "-";
currentState.readyFile = juce::File();
pendingUrl = cleaned;
hasPendingDownload = true;
}
worker.notify();
}
void YouTubeZapierdalaczAudioProcessor::analyzeLocalFile(const juce::File& file)
{
if (!file.existsAsFile())
return;
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = "Analiza tempa i tonacji...";
currentState.isBusy = true;
currentState.isReady = false;
currentState.bpmText = "-";
currentState.keyText = "-";
currentState.readyFile = juce::File();
pendingLocalFile = file;
hasPendingLocalAnalysis = true;
}
worker.notify();
}
void YouTubeZapierdalaczAudioProcessor::processLocalAnalysisJob(const juce::File& file)
{
updateState("Analiza tempa i tonacji...", true, false);
auto name = file.getFileNameWithoutExtension();
auto textBpm = extractBpmFromText(name, {});
auto textDetune = extractDetuneFromText(name, {});
AudioAnalysisResult dsp = analyzeAudioNative(file);
juce::String bpmDisplay = "-";
if (textBpm.isNotEmpty())
bpmDisplay = textBpm + " BPM";
else if (dsp.bpm > 0)
bpmDisplay = juce::String(dsp.bpm) + " BPM";
juce::String keyDisplay = "-";
if (dsp.key.isNotEmpty())
keyDisplay = textDetune.isNotEmpty() ? (dsp.key + " (" + textDetune + ")") : dsp.key;
else if (textDetune.isNotEmpty())
keyDisplay = "x (" + textDetune + ")";
updateState("Gotowe! Przeciagnij plik ponizej do DAW", false, true, bpmDisplay, keyDisplay, file);
}
void YouTubeZapierdalaczAudioProcessor::ensureToolsInstalled()
{
gInstallAttemptedInSession = true;
auto binDir = getBinDirectory();
binDir.createDirectory();
auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
auto deno = findExecutableInSystemOrBin(binDir, "deno");
if (ytdlp.existsAsFile() && ffmpeg.existsAsFile() && deno.existsAsFile())
{
updateState("Gotowy - wklej link lub upusc plik audio", false, false);
return;
}
updateState("Instalacja narzedzi pobierania (jednorazowo)...", true, false);
auto binPath = binDir.getFullPathName();
juce::String installLog;
juce::String dummyOut;
const juce::String gh = juce::String("https://") + "github.com" + juce::String::charToString('/');
#if JUCE_WINDOWS
if (!ytdlp.existsAsFile())
{
auto target = binDir.getChildFile("yt-dlp.exe");
auto url = gh + "yt-dlp/yt-dlp/releases/latest/download/" + "yt-dlp.exe";
downloadFileCurlWindows(url, target, installLog);
}
if (!ffmpeg.existsAsFile())
{
auto target = binDir.getChildFile("ffmpeg.exe");
auto extractDir = binDir.getChildFile("ff_tmp");
auto url = gh + "BtbN/FFmpeg-Builds/releases/download/latest/" + "ffmpeg-master-latest-win64-gpl.zip";
downloadAndExtractZipCurlWindows(url, extractDir, installLog);
auto found = extractDir.findChildFiles(juce::File::findFiles, true, "ffmpeg.exe");
if (found.size() > 0)
found.getFirst().copyFileTo(target);
extractDir.deleteRecursively();
}
if (!deno.existsAsFile())
{
auto target = binDir.getChildFile("deno.exe");
auto extractDir = binDir.getChildFile("deno_tmp");
auto url = gh + "denoland/deno/releases/latest/download/" + "deno-x86_64-pc-windows-msvc.zip";
downloadAndExtractZipCurlWindows(url, extractDir, installLog);
auto found = extractDir.findChildFiles(juce::File::findFiles, true, "deno.exe");
if (found.size() > 0)
found.getFirst().copyFileTo(target);
extractDir.deleteRecursively();
}
#else
if (!ytdlp.existsAsFile())
{
auto target = binDir.getChildFile("yt-dlp");
auto url = gh + "yt-dlp/yt-dlp/releases/latest/download/" + "yt-dlp_macos";
runProcessDirect({ "curl", "-fL", url, "-o", target.getFullPathName() }, dummyOut);
runProcessDirect({ "chmod", "+x", target.getFullPathName() }, dummyOut);
}
if (!ffmpeg.existsAsFile())
{
auto target = binDir.getChildFile("ffmpeg");
auto zipFile = binDir.getChildFile("ffmpeg.zip");
runProcessDirect({ "curl", "-fL", "evermeet.cx", "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "unzip", "-o", zipFile.getFullPathName(), "-d", binPath }, dummyOut);
runProcessDirect({ "chmod", "+x", target.getFullPathName() }, dummyOut);
zipFile.deleteFile();
}
if (!deno.existsAsFile())
{
auto target = binDir.getChildFile("deno");
auto zipFile = binDir.getChildFile("deno.zip");
auto arch = captureShellOutput("uname -m");
auto asset = arch.contains("arm64") ? "deno-aarch64-apple-darwin.zip" : "deno-x86_64-apple-darwin.zip";
auto url = gh + "denoland/deno/releases/latest/download/" + asset;
runProcessDirect({ "curl", "-fL", url, "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "unzip", "-o", zipFile.getFullPathName(), "-d", binPath }, dummyOut);
runProcessDirect({ "chmod", "+x", target.getFullPathName() }, dummyOut);
zipFile.deleteFile();
}
#endif
if (installLog.isNotEmpty())
binDir.getChildFile("install_log.txt").replaceWithText(installLog);
updateState("Gotowy - wklej link lub upusc plik audio", false, false);
}
void YouTubeZapierdalaczAudioProcessor::processDownloadJob(const juce::String& url)
{
const double jobStartSec = juce::Time::getMillisecondCounterHiRes() * 0.001;
auto binDir = getBinDirectory();
auto outDir = getOutputDirectory();
outDir.createDirectory();
auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
auto deno = findExecutableInSystemOrBin(binDir, "deno");
if (!ytdlp.existsAsFile() && !gInstallAttemptedInSession)
{
ensureToolsInstalled();
ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
deno = findExecutableInSystemOrBin(binDir, "deno");
}
if (!ytdlp.existsAsFile())
{
updateState("Brak yt-dlp - sprawdz internet", false, false);
return;
}
auto jobId = "ytz_" + juce::String(juce::Time::currentTimeMillis());
auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(jobId);
tempDir.createDirectory();
auto tickDownload = std::bind(&StatusTickHelper::call, this, jobStartSec, "Pobieranie...", std::placeholders::_1);
tickDownload(0.0);
auto titleFile = tempDir.getChildFile("title.txt");
auto descFile = tempDir.getChildFile("desc.txt");
juce::StringArray metaArgs;
metaArgs.add(ytdlp.getFullPathName());
metaArgs.add("--no-playlist");
metaArgs.add("--skip-download");
metaArgs.add("--encoding");
metaArgs.add("utf-8");
if (deno.existsAsFile())
{
metaArgs.add("--js-runtimes");
metaArgs.add("deno:" + deno.getFullPathName());
}
metaArgs.add("--print-to-file");
metaArgs.add("before_dl:%(title)s");
metaArgs.add(titleFile.getFullPathName());
metaArgs.add("--print-to-file");
metaArgs.add("before_dl:%(description)s");
metaArgs.add(descFile.getFullPathName());
metaArgs.add(url);
juce::String metaOut;
runProcessWithLiveTimer(metaArgs, metaOut, tickDownload);
juce::String titleText = titleFile.existsAsFile() ? titleFile.loadFileAsString().trim() : juce::String();
juce::String descText = descFile.existsAsFile() ? descFile.loadFileAsString().trim() : juce::String();
auto bpm = extractBpmFromText(titleText, descText);
auto detune = extractDetuneFromText(titleText, descText);
auto tempOutTemplate = tempDir.getChildFile("%(title)s.%(ext)s").getFullPathName();
juce::StringArray dlArgs;
dlArgs.add(ytdlp.getFullPathName());
dlArgs.add("--no-playlist");
dlArgs.add("--no-part");
dlArgs.add("--force-overwrites");
dlArgs.add("--windows-filenames");
if (ffmpeg.existsAsFile())
{
dlArgs.add("--ffmpeg-location");
dlArgs.add(ffmpeg.getParentDirectory().getFullPathName());
}
if (deno.existsAsFile())
{
dlArgs.add("--js-runtimes");
dlArgs.add("deno:" + deno.getFullPathName());
}
dlArgs.add("-x");
dlArgs.add("--audio-format");
dlArgs.add("wav");
dlArgs.add("--postprocessor-args");
dlArgs.add("ExtractAudio:-acodec pcm_s16le -ar 48000");
dlArgs.add("-o");
dlArgs.add(tempOutTemplate);
dlArgs.add(url);
juce::String dlOut;
int exitCode = runProcessWithLiveTimer(dlArgs, dlOut, tickDownload);
auto wavFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.wav");
if (exitCode != 0 || wavFiles.isEmpty())
{
tempDir.deleteRecursively();
updateState("Blad pobierania - sprawdz link", false, false);
return;
}
auto tempWav = wavFiles.getFirst();
auto baseSanitizedTitle = tempWav.getFileNameWithoutExtension();
updateState("Analiza tempa i tonacji...", true, false);
AudioAnalysisResult dsp = analyzeAudioNative(tempWav);
juce::StringArray metaParts;
juce::String bpmDisplay = "-";
if (bpm.isNotEmpty())
{
bpmDisplay = bpm + " BPM";
metaParts.add(bpmDisplay);
}
else if (dsp.bpm > 0)
{
bpmDisplay = juce::String(dsp.bpm) + " BPM";
metaParts.add(bpmDisplay);
}
juce::String keyDisplay = "-";
if (dsp.key.isNotEmpty())
{
keyDisplay = detune.isNotEmpty() ? (dsp.key + " (" + detune + ")") : dsp.key;
metaParts.add(keyDisplay);
}
else if (detune.isNotEmpty())
{
keyDisplay = "x (" + detune + ")";
metaParts.add(keyDisplay);
}
juce::String finalFileName = baseSanitizedTitle;
if (metaParts.size() > 0)
finalFileName += " [" + metaParts.joinIntoString(" - ") + "]";
finalFileName += ".wav";
auto finalFile = outDir.getChildFile(finalFileName);
if (finalFile.existsAsFile())
finalFile.deleteFile();
bool moved = tempWav.moveFileTo(finalFile);
if (!moved || !finalFile.existsAsFile())
moved = tempWav.copyFileTo(finalFile);
tempDir.deleteRecursively();
if (!moved || !finalFile.existsAsFile())
{
updateState("Blad zapisu w Pobrane", false, false);
return;
}
updateState("Gotowe! Przeciagnij plik ponizej do DAW", false, true, bpmDisplay, keyDisplay, finalFile);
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
void YouTubeZapierdalaczAudioProcessor::processBlock(juce::AudioSampleBuffer& buffer, juce::MidiBuffer&)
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
