#include "PluginEditor.h"
#include <cmath>

namespace
{
    bool isSupportedAudioFile(const juce::String& path)
    {
        auto ext = juce::File(path).getFileExtension().toLowerCase();
        return ext == ".wav" || ext == ".mp3" || ext == ".flac" || ext == ".aiff" || ext == ".aif" || ext == ".m4a" || ext == ".ogg";
    }
}

YouTubeZapierdalaczAudioProcessorEditor::YouTubeZapierdalaczAudioProcessorEditor(YouTubeZapierdalaczAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    setSize(480, 340);

    urlInput.setMultiLine(false);
    urlInput.setReturnKeyStartsNewLine(false);
    urlInput.setScrollbarsShown(false);
    urlInput.setCaretVisible(true);
    urlInput.setPopupMenuEnabled(true);
    urlInput.setTextToShowWhenEmpty("Wklej link z YouTube (https://...)", juce::Colour(0xff6b7280));
    urlInput.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff161822));
    urlInput.setColour(juce::TextEditor::textColourId, juce::Colours::white);
    urlInput.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff2a2e3f));
    urlInput.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff7c5cff));
    urlInput.setFont(juce::Font(14.5f));
    urlInput.setBorder(juce::BorderSize<int>(8, 12, 8, 12));
    urlInput.onReturnKey = [this] { triggerDownload(); };
    urlInput.onTextChange = [this]
    {
        auto txt = urlInput.getText().trim();
        if (!cachedState.isBusy && (txt.startsWithIgnoreCase("http://") || txt.startsWithIgnoreCase("https://")))
            triggerDownload();
    };
    addAndMakeVisible(urlInput);

    downloadButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7c5cff));
    downloadButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff6544eb));
    downloadButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    downloadButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    downloadButton.onClick = [this] { triggerDownload(); };
    addAndMakeVisible(downloadButton);

    auto clip = juce::SystemClipboard::getTextFromClipboard().trim();
    if (clip.startsWithIgnoreCase("http://") || clip.startsWithIgnoreCase("https://"))
        urlInput.setText(clip, false);

    cachedState = audioProcessor.getStateSnapshot();
    startTimer(35);
}

YouTubeZapierdalaczAudioProcessorEditor::~YouTubeZapierdalaczAudioProcessorEditor()
{
    stopTimer();
}

void YouTubeZapierdalaczAudioProcessorEditor::triggerDownload()
{
    if (cachedState.isBusy)
        return;

    auto url = urlInput.getText().trim();
    if (url.isEmpty())
    {
        auto clip = juce::SystemClipboard::getTextFromClipboard().trim();
        if (clip.startsWithIgnoreCase("http://") || clip.startsWithIgnoreCase("https://"))
        {
            url = clip;
            urlInput.setText(url, false);
        }
    }

    audioProcessor.startDownload(url);
}

void YouTubeZapierdalaczAudioProcessorEditor::timerCallback()
{
    cachedState = audioProcessor.getStateSnapshot();
    downloadButton.setEnabled(!cachedState.isBusy);

    if (cachedState.isReady)
    {
        pulsePhase += 0.14f;
        if (pulsePhase > juce::MathConstants<float>::twoPi)
            pulsePhase -= juce::MathConstants<float>::twoPi;
    }
    else
    {
        pulsePhase = 0.0f;
    }

    repaint();
}

