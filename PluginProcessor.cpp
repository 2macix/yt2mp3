#if defined(_WIN32) || defined(_WIN64)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shlobj.h>
 #undef min
 #undef max
#endif

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>
#include <cmath>
#include <vector>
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

    int runProcessWithLiveProgress(const juce::StringArray& args, juce::String& outputOut,
                                   const std::function<void(double, float)>& onTick,
                                   const juce::File& stageFile = juce::File())
    {
        juce::ChildProcess proc;
        if (!proc.start(args, 0))
            return -1;

        const double startSec = juce::Time::getMillisecondCounterHiRes() * 0.001;
        float lastPct = -1.0f;
        std::regex pctRegex("download\\]\\s+(\\d+(?:\\.\\d+)?)%");
        juce::HeapBlock<char> buf(512, true);

        while (proc.isRunning())
        {
            int bytesRead = proc.readProcessOutput(buf.get(), 511);
            if (bytesRead > 0)
            {
                buf.get()[bytesRead] = '\0';
                juce::String chunk(buf.get());
                outputOut << chunk;

                std::string s = chunk.toStdString();
                std::smatch m;
                if (std::regex_search(s, m, pctRegex))
                {
                    float val = std::stof(m.str(1)) / 100.0f;
                    lastPct = juce::jlimit(0.0f, 1.0f, val);
                }
                else if (chunk.contains("ExtractAudio"))
                {
                    lastPct = 1.0f;
                }
            }

            if (stageFile.existsAsFile())
            {
                auto st = stageFile.loadFileAsString().trim();
                if (st.isNotEmpty())
                    lastPct = juce::jlimit(0.0f, 1.0f, st.getFloatValue());
            }

            double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
            if (onTick)
                onTick(elapsed, lastPct);

            if (bytesRead <= 0)
                juce::Thread::sleep(80);
        }

        outputOut << proc.readAllProcessOutput();
        proc.waitForProcessToFinish(5000);
        return (int) proc.getExitCode();
    }

    int runProcessDirect(const juce::StringArray& args, juce::String& outputOut)
    {
        return runProcessWithLiveProgress(args, outputOut, nullptr);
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

    juce::File getAnalyzerPythonExecutable(const juce::File& binDir)
    {
       #if JUCE_WINDOWS
        return binDir.getChildFile("essentia_env").getChildFile("Scripts").getChildFile("python.exe");
       #else
return binDir.getChildFile("essentia_env").getChildFile("bin").getChildFile("python");
#endif
}
bool isAnalyzerEnvReady(const juce::File& binDir)
{
auto pyExe = getAnalyzerPythonExecutable(binDir);
if (!pyExe.existsAsFile())
return false;
juce::String out;
return runProcessDirect({ pyExe.getFullPathName(), "-c", "import librosa, soundfile, scipy" }, out) == 0;
}
void writeAudioAnalyzerScript(const juce::File& scriptFile, const juce::File& resultFile, const juce::File& stageFile)
{
juce::String script;
script << "import os, sys, tempfile, traceback\n"
<< "os.environ['NUMBA_CACHE_DIR'] = tempfile.gettempdir()\n"
<< "os.environ['MPLCONFIGDIR'] = tempfile.gettempdir()\n"
<< "res_path = r'" << resultFile.getFullPathName() << "'\n"
<< "stg_path = r'" << stageFile.getFullPathName() << "'\n"
<< "def set_stg(v):\n"
<< "    try:\n"
<< "        open(stg_path, 'w', encoding='utf-8').write(str(v))\n"
<< "    except Exception:\n"
<< "        pass\n"
<< "try:\n"
<< "    set_stg(0.15)\n"
<< "    import numpy as np, soundfile as sf, librosa\n"
<< "    from scipy.signal import butter, sosfilt\n"
<< "    path = open(r'" << scriptFile.getSiblingFile("target_audio.txt").getFullPathName() << "', 'r', encoding='utf-8').read().strip()\n"
<< "    info = sf.info(path)\n"
<< "    sr = info.samplerate\n"
<< "    max_frames = int(sr * 80)\n"
<< "    start_frame = max(0, (info.frames - max_frames) // 4)\n"
<< "    y, sr = sf.read(path, start=start_frame, frames=max_frames, always_2d=True)\n"
<< "    y = np.mean(y, axis=1, dtype=np.float32)\n"
<< "    if sr != 22050:\n"
<< "        y = librosa.resample(y, orig_sr=sr, target_sr=22050)\n"
<< "        sr = 22050\n"
<< "    set_stg(0.40)\n"
<< "    y_harm, y_perc = librosa.effects.hpss(y, margin=3.0)\n"
<< "    hop = 256\n"
<< "    onset_low = librosa.onset.onset_strength(y=y_perc, sr=sr, hop_length=hop, fmin=40.0, fmax=250.0, n_mels=32)\n"
<< "    onset_snare = librosa.onset.onset_strength(y=y_perc, sr=sr, hop_length=hop, fmin=800.0, fmax=4500.0, n_mels=32)\n"
<< "    onset_env = 0.55 * onset_low + 0.45 * onset_snare\n"
<< "    ftg = np.abs(librosa.feature.fourier_tempogram(onset_envelope=onset_env, sr=sr, hop_length=hop, win_length=768))\n"
<< "    ftg_mean = np.mean(ftg, axis=1)\n"
<< "    freqs = librosa.fourier_tempo_frequencies(sr=sr, hop_length=hop, win_length=768)\n"
<< "    best_score, best_bpm = -1.0, 120.0\n"
<< "    for cand in np.linspace(95.0, 206.0, 2221):\n"
<< "        c = float(cand)\n"
<< "        s_beat = float(np.interp(c, freqs, ftg_mean))\n"
<< "        s_half = float(np.interp(c * 0.5, freqs, ftg_mean))\n"
<< "        s_double = float(np.interp(c * 2.0, freqs, ftg_mean))\n"
<< "        octave_bias = 1.04 if c <= 196.0 else 0.88\n"
<< "        score = (1.35 * s_beat + 0.75 * s_half + 0.65 * s_double) * octave_bias\n"
<< "        if score > best_score:\n"
<< "            best_score, best_bpm = score, c\n"
<< "    t_frames = np.arange(len(onset_env), dtype=np.float64) * (float(hop) / float(sr))\n"
<< "    env_zero = onset_env - np.mean(onset_env)\n"
<< "    fine_best_mag, fine_bpm = -1.0, best_bpm\n"
<< "    for cand in np.linspace(best_bpm - 2.0, best_bpm + 2.0, 401):\n"
<< "        c = float(cand)\n"
<< "        w1 = 2.0 * np.pi * (c / 60.0)\n"
<< "        w05 = 2.0 * np.pi * (c / 120.0)\n"
<< "        m1 = float(np.abs(np.sum(env_zero * np.exp(-1j * w1 * t_frames))))\n"
<< "        m05 = float(np.abs(np.sum(env_zero * np.exp(-1j * w05 * t_frames))))\n"
<< "        mag = m1 + 0.85 * m05\n"
<< "        if mag > fine_best_mag:\n"
<< "            fine_best_mag, fine_bpm = mag, c\n"
<< "    bpm_val = fine_bpm\n"
<< "    if bpm_val > 208.0:\n"
<< "        bpm_val *= 0.5\n"
<< "    set_stg(0.72)\n"
<< "    sos_sub = butter(6, 115.0, btype='lowpass', fs=sr, output='sos')\n"
<< "    y_sub = sosfilt(sos_sub, y_harm).astype(np.float32)\n"
<< "    sos_mid = butter(6, (95.0, 2600.0), btype='bandpass', fs=sr, output='sos')\n"
<< "    y_mid = sosfilt(sos_mid, y_harm).astype(np.float32)\n"
<< "    c_b_mat = librosa.feature.chroma_stft(y=y_sub, sr=sr, n_fft=16384, hop_length=512)\n"
<< "    c_h_mat = librosa.feature.chroma_cqt(y=y_mid, sr=sr, hop_length=512, fmin=98.0, n_octaves=5, bins_per_octave=36)\n"
<< "    c_b = np.mean(c_b_mat, axis=1)\n"
<< "    c_h = np.mean(c_h_mat, axis=1)\n"
<< "    c_b = c_b / (np.max(c_b) + 1e-8)\n"
<< "    c_h = c_h / (np.max(c_h) + 1e-8)\n"
<< "    n_cols = len(c_b_mat.T)\n"
<< "    edge_k = max(2, n_cols // 8)\n"
<< "    b_start = np.mean(np.take(c_b_mat, range(0, edge_k), axis=1), axis=1)\n"
<< "    b_end = np.mean(np.take(c_b_mat, range(max(0, n_cols - edge_k), n_cols), axis=1), axis=1)\n"
<< "    b_cad = 0.5 * (b_start + b_end)\n"
<< "    b_cad = b_cad / (np.max(b_cad) + 1e-8)\n"
<< "    cv = 0.60 * c_h + 0.40 * c_b\n"
<< "    shaath_maj = np.array((6.6, 2.0, 3.5, 2.1, 4.6, 4.0, 2.5, 5.2, 2.4, 3.7, 2.3, 3.4))\n"
<< "    shaath_min = np.array((6.5, 2.7, 3.5, 5.4, 2.6, 3.5, 2.5, 5.1, 4.0, 2.7, 4.3, 3.2))\n"
<< "    notes = ('C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B')\n"
<< "    best_score, best_key = -1e9, ''\n"
<< "    for i, note in enumerate(notes):\n"
<< "        b_root = float(c_b.item(i))\n"
<< "        b_edge = float(b_cad.item(i))\n"
<< "        b_subdom = float(c_b.item((i + 5) % 12))\n"
<< "        b_rel = float(c_b.item((i + 9) % 12))\n"
<< "        m3 = float(c_h.item((i + 4) % 12))\n"
<< "        b3 = float(c_h.item((i + 3) % 12))\n"
<< "        s_maj = float(np.corrcoef(cv, np.roll(shaath_maj, i)).item(1)) + 0.22 * b_root + 0.14 * b_edge - 0.12 * b_subdom - 0.14 * b_rel + 0.10 * (m3 - b3)\n"
<< "        if s_maj > best_score:\n"
<< "            best_score, best_key = s_maj, note\n"
<< "        s_min = float(np.corrcoef(cv, np.roll(shaath_min, i)).item(1)) + 0.22 * b_root + 0.14 * b_edge - 0.12 * b_subdom + 0.10 * (b3 - m3) + 0.03\n"
<< "        if s_min > best_score:\n"
<< "            best_score, best_key = s_min, note + 'm'\n"
<< "    set_stg(1.0)\n"
<< "    out_txt = f'BPM={round(bpm_val)}' + chr(10) + f'KEY={best_key}' + chr(10)\n"
<< "    open(res_path, 'w', encoding='utf-8').write(out_txt)\n"
<< "except Exception:\n"
<< "    open(res_path, 'w', encoding='utf-8').write(traceback.format_exc())\n";
scriptFile.replaceWithText(script);
}
AudioAnalysisResult analyzeAudioWithLibrosa(const juce::File& binDir, const juce::File& audioFile,
const std::function<void(double, float)>& onTick = nullptr)
{
AudioAnalysisResult res;
if (!audioFile.existsAsFile())
return res;
auto pyExe = getAnalyzerPythonExecutable(binDir);
auto scriptFile = binDir.getChildFile("analyze_audio.py");
auto resultFile = binDir.getChildFile("analysis_result.txt");
auto stageFile = binDir.getChildFile("analysis_stage.txt");
auto targetTxtFile = binDir.getChildFile("target_audio.txt");
resultFile.deleteFile();
stageFile.deleteFile();
targetTxtFile.replaceWithText(audioFile.getFullPathName());
writeAudioAnalyzerScript(scriptFile, resultFile, stageFile);
if (!pyExe.existsAsFile())
return res;
juce::String out;
runProcessWithLiveProgress({ pyExe.getFullPathName(), scriptFile.getFullPathName() }, out, onTick, stageFile);
stageFile.deleteFile();
if (!resultFile.existsAsFile())
return res;
auto resText = resultFile.loadFileAsString();
auto lines = juce::StringArray::fromLines(resText);
for (const auto& line : lines)
{
auto trimmed = line.trim();
if (trimmed.startsWith("BPM="))
{
int val = trimmed.substring(4).getIntValue();
if (val >= 60 && val <= 230)
res.bpm = val;
}
else if (trimmed.startsWith("KEY="))
{
auto k = parseKeyToken(trimmed.substring(4));
if (k.isNotEmpty())
res.key = k;
}
}
return res;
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
struct TickHandlers
{
static void onLocalAnalysis(YouTubeZapierdalaczAudioProcessor* self, double startSec, double, float stagePct)
{
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
float p = stagePct >= 0.0f ? stagePct : std::min<float>(0.92f, static_cast(elapsed / 4.0));
int pctInt = juce::roundToInt(p * 100.0f);
self->setProgressStatus("Analiza tempa i tonacji... " + juce::String(pctInt) + "% (" + juce::String(elapsed, 1) + " s)", p);
}
static void onMeta(YouTubeZapierdalaczAudioProcessor* self, double startSec, double, float)
{
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
float p = std::min<float>(0.10f, static_cast(elapsed * 0.03));
int pctInt = juce::roundToInt(p * 100.0f);
self->setProgressStatus("Pobieranie... " + juce::String(pctInt) + "% (" + juce::String(elapsed, 1) + " s)", p);
}
static void onDownload(YouTubeZapierdalaczAudioProcessor* self, double startSec, double, float dlPct)
{
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
float p = dlPct >= 0.0f ? (0.10f + 0.65f * dlPct) : std::min<float>(0.70f, 0.10f + static_cast(elapsed * 0.06));
int pctInt = juce::roundToInt(p * 100.0f);
self->setProgressStatus("Pobieranie... " + juce::String(pctInt) + "% (" + juce::String(elapsed, 1) + " s)", p);
}
static void onAnalysis(YouTubeZapierdalaczAudioProcessor* self, double startSec, double, float stgPct)
{
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - startSec;
float p = stgPct >= 0.0f ? (0.75f + 0.25f * stgPct) : std::min<float>(0.98f, 0.76f + static_cast(elapsed * 0.02));
int pctInt = juce::roundToInt(p * 100.0f);
self->setProgressStatus("Analiza tempa i tonacji... " + juce::String(pctInt) + "% (" + juce::String(elapsed, 1) + " s)", p);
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
void YouTubeZapierdalaczAudioProcessor::setProgressStatus(const juce::String& status, float progressVal)
{
updateState(status, true, false, progressVal);
}
void YouTubeZapierdalaczAudioProcessor::updateState(const juce::String& status, bool busy, bool ready,
float progressVal,
const juce::String& bpm, const juce::String& key,
const juce::File& file)
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = status;
currentState.isBusy = busy;
currentState.isReady = ready;
currentState.progress = progressVal;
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
updateState("Wklej poprawny link https://...", false, false, 0.0f);
return;
}
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = "Pobieranie... 0% (0.0 s)";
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
void YouTubeZapierdalaczAudioProcessor::analyzeLocalFile(const juce::File& file)
{
if (!file.existsAsFile())
return;
{
const juce::ScopedLock sl(stateLock);
currentState.statusText = "Analiza tempa i tonacji... 0% (0.0 s)";
currentState.isBusy = true;
currentState.isReady = false;
currentState.progress = 0.05f;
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
const double jobStartSec = juce::Time::getMillisecondCounterHiRes() * 0.001;
auto binDir = getBinDirectory();
if (!isAnalyzerEnvReady(binDir) && !gInstallAttemptedInSession)
ensureToolsInstalled();
auto tickLocalAnalysis = std::bind(&TickHandlers::onLocalAnalysis, this, jobStartSec, std::placeholders::_1, std::placeholders::_2);
auto name = file.getFileNameWithoutExtension();
auto textBpm = extractBpmFromText(name, {});
auto textDetune = extractDetuneFromText(name, {});
tickLocalAnalysis(0.0, 0.05f);
AudioAnalysisResult dsp = analyzeAudioWithLibrosa(binDir, file, tickLocalAnalysis);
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
void YouTubeZapierdalaczAudioProcessor::ensureToolsInstalled()
{
gInstallAttemptedInSession = true;
auto binDir = getBinDirectory();
binDir.createDirectory();
auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
auto deno = findExecutableInSystemOrBin(binDir, "deno");
auto uv = findExecutableInSystemOrBin(binDir, "uv");
auto essPy = getAnalyzerPythonExecutable(binDir);
if (ytdlp.existsAsFile() && ffmpeg.existsAsFile() && deno.existsAsFile() && isAnalyzerEnvReady(binDir))
{
writeAudioAnalyzerScript(binDir.getChildFile("analyze_audio.py"),
binDir.getChildFile("analysis_result.txt"),
binDir.getChildFile("analysis_stage.txt"));
updateState("Gotowy - wklej link lub upusc plik audio", false, false, 0.0f);
return;
}
updateState("Instalacja narzedzi audio (jednorazowo)...", true, false, 0.25f);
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
if (!uv.existsAsFile())
{
auto target = binDir.getChildFile("uv.exe");
auto extractDir = binDir.getChildFile("uv_tmp");
auto url = gh + "astral-sh/uv/releases/latest/download/" + "uv-x86_64-pc-windows-msvc.zip";
downloadAndExtractZipCurlWindows(url, extractDir, installLog);
auto found = extractDir.findChildFiles(juce::File::findFiles, true, "uv.exe");
if (found.size() > 0)
found.getFirst().copyFileTo(target);
extractDir.deleteRecursively();
uv = findExecutableInSystemOrBin(binDir, "uv");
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
if (!uv.existsAsFile())
{
auto zipFile = binDir.getChildFile("uv.tar.gz");
auto arch = captureShellOutput("uname -m");
auto asset = arch.contains("arm64") ? "uv-aarch64-apple-darwin.tar.gz" : "uv-x86_64-apple-darwin.tar.gz";
auto url = gh + "astral-sh/uv/releases/latest/download/" + asset;
runProcessDirect({ "curl", "-fL", url, "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "tar", "-xzf", zipFile.getFullPathName(), "--strip-components=1", "-C", binPath }, dummyOut);
zipFile.deleteFile();
uv = findExecutableInSystemOrBin(binDir, "uv");
}
#endif
if (uv.existsAsFile() && !isAnalyzerEnvReady(binDir))
{
updateState("Instalacja silnika analizy (librosa)...", true, false, 0.65f);
auto envDir = binDir.getChildFile("essentia_env");
juce::String venvOut, pipOut;
if (!essPy.existsAsFile())
{
runProcessDirect({ uv.getFullPathName(), "venv", envDir.getFullPathName(), "--python", "3.11" }, venvOut);
installLog << "Venv out: " << venvOut << "\n\n";
}
runProcessDirect({ uv.getFullPathName(), "pip", "install", "--python", essPy.getFullPathName(), "librosa", "soundfile", "scipy" }, pipOut);
installLog << "Pip out: " << pipOut << "\n\n";
}
if (installLog.isNotEmpty())
binDir.getChildFile("install_log.txt").replaceWithText(installLog);
writeAudioAnalyzerScript(binDir.getChildFile("analyze_audio.py"),
binDir.getChildFile("analysis_result.txt"),
binDir.getChildFile("analysis_stage.txt"));
updateState("Gotowy - wklej link lub upusc plik audio", false, false, 0.0f);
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
if (!ytdlp.existsAsFile() || (!isAnalyzerEnvReady(binDir) && !gInstallAttemptedInSession))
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
auto jobId = "ytz_" + juce::String(juce::Time::currentTimeMillis());
auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(jobId);
tempDir.createDirectory();
auto tickMeta = std::bind(&TickHandlers::onMeta, this, jobStartSec, std::placeholders::_1, std::placeholders::_2);
auto tickDownload = std::bind(&TickHandlers::onDownload, this, jobStartSec, std::placeholders::_1, std::placeholders::_2);
auto tickAnalysis = std::bind(&TickHandlers::onAnalysis, this, jobStartSec, std::placeholders::_1, std::placeholders::_2);
tickMeta(0.0, 0.0f);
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
runProcessWithLiveProgress(metaArgs, metaOut, tickMeta);
juce::String titleText = titleFile.existsAsFile() ? titleFile.loadFileAsString().trim() : juce::String();
juce::String descText = descFile.existsAsFile() ? descFile.loadFileAsString().trim() : juce::String();
auto bpm = extractBpmFromText(titleText, descText);
auto detune = extractDetuneFromText(titleText, descText);
auto tempOutTemplate = tempDir.getChildFile("%(title)s.%(ext)s").getFullPathName();
juce::StringArray dlArgs;
dlArgs.add(ytdlp.getFullPathName());
dlArgs.add("--newline");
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
int exitCode = runProcessWithLiveProgress(dlArgs, dlOut, tickDownload);
auto wavFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.wav");
if (exitCode != 0 || wavFiles.isEmpty())
{
tempDir.deleteRecursively();
updateState("Blad pobierania - sprawdz link", false, false, 0.0f);
return;
}
auto tempWav = wavFiles.getFirst();
auto baseSanitizedTitle = tempWav.getFileNameWithoutExtension();
tickAnalysis(0.0, 0.0f);
AudioAnalysisResult dsp = analyzeAudioWithLibrosa(binDir, tempWav, tickAnalysis);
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
