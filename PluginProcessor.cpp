#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <keyfinder.h>
#include <regex>
#include <cmath>
#include <vector>
#include <algorithm>
#include <functional>

#if defined(_WIN32) || defined(_WIN64)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <shlobj.h>
#endif

namespace
{
    typedef std::vector<float> FloatVec;
    typedef std::vector<double> DoubleVec;
    typedef std::unique_ptr<juce::AudioFormatReader> ReaderPtr;
    typedef std::unique_ptr<juce::FileOutputStream> OutStreamPtr;
    typedef std::unique_ptr<juce::AudioFormatWriter> WriterPtr;
    typedef std::function<void(double, float)> ProgressCallback;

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

    void injectSpectralWatermark(const juce::File& wavFile)
    {
        if (!wavFile.existsAsFile())
            return;

        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();

        ReaderPtr reader(formatManager.createReaderFor(wavFile));
        if (reader == nullptr || reader->sampleRate < 44100.0 || reader->lengthInSamples <= 0)
            return;

        const double sr = reader->sampleRate;
        const int numCh = (int) reader->numChannels;
        const int totalSamples = (int) reader->lengthInSamples;

        const int firstGroupStart = (int) (sr * 1.0);
        const int groupInterval   = (int) (sr * 5.0);
        const int pulseLen        = (int) (sr * 0.50);
        const int pulseStep       = (int) (sr * 1.00);
        const int fadeLen         = (int) (sr * 0.025);

        if (totalSamples < firstGroupStart + pulseLen)
            return;

        juce::AudioSampleBuffer buffer(numCh, totalSamples);
        if (!reader->read(&buffer, 0, totalSamples, 0, true, true))
            return;

        reader.reset();

        const double f1 = 18300.0;
        const double f2 = 18700.0;
        const double f3 = 19100.0;
        const double fSub = 15.0;
        const float ampHi = 0.0050f;
        const float ampSub = 0.0060f;
        const double twoPi = 6.28318530717958647692;

        for (int gStart = firstGroupStart; gStart < totalSamples; gStart += groupInterval)
        {
            for (int p = 0; p < 3; ++p)
            {
                int pStart = gStart + p * pulseStep;
                if (pStart >= totalSamples)
                    break;

                int maxLen = juce::jmin(pulseLen, totalSamples - pStart);
                for (int i = 0; i < maxLen; ++i)
                {
                    float env = 1.0f;
                    if (i < fadeLen)
                        env = (float) i / (float) fadeLen;
                    else if (i > maxLen - fadeLen)
                        env = (float) (maxLen - i) / (float) fadeLen;

                    double t = (double) i / sr;
                    double sigHi = std::sin(twoPi * f1 * t)
                                 + std::sin(twoPi * f2 * t)
                                 + std::sin(twoPi * f3 * t);
                    double sigSub = std::sin(twoPi * fSub * t);

                    float sampleVal = ((float) sigHi * ampHi + (float) sigSub * ampSub) * env;
                    int idx = pStart + i;

                    for (int ch = 0; ch < numCh; ++ch)
                    {
                        float cur = buffer.getSample(ch, idx);
                        buffer.setSample(ch, idx, juce::jlimit(-1.0f, 1.0f, cur + sampleVal));
                    }
                }
            }
        }

        auto tmpOut = wavFile.getSiblingFile(wavFile.getFileNameWithoutExtension() + "_wm.wav");
        tmpOut.deleteFile();

        juce::WavAudioFormat wavFormat;
        OutStreamPtr outStream(tmpOut.createOutputStream());
        if (outStream != nullptr)
        {
            WriterPtr writer(wavFormat.createWriterFor(outStream.get(), sr, (unsigned int) numCh, 16, {}, 0));

            if (writer != nullptr)
            {
                outStream.release();
                writer->writeFromAudioSampleBuffer(buffer, 0, totalSamples);
                writer.reset();

                wavFile.deleteFile();
                tmpOut.moveFileTo(wavFile);
            }
        }
    }