void YouTubeZapierdalaczAudioProcessorEditor::paint(juce::Graphics& g)
{
    juce::ColourGradient bgGrad(juce::Colour(0xff12131c), 0.0f, 0.0f,
                                juce::Colour(0xff0b0c12), 0.0f, static_cast<float>(getHeight()), false);
    g.setGradientFill(bgGrad);
    g.fillAll();

    g.setColour(juce::Colour(0xff7c5cff));
    g.fillRect(0, 0, getWidth(), 3);

    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(18.0f, juce::Font::bold));
    g.drawText("YOUTUBE ZAPIERDALACZ", 20, 14, 340, 24, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff8b92a8));
    g.setFont(juce::Font(11.5f));
    g.drawText("24-bit / 48 kHz WAV", 20, 38, 300, 16, juce::Justification::centredLeft);

    g.setColour(cachedState.isBusy ? juce::Colour(0xfff59e0b)
                                   : (cachedState.isReady ? juce::Colour(0xff10b981) : juce::Colour(0xff4b5563)));
    g.fillEllipse(static_cast<float>(getWidth() - 32), 22.0f, 10.0f, 10.0f);

    auto metaCard = juce::Rectangle<float>(20.0f, 118.0f, static_cast<float>(getWidth() - 40), 74.0f);
    g.setColour(juce::Colour(0xff161822));
    g.fillRoundedRectangle(metaCard, 10.0f);
    g.setColour(juce::Colour(0xff262a3a));
    g.drawRoundedRectangle(metaCard, 10.0f, 1.0f);

    g.setColour(juce::Colour(0xff262a3a));
    g.drawLine(static_cast<float>(getWidth()) * 0.5f, 130.0f,
               static_cast<float>(getWidth()) * 0.5f, 180.0f, 1.0f);

    g.setColour(juce::Colour(0xff8b92a8));
    g.setFont(juce::Font(11.0f, juce::Font::bold));
    g.drawText("TEMPO", 36, 126, 180, 16, juce::Justification::centredLeft);
    g.drawText("TONACJA", getWidth() / 2 + 18, 126, 180, 16, juce::Justification::centredLeft);

    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(18.0f, juce::Font::bold));
    g.drawText(cachedState.bpmText, 36, 148, 190, 28, juce::Justification::centredLeft);
    g.drawText(cachedState.keyText, getWidth() / 2 + 18, 148, 190, 28, juce::Justification::centredLeft);

    auto dropRect = dragAreaBounds.toFloat();
    float pulse = 0.5f + 0.5f * std::sin(pulsePhase);

    if (isFileDraggedOver)
    {
        g.setColour(juce::Colour(0xff7c5cff).withAlpha(0.24f));
        g.fillRoundedRectangle(dropRect, 10.0f);
        g.setColour(juce::Colour(0xff9d84ff));
        g.drawRoundedRectangle(dropRect, 10.0f, 2.0f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(14.0f, juce::Font::bold));
        g.drawText("Upusc plik audio aby sprawdzic Tempo i Tonacje", dragAreaBounds, juce::Justification::centred);
    }
    else if (cachedState.isReady && cachedState.readyFile.existsAsFile())
    {
        float bgAlpha = 0.14f + 0.16f * pulse + (isHoveringDragZone ? 0.08f : 0.0f);
        float borderAlpha = 0.45f + 0.55f * pulse;

        g.setColour(juce::Colour(0xff10b981).withAlpha(bgAlpha));
        g.fillRoundedRectangle(dropRect, 10.0f);

        g.setColour(juce::Colour(0xff10b981).withAlpha(borderAlpha));
        g.drawRoundedRectangle(dropRect, 10.0f, isHoveringDragZone ? 2.4f : (1.4f + 1.0f * pulse));

        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(13.5f, juce::Font::bold));
        g.drawText(cachedState.readyFile.getFileName(),
                   dragAreaBounds.reduced(14, 0).withTrimmedBottom(20),
                   juce::Justification::centred, true);

        g.setColour(juce::Colour(0xff6ee7b7));
        g.setFont(juce::Font(11.5f));
        g.drawText("Zlap i przeciagnij do DAW (lub upusc inny plik audio)",
                   dragAreaBounds.reduced(14, 0).withTrimmedTop(24),
                   juce::Justification::centred);
    }
    else
    {
        g.setColour(juce::Colour(0xff161822));
        g.fillRoundedRectangle(dropRect, 10.0f);
        g.setColour(juce::Colour(0xff262a3a));
        g.drawRoundedRectangle(dropRect, 10.0f, 1.0f);

        g.setColour(juce::Colour(0xff9ca3af));
        g.setFont(juce::Font(13.0f));
        g.drawText(cachedState.statusText, dragAreaBounds.reduced(12, 0), juce::Justification::centred);
    }

    g.setColour(juce::Colour(0xff4b5563));
    g.setFont(juce::Font(10.5f, juce::Font::bold));
    g.drawText(juce::String::fromUTF8("FFsociety\xC2\xAE"), 20, getHeight() - 22, getWidth() - 40, 16, juce::Justification::centredRight);
}

