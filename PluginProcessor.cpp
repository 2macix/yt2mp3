#include "PluginEditor.h"
#include <cmath>

namespace
{
    bool isSupportedAudioFile(const juce::String& path)
    {
        auto ext = juce::File(path).getFileExtension().toLowerCase();
        return ext == ".wav" || ext == ".mp3" || ext == ".flac" || ext == ".aiff" || ext == ".aif" || ext == ".m4a" || ext == ".ogg";
    }

    int noteNameToPitchClass(const juce::String& note)
    {
        auto n = note.trim();
        if (n == "C") return 0;
        if (n == "C#" || n == "Db") return 1;
        if (n == "D") return 2;
        if (n == "D#" || n == "Eb") return 3;
        if (n == "E") return 4;
        if (n == "F") return 5;
        if (n == "F#" || n == "Gb") return 6;
        if (n == "G") return 7;
        if (n == "G#" || n == "Ab") return 8;
        if (n == "A") return 9;
        if (n == "A#" || n == "Bb") return 10;
        if (n == "B") return 11;
        return -1;
    }

    juce::String pitchClassToNoteName(int pc)
    {
        int idx = ((pc % 12) + 12) % 12;
        switch (idx)
        {
            case 0:  return "C";
            case 1:  return "C#";
            case 2:  return "D";
            case 3:  return "Eb";
            case 4:  return "E";
            case 5:  return "F";
            case 6:  return "F#";
            case 7:  return "G";
            case 8:  return "Ab";
            case 9:  return "A";
            case 10: return "Bb";
            case 11: return "B";
            default: return "C";
        }
    }

    juce::String formatKeyForDisplay(const juce::String& rawKey)
    {
        auto k = rawKey.trim();
        if (k.isEmpty() || k == "-")
            return k;

        juce::String suffix;
        int parenIdx = k.indexOf("(");
        if (parenIdx > 0)
        {
            suffix = " " + k.substring(parenIdx).trim();
            k = k.substring(0, parenIdx).trim();
        }

        if (k == "x")
            return k + suffix;

        bool isMinor = k.endsWithChar('m');
        auto rootStr = isMinor ? k.dropLastCharacters(1) : k;
        int pc = noteNameToPitchClass(rootStr);

        if (pc < 0)
            return (isMinor ? (rootStr + " minor") : (rootStr + " major")) + suffix;

        if (isMinor)
        {
            auto relMajor = pitchClassToNoteName(pc + 3);
            return rootStr + " minor / " + relMajor + " major" + suffix;
        }
        else
        {
            auto relMinor = pitchClassToNoteName(pc + 9);
            return relMinor + " minor / " + rootStr + " major" + suffix;
        }
    }
}

ZaqrwiaczYtScAudioProcessorEditor::ZaqrwiaczYtScAudioProcessorEditor(ZaqrwiaczYtScAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    setSize(480, 340);

    urlInput.setMultiLine(false);
    urlInput.setReturnKeyStartsNewLine(false);
    urlInput.setScrollbarsShown(false);
    urlInput.setCaretVisible(true);
    urlInput.setPopupMenuEnabled(true);
    urlInput.setTextToShowWhenEmpty("Wklej link z YouTube lub SoundCloud (https://...)", juce::Colour(0xff6b7280));
    urlInput.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff161822));
    urlInput.setColour(juce::TextEditor::textColourId, juce::Colours::white);
    urlInput.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff2a2e3f));
    urlInput.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff7c5cff));
    urlInput.setFont(juce::Font(juce::FontOptions(14.0f)));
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
    downloadButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff9ca3af));
    downloadButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    downloadButton.onClick = [this] { triggerDownload(); };
    addAndMakeVisible(downloadButton);

    auto clip = juce::SystemClipboard::getTextFromClipboard().trim();
    if (clip.startsWithIgnoreCase("http://") || clip.startsWithIgnoreCase("https://"))
        urlInput.setText(clip, false);

    cachedState = audioProcessor.getStateSnapshot();
    startTimer(35);
}

