#if defined(_WIN32) || defined(_WIN64)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>
#include <cmath>
#include <array>
#include <vector>
#include <algorithm>

namespace
{
    struct AudioAnalysisResult
    {
        int bpm { 0 };
        juce::String key;
        int tuningCents { 0 };
    };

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

    juce::String normalizeNote(const juce::String& noteRaw)
    {
        auto n = noteRaw.trim();
        if (n.isEmpty())
            return {};

        auto first = n.substring(0, 1).toUpperCase();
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

        t = t.replaceCharacters(".,;:()[]{}<>\"'/|-_", "                  ").trim();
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

    juce::String extractKeyFromText(const juce::String& title, const juce::String& desc)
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

    AudioAnalysisResult analyzeAudioFileDSP(const juce::File& file)
    {
        AudioAnalysisResult result;
        if (!file.existsAsFile())
            return result;

        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();

        std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
            return result;

        const double srcRate = reader->sampleRate;
        const juce::int64 maxSamplesToRead = (juce::int64) std::min(double(reader->lengthInSamples), srcRate * 150.0);
        const juce::int64 startSample = reader->lengthInSamples > maxSamplesToRead
            ? (reader->lengthInSamples - maxSamplesToRead) / 4
            : 0;

        const int blockSize = 65536;
        juce::AudioSampleBuffer readBuf((int) reader->numChannels, blockSize);

        const int decim = std::max(1, (int) std::round(srcRate / 11025.0));
        const double procRate = srcRate / double(decim);

        std::vector<float> mono;
        mono.reserve(size_t(maxSamplesToRead / decim) + 1024);

        juce::int64 pos = startSample;
        juce::int64 remaining = maxSamplesToRead;
        double acc = 0.0;
        int accCount = 0;

        while (remaining > 0)
        {
            int toRead = (int) std::min(juce::int64(blockSize), remaining);
            if (!reader->read(&readBuf, 0, toRead, pos, true, true))
                break;

            int numCh = readBuf.getNumChannels();
            for (int i = 0; i < toRead; ++i)
            {
                float s = 0.0f;
                for (int ch = 0; ch < numCh; ++ch)
                    s += readBuf.getSample(ch, i);
                s /= float(std::max(1, numCh));

                acc += double(s);
                ++accCount;
                if (accCount >= decim)
                {
                    mono.push_back(float(acc / double(accCount)));
                    acc = 0.0;
                    accCount = 0;
                }
            }

            pos += toRead;
            remaining -= toRead;
        }

        if (mono.size() < size_t(procRate * 3.0))
            return result;

        constexpr int fftOrder = 13;
        constexpr int fftSize = 1 << fftOrder;
        constexpr int hopSize = 512;

        juce::dsp::FFT fft(fftOrder);
        std::vector<float> window(fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[size_t(i)] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * float(i) / float(fftSize - 1)));

        std::vector<float> fftData(fftSize * 2, 0.0f);
        std::vector<float> prevMag(fftSize / 2, 0.0f);
        std::vector<double> onsetEnv;
        onsetEnv.reserve(mono.size() / hopSize + 16);

        std::array<double, 36> hpcp36 {};
        std::array<double, 12> bassChroma {};

        const int minBin = std::max(1, (int) std::floor(35.0 * fftSize / procRate));
        const int maxBin = std::min(fftSize / 2 - 1, (int) std::ceil(4200.0 * fftSize / procRate));

        for (size_t offset = 0; offset + fftSize <= mono.size(); offset += hopSize)
        {
            std::fill(fftData.begin(), fftData.end(), 0.0f);
            double frameEnergy = 0.0;
            for (int i = 0; i < fftSize; ++i)
            {
                float v = mono[offset + size_t(i)] * window[size_t(i)];
                fftData[size_t(i)] = v;
                frameEnergy += double(v * v);
            }

            if (frameEnergy < 1e-8)
            {
                onsetEnv.push_back(0.0);
                continue;
            }

            fft.performFrequencyOnlyForwardTransform(fftData.data());

            double fluxLow = 0.0;
            double fluxMid = 0.0;
            double fluxHigh = 0.0;

            for (int b = minBin; b <= maxBin; ++b)
            {
                float mag = fftData[size_t(b)];
                float diff = std::max(0.0f, mag - prevMag[size_t(b)]);
                prevMag[size_t(b)] = mag;

                double freq = double(b) * procRate / double(fftSize);
                if (freq < 180.0)
                    fluxLow += double(diff);
                else if (freq < 2000.0)
                    fluxMid += double(diff);
                else
                    fluxHigh += double(diff);

                if (b > minBin && b < maxBin && mag > fftData[size_t(b - 1)] && mag >= fftData[size_t(b + 1)])
                {
                    double y0 = double(fftData[size_t(b - 1)]);
                    double y1 = double(mag);
                    double y2 = double(fftData[size_t(b + 1)]);
                    double denom = (y0 - 2.0 * y1 + y2);
                    double delta = (std::abs(denom) > 1e-12) ? 0.5 * (y0 - y2) / denom : 0.0;
                    double exactFreq = (double(b) + delta) * procRate / double(fftSize);

                    if (exactFreq >= 40.0 && exactFreq <= 3500.0)
                    {
double midi = 69.0 + 12.0 * std::log2(exactFreq / 440.0);
double bin36f = std::fmod(midi * 3.0, 36.0);
if (bin36f < 0.0) bin36f += 36.0;
int idx0 = ((int) std::floor(bin36f)) % 36;
int idx1 = (idx0 + 1) % 36;
double frac = bin36f - std::floor(bin36f);
double weight = std::pow(y1, 1.35);
if (exactFreq < 150.0)
weight *= 1.8;
hpcp36[size_t(idx0)] += weight * (1.0 - frac);
hpcp36[size_t(idx1)] += weight * frac;
if (exactFreq >= 40.0 && exactFreq <= 165.0)
{
int pc = (((int) std::round(midi)) % 12 + 12) % 12;
bassChroma[size_t(pc)] += weight;
}
}
}
}
onsetEnv.push_back(fluxLow * 1.8 + fluxMid * 1.0 + fluxHigh * 0.7);
}
// --- BPM Estimation (100 - 220 BPM range) ---
if (onsetEnv.size() > 64)
{
const int winFrames = std::max(4, (int) std::round(0.4 * procRate / hopSize));
std::vector normOnset(onsetEnv.size(), 0.0);
for (size_t i = 0; i < onsetEnv.size(); ++i)
{
size_t s = (i > size_t(winFrames)) ? i - size_t(winFrames) : 0;
size_t e = std::min(onsetEnv.size(), i + size_t(winFrames) + 1);
double sum = 0.0;
for (size_t j = s; j < e; ++j)
sum += onsetEnv[j];
double mean = sum / double(e - s);
normOnset[i] = std::max(0.0, onsetEnv[i] - mean * 1.05);
}
const double envRate = procRate / double(hopSize);
double bestScore = -1.0;
double bestRawBpm = 120.0;
for (double candBpm = 55.0; candBpm <= 220.0; candBpm += 0.25)
{
double lagF = (60.0 / candBpm) * envRate;
int lag0 = (int) std::floor(lagF);
int lag1 = lag0 + 1;
double frac = lagF - double(lag0);
if (lag1 >= (int) (normOnset.size() / 2))
continue;
double acf = 0.0;
int count = 0;
for (size_t i = 0; i + size_t(lag1) < normOnset.size(); ++i)
{
double vLag = normOnset[i + size_t(lag0)] * (1.0 - frac)
+ normOnset[i + size_t(lag1)] * frac;
acf += normOnset[i] * vLag;
++count;
}
if (count > 0)
acf /= double(count);
double lag2F = lagF * 2.0;
int l2_0 = (int) std::floor(lag2F);
int l2_1 = l2_0 + 1;
if (l2_1 < (int) (normOnset.size() / 2))
{
double f2 = lag2F - double(l2_0);
double acf2 = 0.0;
int c2 = 0;
for (size_t i = 0; i + size_t(l2_1) < normOnset.size(); ++i)
{
double v2 = normOnset[i + size_t(l2_0)] * (1.0 - f2)
+ normOnset[i + size_t(l2_1)] * f2;
acf2 += normOnset[i] * v2;
++c2;
}
if (c2 > 0)
acf += 0.45 * (acf2 / double(c2));
}
double folded = candBpm;
while (folded < 100.0) folded *= 2.0;
while (folded > 220.0) folded *= 0.5;
double prior = 1.0 + 0.12 * std::exp(-std::pow((folded - 138.0) / 38.0, 2.0));
double score = acf * prior;
if (score > bestScore)
{
bestScore = score;
bestRawBpm = candBpm;
}
}
double finalBpm = bestRawBpm;
while (finalBpm < 100.0)
finalBpm *= 2.0;
while (finalBpm > 220.0)
finalBpm *= 0.5;
result.bpm = (int) std::round(finalBpm);
}
// --- Key Estimation ---
double totalHpcp = 0.0;
for (double v : hpcp36) totalHpcp += v;
if (totalHpcp > 0.0)
{
double s0 = 0.0, s1 = 0.0, s2 = 0.0;
for (int n = 0; n < 12; ++n)
{
s0 += hpcp36[size_t(n * 3)];
s1 += hpcp36[size_t(n * 3 + 1)];
s2 += hpcp36[size_t(n * 3 + 2)];
}
int shift = 0;
if (s1 > s0 && s1 >= s2) { shift = 1; result.tuningCents = 33; }
else if (s2 > s0 && s2 > s1) { shift = 2; result.tuningCents = -33; }
std::array<double, 12> chroma {};
for (int n = 0; n < 12; ++n)
{
int center = (n * 3 + shift) % 36;
int left = (center + 35) % 36;
int right = (center + 1) % 36;
chroma[size_t(n)] = hpcp36[size_t(center)]
+ 0.35 * (hpcp36[size_t(left)] + hpcp36[size_t(right)]);
}
double maxC = *std::max_element(chroma.begin(), chroma.end());
double maxB = *std::max_element(bassChroma.begin(), bassChroma.end());
if (maxC > 0.0)
for (double& v : chroma) v /= maxC;
if (maxB > 0.0)
for (double& v : bassChroma) v /= maxB;
const std::array<double, 12> majProfile { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
const std::array<double, 12> minProfile { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
const std::array<const char*, 12> noteNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
auto pearson = [](const std::array<double, 12>& x, const std::array<double, 12>& prof, int root)
{
double mx = 0.0, my = 0.0;
for (int i = 0; i < 12; ++i)
{
mx += x[size_t((root + i) % 12)];
my += prof[size_t(i)];
}
mx /= 12.0;
my /= 12.0;
double num = 0.0, dx2 = 0.0, dy2 = 0.0;
for (int i = 0; i < 12; ++i)
{
double dx = x[size_t((root + i) % 12)] - mx;
double dy = prof[size_t(i)] - my;
num += dx * dy;
dx2 += dx * dx;
dy2 += dy * dy;
}
double den = std::sqrt(dx2 * dy2);
return (den > 1e-12) ? (num / den) : -1.0;
};
double bestCorr = -999.0;
juce::String bestKey;
for (int root = 0; root < 12; ++root)
{
double bassRootBonus = (maxB > 0.0) ? (0.14 * bassChroma[size_t(root)]) : 0.0;
double majScore = pearson(chroma, majProfile, root) + bassRootBonus;
if (majScore > bestCorr)
{
bestCorr = majScore;
bestKey = juce::String(noteNames[size_t(root)]);
}
double minScore = pearson(chroma, minProfile, root) + bassRootBonus + 0.02;
if (minScore > bestCorr)
{
bestCorr = minScore;
bestKey = juce::String(noteNames[size_t(root)]) + "m";
}
}
result.key = bestKey;
}
return result;
}
int runProcessDirect(const juce::StringArray& args, juce::String& outputOut)
{
juce::ChildProcess proc;
if (!proc.start(args, 0))
return -1;
outputOut = proc.readAllProcessOutput();
proc.waitForProcessToFinish(180000);
return (int) proc.getExitCode();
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
auto whichOut = captureShellOutput("export PATH=$PATH:/opt/homebrew/bin:/usr/local/bin:$HOME/.deno/bin; which " + baseName + " 2>/dev/null");
if (whichOut.isNotEmpty())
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
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders",
                        0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        std::vector<wchar_t> rawPath(2048, 0);
        DWORD dataSize = (DWORD) (rawPath.size() * sizeof(wchar_t));
        DWORD type = 0;
        if (RegQueryValueExW(hKey, L"{374DE290-123F-4565-9164-39C4925E467B}", nullptr, &type,
                             (LPBYTE) rawPath.data(), &dataSize) == ERROR_SUCCESS)
        {
            std::vector<wchar_t> expandedPath(2048, 0);
            ExpandEnvironmentStringsW(rawPath.data(), expandedPath.data(), (DWORD) expandedPath.size());
            RegCloseKey(hKey);
            juce::File dlDir(juce::String(expandedPath.data()).trim());
            if (dlDir.getFullPathName().isNotEmpty())
            {
                dlDir.createDirectory();
                return dlDir;
            }
        }
        RegCloseKey(hKey);
    }
   #endif

    auto fallback = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
    fallback.createDirectory();
    return fallback;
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
currentState.statusText = "Pobieranie...";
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
auto name = file.getFileNameWithoutExtension();
auto textBpm = extractBpmFromText(name, {});
auto textKey = extractKeyFromText(name, {});
auto textDetune = extractDetuneFromText(name, {});
AudioAnalysisResult dsp;
if (textBpm.isEmpty() || textKey.isEmpty())
dsp = analyzeAudioFileDSP(file);
juce::String bpmDisplay = "-";
if (textBpm.isNotEmpty())
bpmDisplay = textBpm + " BPM";
else if (dsp.bpm > 0)
bpmDisplay = "~" + juce::String(dsp.bpm) + " BPM";
juce::String keyDisplay = "-";
if (textKey.isNotEmpty())
{
keyDisplay = textDetune.isNotEmpty() ? (textKey + " (" + textDetune + ")") : textKey;
}
else if (dsp.key.isNotEmpty())
{
keyDisplay = "~" + dsp.key;
if (textDetune.isNotEmpty())
keyDisplay += " (" + textDetune + ")";
}
else if (textDetune.isNotEmpty())
{
keyDisplay = "x (" + textDetune + ")";
}
updateState("Gotowe! Przeciagnij plik ponizej do DAW", false, true, bpmDisplay, keyDisplay, file);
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
updateState("Gotowy - wklej link lub upusc plik audio", false, false);
return;
}
updateState("Pierwsze uruchomienie: pobieranie narzedzi...", true, false);
auto binPath = binDir.getFullPathName();
juce::String dummyOut;
#if JUCE_WINDOWS
if (!ytdlp.existsAsFile())
{
auto target = binDir.getChildFile("yt-dlp.exe");
auto url = juce::String("https://") + "github.com";
runProcessDirect({ "curl.exe", "-fL", url, "-o", target.getFullPathName() }, dummyOut);
}
if (!ffmpeg.existsAsFile())
{
auto target = binDir.getChildFile("ffmpeg.exe");
auto zipFile = binDir.getChildFile("ffmpeg.zip");
auto extractDir = binDir.getChildFile("ff_tmp");
extractDir.createDirectory();
auto url = juce::String("https://") + "github.com";
runProcessDirect({ "curl.exe", "-fL", url, "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "tar", "-xf", zipFile.getFullPathName(), "-C", extractDir.getFullPathName() }, dummyOut);
auto found = extractDir.findChildFiles(juce::File::findFiles, true, "ffmpeg.exe");
if (found.size() > 0)
found.getFirst().copyFileTo(target);
zipFile.deleteFile();
extractDir.deleteRecursively();
}
if (!deno.existsAsFile())
{
auto zipFile = binDir.getChildFile("deno.zip");
auto url = juce::String("https://") + "github.com";
runProcessDirect({ "curl.exe", "-fL", url, "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "tar", "-xf", zipFile.getFullPathName(), "-C", binPath }, dummyOut);
zipFile.deleteFile();
}
#else
if (!ytdlp.existsAsFile())
{
auto target = binDir.getChildFile("yt-dlp");
auto url = juce::String("https://") + "github.com";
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
auto url = juce::String("https://") + "github.com" + asset;
runProcessDirect({ "curl", "-fL", url, "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "unzip", "-o", zipFile.getFullPathName(), "-d", binPath }, dummyOut);
runProcessDirect({ "chmod", "+x", target.getFullPathName() }, dummyOut);
zipFile.deleteFile();
}
#endif
updateState("Gotowy - wklej link lub upusc plik audio", false, false);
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
updateState("Brak yt-dlp - sprawdz internet", false, false);
return;
}
auto jobId = "ytz_" + juce::String(juce::Time::currentTimeMillis());
auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(jobId);
tempDir.createDirectory();
updateState("Pobieranie...", true, false);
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
runProcessDirect(metaArgs, metaOut);
juce::String titleText = titleFile.existsAsFile() ? titleFile.loadFileAsString().trim() : juce::String();
juce::String descText = descFile.existsAsFile() ? descFile.loadFileAsString().trim() : juce::String();
auto bpm = extractBpmFromText(titleText, descText);
auto key = extractKeyFromText(titleText, descText);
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
dlArgs.add("ExtractAudio:-acodec pcm_s24le -ar 48000");
dlArgs.add("-o");
dlArgs.add(tempOutTemplate);
dlArgs.add(url);
juce::String dlOut;
int exitCode = runProcessDirect(dlArgs, dlOut);
auto wavFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.wav");
if (exitCode != 0 || wavFiles.isEmpty())
{
tempDir.deleteRecursively();
updateState("Blad pobierania - sprawdz link", false, false);
return;
}
auto tempWav = wavFiles.getFirst();
auto baseSanitizedTitle = tempWav.getFileNameWithoutExtension();
AudioAnalysisResult dsp;
if (bpm.isEmpty() || key.isEmpty())
{
updateState("Analiza tempa i tonacji...", true, false);
dsp = analyzeAudioFileDSP(tempWav);
}
juce::StringArray metaParts;
juce::String bpmDisplay = "-";
if (bpm.isNotEmpty())
{
bpmDisplay = bpm + " BPM";
metaParts.add(bpmDisplay);
}
else if (dsp.bpm > 0)
{
bpmDisplay = "~" + juce::String(dsp.bpm) + " BPM";
metaParts.add(juce::String(dsp.bpm) + " BPM");
}
juce::String keyDisplay = "-";
if (key.isNotEmpty())
{
keyDisplay = detune.isNotEmpty() ? (key + " (" + detune + ")") : key;
metaParts.add(keyDisplay);
}
else if (dsp.key.isNotEmpty())
{
keyDisplay = "~" + dsp.key;
if (detune.isNotEmpty())
keyDisplay += " (" + detune + ")";
metaParts.add(detune.isNotEmpty() ? (dsp.key + " (" + detune + ")") : dsp.key);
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