void YouTubeZapierdalaczAudioProcessorEditor::resized()
{
    urlInput.setBounds(20, 66, getWidth() - 138, 38);
    downloadButton.setBounds(getWidth() - 108, 66, 88, 38);
    dragAreaBounds = juce::Rectangle<int>(20, 206, getWidth() - 40, 74);
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseDown(const juce::MouseEvent&)
{
    dragStartedInGesture = false;
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseDrag(const juce::MouseEvent& event)
{
    if (dragStartedInGesture)
        return;

    if (cachedState.isReady && cachedState.readyFile.existsAsFile()
        && dragAreaBounds.contains(event.getMouseDownPosition())
        && event.getDistanceFromDragStart() > 4)
    {
        dragStartedInGesture = true;
        juce::StringArray files;
        files.add(cachedState.readyFile.getFullPathName());
        performExternalDragDropOfFiles(files, false);
    }
}

void YouTubeZapierdalaczAudioProcessor::mouseUp(const juce::MouseEvent&)
{
    dragStartedInGesture = false;
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseMove(const juce::MouseEvent& event)
{
    bool over = cachedState.isReady && cachedState.readyFile.existsAsFile() && dragAreaBounds.contains(event.getPosition());
    if (over != isHoveringDragZone)
    {
        isHoveringDragZone = over;
        setMouseCursor(over ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseExit(const juce::MouseEvent&)
{
    dragStartedInGesture = false;
    if (isHoveringDragZone)
    {
        isHoveringDragZone = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

bool YouTubeZapierdalaczAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSupportedAudioFile(f))
            return true;

    return false;
}

void YouTubeZapierdalaczAudioProcessorEditor::fileDragEnter(const juce::StringArray&, int, int)
{
    isFileDraggedOver = true;
    repaint();
}

void YouTubeZapierdalaczAudioProcessorEditor::fileDragExit(const juce::StringArray&)
{
    isFileDraggedOver = false;
    repaint();
}

void YouTubeZapierdalaczAudioProcessorEditor::filesDropped(const juce::StringArray& files, int, int)
{
isFileDraggedOver = false;
repaint();
for (const auto& f : files)
{
if (isSupportedAudioFile(f))
{
audioProcessor.analyzeLocalFile(juce::File(f));
break;
}
}
}

---

### 2. `PluginProcessor.cpp` (`librosa` + `soundfile` + HPSS + samo-naprawa `essentia_env`)
```cpp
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
#include <vector>

namespace
{
    struct AudioAnalysisResult
    {
        int bpm { 0 };
        juce::String key;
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

    int runProcessWithLiveTimer(const juce::StringArray& args, juce::String& outputOut,
                                std::function<void(double)> onTick)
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
return runProcessDirect({ pyExe.getFullPathName(), "-c", "import librosa, soundfile" }, out) == 0;
}
void writeAudioAnalyzerScript(const juce::File& scriptFile)
{
juce::String script;
script << "import sys, numpy as np, soundfile as sf, librosa\n"
<< "path = sys.argv.pop()\n"
<< "y, sr = sf.read(path, always_2d=True)\n"
<< "y = np.mean(y, axis=1, dtype=np.float32)\n"
<< "if sr != 22050:\n"
<< "    y = librosa.resample(y, orig_sr=sr, target_sr=22050)\n"
<< "    sr = 22050\n"
<< "onset_env = librosa.onset.onset_strength(y=y, sr=sr)\n"
<< "tempo = librosa.feature.tempo(onset_envelope=onset_env, sr=sr)\n"
<< "bpm_val = float(np.asarray(tempo).item(0))\n"
<< "while bpm_val > 0 and bpm_val < 100.0:\n"
<< "    bpm_val *= 2.0\n"
<< "while bpm_val > 220.0:\n"
<< "    bpm_val *= 0.5\n"
<< "y_harm = librosa.effects.harmonic(y, margin=3.0)\n"
<< "tuning = librosa.estimate_tuning(y=y_harm, sr=sr)\n"
<< "chroma = librosa.feature.chroma_cqt(y=y_harm, sr=sr, tuning=tuning, bins_per_octave=36)\n"
<< "chroma_mean = np.mean(chroma, axis=1)\n"
<< "maj = np.array((6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88))\n"
<< "min_p = np.array((6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17))\n"
<< "notes = ('C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B')\n"
<< "best_corr, best_key = -9.0, ''\n"
<< "for i, note in enumerate(notes):\n"
<< "    c_maj = float(np.corrcoef(chroma_mean, np.roll(maj, i)).item(1))\n"
<< "    if c_maj > best_corr:\n"
<< "        best_corr, best_key = c_maj, note\n"
<< "    c_min = float(np.corrcoef(chroma_mean, np.roll(min_p, i)).item(1))\n"
<< "    if c_min > best_corr:\n"
<< "        best_corr, best_key = c_min, note + 'm'\n"
<< "print(f'BPM={round(bpm_val)}')\n"
<< "print(f'KEY={best_key}')\n";
scriptFile.replaceWithText(script);
}
AudioAnalysisResult analyzeAudioWithLibrosa(const juce::File& binDir, const juce::File& audioFile)
{
AudioAnalysisResult res;
if (!audioFile.existsAsFile())
return res;
auto pyExe = getAnalyzerPythonExecutable(binDir);
auto scriptFile = binDir.getChildFile("analyze_audio.py");
writeAudioAnalyzerScript(scriptFile);
if (!pyExe.existsAsFile())
return res;
juce::String out;
int code = runProcessDirect({ pyExe.getFullPathName(), scriptFile.getFullPathName(), audioFile.getFullPathName() }, out);
if (code != 0 || out.isEmpty())
return res;
auto lines = juce::StringArray::fromLines(out);
for (const auto& line : lines)
{
auto trimmed = line.trim();
if (trimmed.startsWith("BPM="))
{
int val = trimmed.substring(4).getIntValue();
if (val >= 60 && val <= 240)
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
L"Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders",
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
auto binDir = getBinDirectory();
if (!isAnalyzerEnvReady(binDir))
ensureToolsInstalled();
auto name = file.getFileNameWithoutExtension();
auto textBpm = extractBpmFromText(name, {});
auto textKey = extractKeyFromText(name, {});
auto textDetune = extractDetuneFromText(name, {});
AudioAnalysisResult dsp;
if (textBpm.isEmpty() || textKey.isEmpty())
dsp = analyzeAudioWithLibrosa(binDir, file);
juce::String bpmDisplay = "-";
if (textBpm.isNotEmpty())
bpmDisplay = textBpm + " BPM";
else if (dsp.bpm > 0)
bpmDisplay = juce::String(dsp.bpm) + " BPM";
juce::String keyDisplay = "-";
if (textKey.isNotEmpty())
keyDisplay = textDetune.isNotEmpty() ? (textKey + " (" + textDetune + ")") : textKey;
else if (dsp.key.isNotEmpty())
keyDisplay = textDetune.isNotEmpty() ? (dsp.key + " (" + textDetune + ")") : dsp.key;
else if (textDetune.isNotEmpty())
keyDisplay = "x (" + textDetune + ")";
updateState("Gotowe! Przeciagnij plik ponizej do DAW", false, true, bpmDisplay, keyDisplay, file);
}
void YouTubeZapierdalaczAudioProcessor::ensureToolsInstalled()
{
auto binDir = getBinDirectory();
binDir.createDirectory();
auto ytdlp = findExecutableInSystemOrBin(binDir, "yt-dlp");
auto ffmpeg = findExecutableInSystemOrBin(binDir, "ffmpeg");
auto deno = findExecutableInSystemOrBin(binDir, "deno");
auto uv = findExecutableInSystemOrBin(binDir, "uv");
auto essPy = getAnalyzerPythonExecutable(binDir);
if (ytdlp.existsAsFile() && ffmpeg.existsAsFile() && deno.existsAsFile() && isAnalyzerEnvReady(binDir))
{
writeAudioAnalyzerScript(binDir.getChildFile("analyze_audio.py"));
updateState("Gotowy - wklej link lub upusc plik audio", false, false);
return;
}
updateState("Instalacja narzedzi audio (jednorazowo)...", true, false);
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
if (!uv.existsAsFile())
{
auto zipFile = binDir.getChildFile("uv.zip");
auto url = juce::String("https://") + "github.com";
runProcessDirect({ "curl.exe", "-fL", url, "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "tar", "-xf", zipFile.getFullPathName(), "-C", binPath }, dummyOut);
zipFile.deleteFile();
uv = findExecutableInSystemOrBin(binDir, "uv");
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
if (!uv.existsAsFile())
{
auto zipFile = binDir.getChildFile("uv.tar.gz");
auto arch = captureShellOutput("uname -m");
auto asset = arch.contains("arm64") ? "uv-aarch64-apple-darwin.tar.gz" : "uv-x86_64-apple-darwin.tar.gz";
auto url = juce::String("https://") + "github.com" + asset;
runProcessDirect({ "curl", "-fL", url, "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "tar", "-xzf", zipFile.getFullPathName(), "--strip-components=1", "-C", binPath }, dummyOut);
zipFile.deleteFile();
uv = findExecutableInSystemOrBin(binDir, "uv");
}
#endif
if (uv.existsAsFile() && !isAnalyzerEnvReady(binDir))
{
updateState("Instalacja silnika analizy (librosa)...", true, false);
auto envDir = binDir.getChildFile("essentia_env");
if (!essPy.existsAsFile())
runProcessDirect({ uv.getFullPathName(), "venv", envDir.getFullPathName(), "--python", "3.11" }, dummyOut);
runProcessDirect({ uv.getFullPathName(), "pip", "install", "--python", essPy.getFullPathName(), "librosa", "soundfile" }, dummyOut);
}
writeAudioAnalyzerScript(binDir.getChildFile("analyze_audio.py"));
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
if (!ytdlp.existsAsFile() || !isAnalyzerEnvReady(binDir))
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
auto updateTimerStatus = [&](const juce::String& prefix)
{
double elapsed = (juce::Time::getMillisecondCounterHiRes() * 0.001) - jobStartSec;
updateState(prefix + " (" + juce::String(elapsed, 1) + " s)", true, false);
};
updateTimerStatus("Pobieranie...");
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
runProcessWithLiveTimer(metaArgs, metaOut, & { updateTimerStatus("Pobieranie..."); });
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
int exitCode = runProcessWithLiveTimer(dlArgs, dlOut, & { updateTimerStatus("Pobieranie..."); });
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
updateTimerStatus("Analiza tempa i tonacji...");
dsp = analyzeAudioWithLibrosa(binDir, tempWav);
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
bpmDisplay = juce::String(dsp.bpm) + " BPM";
metaParts.add(bpmDisplay);
}
juce::String keyDisplay = "-";
if (key.isNotEmpty())
{
keyDisplay = detune.isNotEmpty() ? (key + " (" + detune + ")") : key;
metaParts.add(keyDisplay);
}
else if (dsp.key.isNotEmpty())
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