ZaqrwiaczYtScAudioProcessorEditor::~ZaqrwiaczYtScAudioProcessorEditor()
{
    stopTimer();
}

void ZaqrwiaczYtScAudioProcessorEditor::triggerDownload()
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

    displayedProgress = 0.0f;
    audioProcessor.startDownload(url);
}

void ZaqrwiaczYtScAudioProcessorEditor::timerCallback()
{
    cachedState = audioProcessor.getStateSnapshot();

    downloadButton.setEnabled(!cachedState.isBusy);
    downloadButton.setButtonText(cachedState.isBusy ? "PRACUJE..." : "POBIERZ");
    downloadButton.setColour(juce::TextButton::buttonColourId,
                             cachedState.isBusy ? juce::Colour(0xff2a2e3f) : juce::Colour(0xff7c5cff));
    downloadButton.setMouseCursor(cachedState.isBusy ? juce::MouseCursor::NormalCursor
                                                     : juce::MouseCursor::PointingHandCursor);

    if (cachedState.isBusy)
    {
        if (cachedState.progress < displayedProgress)
            displayedProgress = cachedState.progress;
        else
            displayedProgress += (cachedState.progress - displayedProgress) * 0.22f;
    }
    else
    {
        displayedProgress = cachedState.isReady ? 1.0f : 0.0f;
    }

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

void ZaqrwiaczYtScAudioProcessorEditor::paint(juce::Graphics& g)
{
    juce::ColourGradient bgGrad(juce::Colour(0xff12131c), 0.0f, 0.0f,
                                juce::Colour(0xff0b0c12), 0.0f, (float) getHeight(), false);
    g.setGradientFill(bgGrad);
    g.fillAll();

    g.setColour(juce::Colour(0xff7c5cff));
    g.fillRect(0, 0, getWidth(), 3);

    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
    g.drawText("ZAQRWIACZ YT/SC", 20, 14, 340, 24, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff8b92a8));
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    g.drawText("YouTube / SoundCloud -> WAV", 20, 38, 300, 16, juce::Justification::centredLeft);

    g.setColour(cachedState.isBusy ? juce::Colour(0xfff59e0b)
                                   : (cachedState.isReady ? juce::Colour(0xff10b981) : juce::Colour(0xff4b5563)));
    g.fillEllipse((float) (getWidth() - 32), 22.0f, 10.0f, 10.0f);

    auto metaCard = juce::Rectangle<float>(20.0f, 118.0f, (float) (getWidth() - 40), 74.0f);
    g.setColour(juce::Colour(0xff161822));
    g.fillRoundedRectangle(metaCard, 10.0f);
    g.setColour(juce::Colour(0xff262a3a));
    g.drawRoundedRectangle(metaCard, 10.0f, 1.0f);

    float splitX = 185.0f;
    g.setColour(juce::Colour(0xff262a3a));
    g.drawLine(splitX, 130.0f, splitX, 180.0f, 1.0f);

    g.setColour(juce::Colour(0xff8b92a8));
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    g.drawText("TEMPO", 36, 126, 135, 16, juce::Justification::centredLeft);
    g.drawText("TONACJA", (int) splitX + 16, 126, 240, 16, juce::Justification::centredLeft);

    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions(17.5f, juce::Font::bold)));
    g.drawText(cachedState.bpmText, 36, 148, 138, 28, juce::Justification::centredLeft);

    auto keyDisplay = formatKeyForDisplay(cachedState.keyText);
    g.setFont(juce::Font(juce::FontOptions(keyDisplay.length() > 18 ? 14.5f : 16.5f, juce::Font::bold)));
    g.drawText(keyDisplay, (int) splitX + 16, 148, getWidth() - (int) splitX - 42, 28, juce::Justification::centredLeft, true);

    auto dropRect = dragAreaBounds.toFloat();
    float pulse = 0.5f + 0.5f * std::sin(pulsePhase);

    if (isFileDraggedOver)
    {
        g.setColour(juce::Colour(0xff7c5cff).withAlpha(0.24f));
        g.fillRoundedRectangle(dropRect, 10.0f);
        g.setColour(juce::Colour(0xff9d84ff));
        g.drawRoundedRectangle(dropRect, 10.0f, 2.0f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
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
        g.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
        g.drawText(cachedState.readyFile.getFileName(),
dragAreaBounds.reduced(14, 0).withTrimmedBottom(20),
juce::Justification::centred, true);
g.setColour(juce::Colour(0xff6ee7b7));
g.setFont(juce::Font(juce::FontOptions(11.5f)));
g.drawText("Zlap i przeciagnij do DAW (lub upusc inny plik audio)",
dragAreaBounds.reduced(14, 0).withTrimmedTop(24),
juce::Justification::centred);
}
else if (cachedState.isBusy)
{
g.setColour(juce::Colour(0xff161822));
g.fillRoundedRectangle(dropRect, 10.0f);
g.setColour(juce::Colour(0xff2a2e3f));
g.drawRoundedRectangle(dropRect, 10.0f, 1.0f);
g.setColour(juce::Colours::white);
g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
g.drawText(cachedState.statusText,
dragAreaBounds.reduced(16, 0).withTrimmedBottom(22),
juce::Justification::centred, true);
auto barBg = dropRect.reduced(22.0f, 0.0f).removeFromBottom(24.0f).withHeight(8.0f);
g.setColour(juce::Colour(0xff262a3a));
g.fillRoundedRectangle(barBg, 4.0f);
float clamped = juce::jlimit(0.02f, 1.0f, displayedProgress);
auto barFill = barBg.withWidth(barBg.getWidth() * clamped);
juce::ColourGradient barGrad(juce::Colour(0xff7c5cff), barFill.getX(), barFill.getY(),
juce::Colour(0xff10b981), barFill.getRight(), barFill.getY(), false);
g.setGradientFill(barGrad);
g.fillRoundedRectangle(barFill, 4.0f);
}
else
{
g.setColour(juce::Colour(0xff161822));
g.fillRoundedRectangle(dropRect, 10.0f);
g.setColour(juce::Colour(0xff262a3a));
g.drawRoundedRectangle(dropRect, 10.0f, 1.0f);
g.setColour(juce::Colour(0xff9ca3af));
g.setFont(juce::Font(juce::FontOptions(13.0f)));
g.drawText(cachedState.statusText, dragAreaBounds.reduced(12, 0), juce::Justification::centred);
}
g.setColour(juce::Colour(0xff4b5563));
g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
g.drawText(juce::String::fromUTF8("FFsociety\xC2\xAE"), 20, getHeight() - 22, getWidth() - 40, 16, juce::Justification::centredRight);
}
void ZaqrwiaczYtScAudioProcessorEditor::resized()
{
urlInput.setBounds(20, 66, getWidth() - 138, 38);
downloadButton.setBounds(getWidth() - 108, 66, 88, 38);
dragAreaBounds = juce::Rectangle(20, 206, getWidth() - 40, 74);
}
void ZaqrwiaczYtScAudioProcessorEditor::mouseDown(const juce::MouseEvent&)
{
dragStartedInGesture = false;
}
void ZaqrwiaczYtScAudioProcessorEditor::mouseDrag(const juce::MouseEvent& event)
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
juce::DragAndDropContainer::performExternalDragDropOfFiles(files, false);
}
}
void ZaqrwiaczYtScAudioProcessorEditor::mouseUp(const juce::MouseEvent&)
{
dragStartedInGesture = false;
}
void ZaqrwiaczYtScAudioProcessorEditor::mouseMove(const juce::MouseEvent& event)
{
bool over = cachedState.isReady && cachedState.readyFile.existsAsFile() && dragAreaBounds.contains(event.getPosition());
if (over != isHoveringDragZone)
{
isHoveringDragZone = over;
setMouseCursor(over ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
repaint();
}
}
void ZaqrwiaczYtScAudioProcessorEditor::mouseExit(const juce::MouseEvent&)
{
dragStartedInGesture = false;
if (isHoveringDragZone)
{
isHoveringDragZone = false;
setMouseCursor(juce::MouseCursor::NormalCursor);
repaint();
}
}
bool ZaqrwiaczYtScAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
for (const auto& f : files)
if (isSupportedAudioFile(f))
return true;
return false;
}
void ZaqrwiaczYtScAudioProcessorEditor::fileDragEnter(const juce::StringArray&, int, int)
{
isFileDraggedOver = true;
repaint();
}
void ZaqrwiaczYtScAudioProcessorEditor::fileDragExit(const juce::StringArray&)
{
isFileDraggedOver = false;
repaint();
}
void ZaqrwiaczYtScAudioProcessorEditor::filesDropped(const juce::StringArray& files, int, int)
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