    int estimateBpmNativeCpp(const FloatVec& monoSamples, double sampleRate)
    {
        if (monoSamples.size() < (size_t) (sampleRate * 4.0) || sampleRate <= 0.0)
            return 0;

        const size_t hop = 256;
        const size_t win = 512;
        if (monoSamples.size() <= win)
            return 0;

        const size_t numFrames = (monoSamples.size() - win) / hop;
        if (numFrames < 64)
            return 0;

        juce::dsp::FFT fft(9);
        FloatVec fftBuf(1024, 0.0f);
        FloatVec prevMag(257, 0.0f);
        DoubleVec onsetEnv(numFrames, 0.0);

        const size_t binLowMin = (size_t) juce::jmax(1, (int) std::floor(40.0 * (double) win / sampleRate));
        const size_t binLowMax = (size_t) juce::jmin(256, (int) std::ceil(250.0 * (double) win / sampleRate));
        const size_t binHiMin  = (size_t) juce::jmax(1, (int) std::floor(800.0 * (double) win / sampleRate));
        const size_t binHiMax  = (size_t) juce::jmin(256, (int) std::ceil(4500.0 * (double) win / sampleRate));

        const float twoPiF = 6.28318530717958647692f;

        for (size_t f = 0; f < numFrames; ++f)
        {
            const size_t offset = f * hop;
            std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);

            for (size_t n = 0; n < win; ++n)
            {
                float w = 0.5f * (1.0f - std::cos(twoPiF * (float) n / (float) (win - 1)));
                fftBuf[n] = monoSamples[offset + n] * w;
            }

            fft.performFrequencyOnlyForwardTransform(fftBuf.data());

            double fluxLow = 0.0;
            double fluxHi = 0.0;

            for (size_t b = binLowMin; b <= binLowMax; ++b)
            {
                float m = std::log1p(fftBuf[b]);
                float diff = m - prevMag[b];
                if (diff > 0.0f)
fluxLow += (double) diff;
prevMag[b] = m;
}
for (size_t b = binHiMin; b <= binHiMax; ++b)
{
float m = std::log1p(fftBuf[b]);
float diff = m - prevMag[b];
if (diff > 0.0f)
fluxHi += (double) diff;
prevMag[b] = m;
}
onsetEnv[f] = 0.60 * fluxLow + 0.40 * fluxHi;
}
double meanEnv = 0.0;
for (double v : onsetEnv)
meanEnv += v;
meanEnv /= (double) numFrames;
for (double& v : onsetEnv)
v -= meanEnv;
const double envRate = sampleRate / (double) hop;
const double twoPi = 6.28318530717958647692;
auto evalCombMag = [&](double bpm) -> double
{
double w1 = twoPi * (bpm / 60.0) / envRate;
double w05 = twoPi * (bpm / 120.0) / envRate;
double w2 = twoPi * (bpm / 30.0) / envRate;
double re1 = 0.0, im1 = 0.0;
double re05 = 0.0, im05 = 0.0;
double re2 = 0.0, im2 = 0.0;
for (size_t n = 0; n < numFrames; ++n)
{
double x = onsetEnv[n];
double dn = (double) n;
re1  += x * std::cos(w1 * dn);
im1  -= x * std::sin(w1 * dn);
re05 += x * std::cos(w05 * dn);
im05 -= x * std::sin(w05 * dn);
re2  += x * std::cos(w2 * dn);
im2  -= x * std::sin(w2 * dn);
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
ReaderPtr reader(formatManager.createReaderFor(audioFile));
if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
return res;
const double sr = reader->sampleRate;
const int numCh = (int) reader->numChannels;
const juce::int64 maxSamples = (juce::int64) (sr * 120.0);
const juce::int64 totalSamples = reader->lengthInSamples;
const juce::int64 samplesToRead = totalSamples < maxSamples ? totalSamples : maxSamples;
const juce::int64 startSample = totalSamples > samplesToRead ? (totalSamples - samplesToRead) / 5 : 0;
juce::AudioSampleBuffer buffer(numCh, (int) samplesToRead);
if (!reader->read(&buffer, 0, (int) samplesToRead, startSample, true, true))
return res;
FloatVec mono((size_t) samplesToRead, 0.0f);
for (int ch = 0; ch < numCh; ++ch)
{
const float* src = buffer.getReadPointer(ch);
for (juce::int64 i = 0; i < samplesToRead; ++i)
mono[(size_t) i] += src[i];
}
if (numCh > 1)
{
const float invCh = 1.0f / (float) numCh;
for (float& s : mono)
s *= invCh;
}
try
{
KeyFinder::AudioData kfAudio;
kfAudio.setFrameRate((unsigned int) sr);
kfAudio.setChannels(1);
kfAudio.addToSampleCount((unsigned int) mono.size());
for (size_t i = 0; i < mono.size(); ++i)
kfAudio.setSample((unsigned int) i, (double) mono[i]);
KeyFinder::KeyFinder kf;
KeyFinder::key_t detectedKey = kf.keyOfAudio(kfAudio);
res.key = keyFinderEnumToString(detectedKey);
}
catch (...)
{
res.key = {};
}
res.bpm = estimateBpmNativeCpp(mono, sr);
return res;
}
int runProcessWithProgress(const juce::StringArray& args, juce::String& outputOut,
const ProgressCallback& onTick)
{
juce::ChildProcess proc;
if (!proc.start(args, 0))
return -1;
const double startSec = juce::Time::getMillisecondCounterHiRes() * 0.001;
float lastPct = -1.0f;
juce::String lineBuffer;
juce::MemoryBlock memBuf(512, true);
char* buf = (char*) memBuf.getData();
while (proc.isRunning())
{
int bytesRead = proc.readProcessOutput(buf, 511);
if (bytesRead > 0)
{
buf[bytesRead] = '\0';
juce::String chunk = juce::String::fromUTF8(buf, bytesRead);
outputOut += chunk;
lineBuffer += chunk;
int nlPos = -1;
while ((nlPos = lineBuffer.indexOfAnyOf("\r\n")) >= 0)
{
auto line = lineBuffer.substring(0, nlPos).trim();
lineBuffer = lineBuffer.substring(nlPos + 1);
int pctIdx = line.indexOf("%");
if (pctIdx > 0)
{
int startIdx = pctIdx - 1;
while (startIdx >= 0 && (juce::CharacterFunctions::isDigit(line[startIdx]) || line[startIdx] == '.'))
--startIdx;
auto numStr = line.substring(startIdx + 1, pctIdx).trim();
if (numStr.isNotEmpty())
{
float val = numStr.getFloatValue();
if (val >= 0.0f && val <= 100.0f)
lastPct = val;
}
}
}
}
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
if (onTick)
onTick(elapsed, lastPct);
if (bytesRead <= 0)
juce::Thread::sleep(50);
}
auto remaining = proc.readAllProcessOutput();
if (remaining.isNotEmpty())
outputOut += remaining;
proc.waitForProcessToFinish(5000);
return (int) proc.getExitCode();
}
int runProcessDirect(const juce::StringArray& args, juce::String& outputOut)
{
return runProcessWithProgress(args, outputOut, nullptr);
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
if (localFile.existsAsFile() && localFile.getSize() > 100000)
return localFile;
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
if (localFile.existsAsFile() && localFile.getSize() > 100000)
return localFile;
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
#else
void downloadFileCurlMac(const juce::String& url, const juce::File& targetFile, juce::String& logOut)
{
juce::String out;
int code = runProcessDirect({ "curl", "-fL", "-A", "Mozilla/5.0", "--retry", "2", url, "-o", targetFile.getFullPathName() }, out);
logOut << "URL: " << url << "\nExit: " << code << "\nOut: " << out << "\n\n";
}
void prepareMacExecutable(const juce::File& exeFile, juce::String& logOut)
{
if (!exeFile.existsAsFile())
return;
juce::String out;
runProcessDirect({ "chmod", "+x", exeFile.getFullPathName() }, out);
runProcessDirect({ "xattr", "-cr", exeFile.getFullPathName() }, out);
int signCode = runProcessDirect({ "codesign", "--force", "--sign", "-", exeFile.getFullPathName() }, out);
logOut << "Prepare " << exeFile.getFileName() << " codesign=" << signCode << " " << out << "\n";
}
#endif
juce::String extractShortErrorReason(const juce::String& rawLog)
{
auto lines = juce::StringArray::fromLines(rawLog);
for (int i = lines.size(); --i >= 0;)
{
auto l = lines[i].trim();
if (l.startsWithIgnoreCase("ERROR:"))
{
auto msg = l.substring(6).trim();
if (msg.containsIgnoreCase("ffmpeg") || msg.containsIgnoreCase("ffprobe"))
return "Brak FFmpeg - sprawdz log w bin";
if (msg.length() > 48)
msg = msg.substring(0, 45) + "...";
return "Blad: " + msg;
}
}
return "Blad pobierania - sprawdz link";
}
}
ZaqrwiaczYtScAudioProcessor::WorkerThread::WorkerThread(ZaqrwiaczYtScAudioProcessor& p)
: juce::Thread("ZaqrwiaczYtScWorker"), processor(p)
{
}
void ZaqrwiaczYtScAudioProcessor::WorkerThread::run()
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
ZaqrwiaczYtScAudioProcessor::ZaqrwiaczYtScAudioProcessor()
: AudioProcessor(BusesProperties()
.withInput("Input", juce::AudioChannelSet::stereo(), true)
.withOutput("Output", juce::AudioChannelSet::stereo(), true)),
worker(*this)
{
getBinDirectory().createDirectory();
getOutputDirectory().createDirectory();
worker.startThread();
}
ZaqrwiaczYtScAudioProcessor::~ZaqrwiaczYtScAudioProcessor()
{
worker.stopThread(5000);
}
juce::File ZaqrwiaczYtScAudioProcessor::getBinDirectory() const
{
return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
.getChildFile("ZaqrwiaczYtSc")
.getChildFile("bin");
}
juce::File ZaqrwiaczYtScAudioProcessor::getOutputDirectory() const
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
void ZaqrwiaczYtScAudioProcessor::setStatusAndProgress(const juce::String& status, float progressValue)
{
updateState(status, true, false, progressValue);
}
void ZaqrwiaczYtScAudioProcessor::updateState(const juce::String& status, bool busy, bool ready,
float progressValue,
const juce::String& bpm, const juce::String& key,
const juce::File& file)
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = status;
currentState.isBusy = busy;
currentState.isReady = ready;
currentState.progress = juce::jlimit(0.0f, 1.0f, progressValue);
if (bpm.isNotEmpty()) currentState.bpmText = bpm;
if (key.isNotEmpty()) currentState.keyText = key;
if (file.existsAsFile()) currentState.readyFile = file;
}
ZaqrwiaczYtScAudioProcessor::StateSnapshot ZaqrwiaczYtScAudioProcessor::getStateSnapshot() const
{
const juce::ScopedLock sl(stateLock);
return currentState;
}
void ZaqrwiaczYtScAudioProcessor::startDownload(const juce::String& rawUrl)
{
auto cleaned = cleanUrl(rawUrl);
if (cleaned.isEmpty())
{
updateState("Wklej poprawny link https://...", false, false, 0.0f);
return;
}
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = "Pobieranie... 0%";
currentState.isBusy = true;
currentState.isReady = false;
currentState.progress = 0.02f;
currentState.bpmText = "-";
currentState.keyText = "-";
currentState.readyFile = juce::File();
pendingUrl = cleaned;
hasPendingDownload = true;
}
worker.notify();
}
void ZaqrwiaczYtScAudioProcessor::analyzeLocalFile(const juce::File& file)
{
if (!file.existsAsFile())
return;
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = "Analiza tempa i tonacji...";
currentState.isBusy = true;
currentState.isReady = false;
currentState.progress = 0.50f;
currentState.bpmText = "-";
currentState.keyText = "-";
currentState.readyFile = juce::File();
pendingLocalFile = file;
hasPendingLocalAnalysis = true;
}
worker.notify();
}
void ZaqrwiaczYtScAudioProcessor::processLocalAnalysisJob(const juce::File& file)
{
updateState("Analiza tempa i tonacji...", true, false, 0.65f);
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
updateState("Gotowe! Przeciagnij plik ponizej do DAW", false, true, 1.0f, bpmDisplay, keyDisplay, file);
}
void ZaqrwiaczYtScAudioProcessor::ensureToolsInstalled()
{
gInstallAttemptedInSession = true;
auto binDir = getBinDirectory();
binDir.createDirectory();
auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
auto deno = findExecutableInSystemOrBin(binDir, "deno");
if (ytdlp.existsAsFile() && ffmpeg.existsAsFile() && deno.existsAsFile())
{
updateState("Gotowy - wklej link YT/SC lub upusc plik audio", false, false, 0.0f);
return;
}
updateState("Instalacja narzedzi pobierania (jednorazowo)...", true, false, 0.15f);
auto binPath = binDir.getFullPathName();
juce::String installLog;
juce::String dummyOut;
const juce::String gh = juce::String("https://") + "github.com" + juce::String::charToString('/');
#if JUCE_WINDOWS
if (!ytdlp.existsAsFile())
{
auto target = binDir.getChildFile("yt-dlp.exe");
target.deleteFile();
auto url = gh + "yt-dlp/yt-dlp/releases/latest/download/" + "yt-dlp.exe";
downloadFileCurlWindows(url, target, installLog);
}
updateState("Instalacja narzedzi pobierania (FFmpeg)...", true, false, 0.45f);
if (!ffmpeg.existsAsFile())
{
auto target = binDir.getChildFile("ffmpeg.exe");
target.deleteFile();
auto extractDir = binDir.getChildFile("ff_tmp");
auto url = gh + "BtbN/FFmpeg-Builds/releases/download/latest/" + "ffmpeg-master-latest-win64-gpl.zip";
downloadAndExtractZipCurlWindows(url, extractDir, installLog);
auto found = extractDir.findChildFiles(juce::File::findFiles, true, "ffmpeg.exe");
if (found.size() > 0)
found.getFirst().copyFileTo(target);
extractDir.deleteRecursively();
}
updateState("Instalacja narzedzi pobierania (Deno)...", true, false, 0.80f);
if (!deno.existsAsFile())
{
auto target = binDir.getChildFile("deno.exe");
target.deleteFile();
auto extractDir = binDir.getChildFile("deno_tmp");
auto url = gh + "denoland/deno/releases/latest/download/" + "deno-x86_64-pc-windows-msvc.zip";
downloadAndExtractZipCurlWindows(url, extractDir, installLog);
auto found = extractDir.findChildFiles(juce::File::findFiles, true, "deno.exe");
if (found.size() > 0)
found.getFirst().copyFileTo(target);
extractDir.deleteRecursively();
}
#else
auto arch = captureShellOutput("uname -m");
bool isArm = arch.contains("arm64");
if (!ytdlp.existsAsFile())
{
auto target = binDir.getChildFile("yt-dlp");
target.deleteFile();
auto url = gh + "yt-dlp/yt-dlp/releases/latest/download/" + "yt-dlp_macos";
downloadFileCurlMac(url, target, installLog);
prepareMacExecutable(target, installLog);
}
updateState("Instalacja narzedzi pobierania (FFmpeg)...", true, false, 0.45f);
if (!ffmpeg.existsAsFile())
{
auto target = binDir.getChildFile("ffmpeg");
target.deleteFile();
auto ffStaticAsset = isArm ? "ffmpeg-darwin-arm64" : "ffmpeg-darwin-x64";
auto ffStaticUrl = gh + "eugeneware/ffmpeg-static/releases/latest/download/" + ffStaticAsset;
downloadFileCurlMac(ffStaticUrl, target, installLog);
if (!target.existsAsFile() || target.getSize() < 1000000)
{
target.deleteFile();
auto zipFile = binDir.getChildFile("ffmpeg.zip");
downloadFileCurlMac("evermeet.cx", zipFile, installLog);
if (zipFile.existsAsFile() && zipFile.getSize() > 1000000)
runProcessDirect({ "unzip", "-o", zipFile.getFullPathName(), "-d", binPath }, dummyOut);
zipFile.deleteFile();
}
prepareMacExecutable(target, installLog);
}
updateState("Instalacja narzedzi pobierania (Deno)...", true, false, 0.80f);
if (!deno.existsAsFile())
{
auto target = binDir.getChildFile("deno");
target.deleteFile();
auto zipFile = binDir.getChildFile("deno.zip");
auto asset = isArm ? "deno-aarch64-apple-darwin.zip" : "deno-x86_64-apple-darwin.zip";
auto url = gh + "denoland/deno/releases/latest/download/" + asset;
downloadFileCurlMac(url, zipFile, installLog);
if (zipFile.existsAsFile() && zipFile.getSize() > 1000000)
runProcessDirect({ "unzip", "-o", zipFile.getFullPathName(), "-d", binPath }, dummyOut);
zipFile.deleteFile();
prepareMacExecutable(target, installLog);
}
#endif
if (installLog.isNotEmpty())
binDir.getChildFile("install_log.txt").replaceWithText(installLog);
updateState("Gotowy - wklej link YT/SC lub upusc plik audio", false, false, 0.0f);
}
void ZaqrwiaczYtScAudioProcessor::processDownloadJob(const juce::String& url)
{
auto binDir = getBinDirectory();
auto outDir = getOutputDirectory();
outDir.createDirectory();
auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
auto deno = findExecutableInSystemOrBin(binDir, "deno");
if ((!ytdlp.existsAsFile() || !ffmpeg.existsAsFile()) && !gInstallAttemptedInSession)
{
ensureToolsInstalled();
ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
deno = findExecutableInSystemOrBin(binDir, "deno");
}
if (!ytdlp.existsAsFile())
{
updateState("Brak yt-dlp - sprawdz internet", false, false, 0.0f);
return;
}
auto jobId = "zqys_" + juce::String(juce::Time::currentTimeMillis());
auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(jobId);
tempDir.createDirectory();
setStatusAndProgress("Pobieranie... 2%", 0.02f);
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
runProcessWithProgress(metaArgs, metaOut, [this](double elapsed, float)
{
float p = juce::jmin(0.10f, 0.02f + (float) elapsed * 0.015f);
int pctDisp = juce::roundToInt(p * 100.0f);
setStatusAndProgress("Pobieranie... " + juce::String(pctDisp) + "%", p);
});
juce::String titleText = titleFile.existsAsFile() ? titleFile.loadFileAsString().trim() : juce::String();
juce::String descText = descFile.existsAsFile() ? descFile.loadFileAsString().trim() : juce::String();
auto bpm = extractBpmFromText(titleText, descText);
auto detune = extractDetuneFromText(titleText, descText);
auto tempOutTemplate = tempDir.getChildFile("%(title)s.%(ext)s").getFullPathName();
juce::StringArray dlArgs;
dlArgs.add(ytdlp.getFullPathName());
dlArgs.add("--no-playlist");
dlArgs.add("--newline");
dlArgs.add("--no-part");
dlArgs.add("--force-overwrites");
dlArgs.add("--windows-filenames");
if (ffmpeg.existsAsFile())
{
dlArgs.add("--ffmpeg-location");
dlArgs.add(ffmpeg.getFullPathName());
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
int exitCode = runProcessWithProgress(dlArgs, dlOut, [this](double elapsed, float pct)
{
if (pct >= 0.0f)
{
float mapped = 0.10f + (pct / 100.0f) * 0.78f;
if (pct >= 99.9f)
setStatusAndProgress("Konwersja do WAV... 90%", 0.90f);
else
setStatusAndProgress("Pobieranie... " + juce::String(juce::roundToInt(mapped * 100.0f)) + "%", mapped);
}
else
{
float fallbackProg = juce::jmin(0.45f, 0.10f + (float) elapsed * 0.03f);
int pctDisp = juce::roundToInt(fallbackProg * 100.0f);
setStatusAndProgress("Pobieranie... " + juce::String(pctDisp) + "%", fallbackProg);
}
});
auto wavFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.wav");
if (exitCode != 0 || wavFiles.isEmpty())
{
binDir.getChildFile("last_dl_log.txt").replaceWithText("ExitCode: " + juce::String(exitCode) + "\n\n" + dlOut);
tempDir.deleteRecursively();
updateState(extractShortErrorReason(dlOut), false, false, 0.0f);
return;
}
auto tempWav = wavFiles.getFirst();
auto baseSanitizedTitle = tempWav.getFileNameWithoutExtension();
injectSpectralWatermark(tempWav);
setStatusAndProgress("Analiza tempa i tonacji... 95%", 0.95f);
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
updateState("Blad zapisu w Pobrane", false, false, 0.0f);
return;
}
updateState("Gotowe! Przeciagnij plik ponizej do DAW", false, true, 1.0f, bpmDisplay, keyDisplay, finalFile);
}
const juce::String ZaqrwiaczYtScAudioProcessor::getName() const { return "Zaqrwiacz YT/SC"; }
bool ZaqrwiaczYtScAudioProcessor::acceptsMidi() const { return false; }
bool ZaqrwiaczYtScAudioProcessor::producesMidi() const { return false; }
bool ZaqrwiaczYtScAudioProcessor::isMidiEffect() const { return false; }
double ZaqrwiaczYtScAudioProcessor::getTailLengthSeconds() const { return 0.0; }
int ZaqrwiaczYtScAudioProcessor::getNumPrograms() { return 1; }
int ZaqrwiaczYtScAudioProcessor::getCurrentProgram() { return 0; }
void ZaqrwiaczYtScAudioProcessor::setCurrentProgram(int) {}
const juce::String ZaqrwiaczYtScAudioProcessor::getProgramName(int) { return {}; }
void ZaqrwiaczYtScAudioProcessor::changeProgramName(int, const juce::String&) {}
void ZaqrwiaczYtScAudioProcessor::prepareToPlay(double, int) {}
void ZaqrwiaczYtScAudioProcessor::releaseResources() {}
void ZaqrwiaczYtScAudioProcessor::processBlock(juce::AudioSampleBuffer& buffer, juce::MidiBuffer&)
{
juce::ScopedNoDenormals noDenormals;
for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
buffer.clear(ch, 0, buffer.getNumSamples());
}
bool ZaqrwiaczYtScAudioProcessor::hasEditor() const { return true; }
juce::AudioProcessorEditor* ZaqrwiaczYtScAudioProcessor::createEditor()
{
return new ZaqrwiaczYtScAudioProcessorEditor(*this);
}
void ZaqrwiaczYtScAudioProcessor::getStateInformation(juce::MemoryBlock&) {}
void ZaqrwiaczYtScAudioProcessor::setStateInformation(const void*, int) {}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
return new ZaqrwiaczYtScAudioProcessor();
}