### 2. Podmień `PluginProcessor.cpp` (poprawiony 512-bajtowy bufor dla paska postępu + znak widmowy `19.8/20.3/20.8 kHz`)

```cpp
#if defined(_WIN32) || defined(_WIN64)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shlobj.h>
#endif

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

    void injectSpectralWatermark(const juce::File& wavFile)
    {
        if (!wavFile.existsAsFile())
            return;

        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();

        std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(wavFile));
        if (reader == nullptr || reader->sampleRate < 44100.0 || reader->lengthInSamples <= 0)
            return;

        const double sr = reader->sampleRate;
        const int numCh = (int) reader->numChannels;
        const int totalSamples = (int) reader->lengthInSamples;

        const int firstGroupStart = (int) (sr * 1.0);
        const int groupInterval   = (int) (sr * 10.0);
        const int pulseLen        = (int) (sr * 0.50);
        const int pulseStep       = (int) (sr * 1.00);
        const int fadeLen         = (int) (sr * 0.025);

        if (totalSamples < firstGroupStart + pulseLen)
            return;

        juce::AudioBuffer<float> buffer(numCh, totalSamples);
        if (!reader->read(&buffer, 0, totalSamples, 0, true, true))
            return;

        reader.reset();

        const double f1 = 19800.0;
        const double f2 = 20300.0;
        const double f3 = 20800.0;
        const float amp = 0.0004f;
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;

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
                    double sig = std::sin(twoPi * f1 * t)
                               + std::sin(twoPi * f2 * t)
                               + std::sin(twoPi * f3 * t);

                    float sampleVal = (float) sig * amp * env;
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
        std::unique_ptr<juce::FileOutputStream> outStream(tmpOut.createOutputStream());
        if (outStream != nullptr)
        {
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFormat.createWriterFor(outStream.get(), sr, (unsigned int) numCh, 16, {}, 0));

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

    int estimateBpmNativeCpp(const std::vector<float>& monoSamples, double sampleRate)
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
        std::vector<float> fftBuf(1024, 0.0f);
        std::vector<float> prevMag(257, 0.0f);
        std::vector<double> onsetEnv(numFrames, 0.0);

        const size_t binLowMin = (size_t) juce::jmax(1, (int) std::floor(40.0 * (double) win / sampleRate));
        const size_t binLowMax = (size_t) juce::jmin(256, (int) std::ceil(250.0 * (double) win / sampleRate));
        const size_t binHiMin  = (size_t) juce::jmax(1, (int) std::floor(800.0 * (double) win / sampleRate));
        const size_t binHiMax  = (size_t) juce::jmin(256, (int) std::ceil(4500.0 * (double) win / sampleRate));

        for (size_t f = 0; f < numFrames; ++f)
        {
            const size_t offset = f * hop;
            std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);

            for (size_t n = 0; n < win; ++n)
            {
                float w = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * (float) n / (float) (win - 1)));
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
const double twoPi = 2.0 * juce::MathConstants::pi;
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
std::unique_ptrjuce::AudioFormatReader reader(formatManager.createReaderFor(audioFile));
if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
return res;
const double sr = reader->sampleRate;
const int numCh = (int) reader->numChannels;
const juce::int64 maxSamples = (juce::int64) (sr * 120.0);
const juce::int64 totalSamples = reader->lengthInSamples;
const juce::int64 samplesToRead = totalSamples < maxSamples ? totalSamples : maxSamples;
const juce::int64 startSample = totalSamples > samplesToRead ? (totalSamples - samplesToRead) / 5 : 0;
juce::AudioBuffer buffer(numCh, (int) samplesToRead);
if (!reader->read(&buffer, 0, (int) samplesToRead, startSample, true, true))
return res;
std::vector mono((size_t) samplesToRead, 0.0f);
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
const std::function<void(double, float)>& onTick)
{
juce::ChildProcess proc;
if (!proc.start(args, 0))
return -1;
const double startSec = juce::Time::getMillisecondCounterHiRes() * 0.001;
float lastPct = -1.0f;
juce::String lineBuffer;
juce::HeapBlock buf(512);
while (proc.isRunning())
{
int bytesRead = proc.readProcessOutput(buf.getData(), 511);
if (bytesRead > 0)
{
buf[bytesRead] = '\0';
juce::String chunk = juce::String::fromUTF8(buf.getData(), bytesRead);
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
if (localFile.existsAsFile())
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
if (localFile.existsAsFile())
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
#endif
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
auto url = gh + "yt-dlp/yt-dlp/releases/latest/download/" + "yt-dlp.exe";
downloadFileCurlWindows(url, target, installLog);
}
updateState("Instalacja narzedzi pobierania (FFmpeg)...", true, false, 0.45f);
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
updateState("Instalacja narzedzi pobierania (Deno)...", true, false, 0.80f);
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
updateState("Instalacja narzedzi pobierania (FFmpeg)...", true, false, 0.45f);
if (!ffmpeg.existsAsFile())
{
auto target = binDir.getChildFile("ffmpeg");
auto zipFile = binDir.getChildFile("ffmpeg.zip");
runProcessDirect({ "curl", "-fL", "evermeet.cx", "-o", zipFile.getFullPathName() }, dummyOut);
runProcessDirect({ "unzip", "-o", zipFile.getFullPathName(), "-d", binPath }, dummyOut);
runProcessDirect({ "chmod", "+x", target.getFullPathName() }, dummyOut);
zipFile.deleteFile();
}
updateState("Instalacja narzedzi pobierania (Deno)...", true, false, 0.80f);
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
if (!ytdlp.existsAsFile() && !gInstallAttemptedInSession)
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
setStatusAndProgress("Pobieranie informacji... (5%)", 0.05f);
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
float p = juce::jmin(0.10f, 0.05f + (float) elapsed * 0.01f);
setStatusAndProgress("Pobieranie informacji... (" + juce::String(elapsed, 1) + " s)", p);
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
int exitCode = runProcessWithProgress(dlArgs, dlOut, [this](double elapsed, float pct)
{
if (pct >= 0.0f)
{
float mapped = 0.10f + (pct / 100.0f) * 0.78f;
if (pct >= 99.9f)
setStatusAndProgress("Konwersja do WAV... 90%", 0.90f);
else
setStatusAndProgress("Pobieranie... " + juce::String(juce::roundToInt(pct)) + "%", mapped);
}
else
{
float fallbackProg = juce::jmin(0.45f, 0.10f + (float) elapsed * 0.03f);
setStatusAndProgress("Pobieranie... (" + juce::String(elapsed, 1) + " s)", fallbackProg);
}
});
auto wavFiles = tempDir.findChildFiles(juce::File::findFiles, false, "*.wav");
if (exitCode != 0 || wavFiles.isEmpty())
{
tempDir.deleteRecursively();
updateState("Blad pobierania - sprawdz link", false, false, 0.0f);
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
