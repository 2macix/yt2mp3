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

bool UrlTextEditor::keyPressed(const juce::KeyPress& key)
{
    if (key.getModifiers().isCommandDown())
    {
        if (key.isKeyCode(juce::KeyPress::backspaceKey))
        {
            moveCaretToStartOfLine(true);
            insertTextAtCaret({});
            return true;
        }

        auto ch = juce::CharacterFunctions::toLowerCase((juce::juce_wchar) key.getKeyCode());
        if (ch == 'v')
        {
            if (onBeforePaste)
                onBeforePaste();
            paste();
            return true;
        }
        if (ch == 'c')
        {
            copy();
            return true;
        }
        if (ch == 'x')
        {
            cut();
            return true;
        }
        if (ch == 'a')
        {
            selectAll();
            return true;
        }
    }
    return juce::TextEditor::keyPressed(key);
}

void UrlTextEditor::performPopupMenuAction(int menuItemID)
{
    if (menuItemID == juce::StandardApplicationCommandIDs::paste && onBeforePaste)
        onBeforePaste();

    juce::TextEditor::performPopupMenuAction(menuItemID);
}

void UrlTextEditor::mouseDown(const juce::MouseEvent& event)
{
    if (auto* peer = getPeer())
        peer->grabFocus();
    grabKeyboardFocus();
    juce::TextEditor::mouseDown(event);
}

void UrlTextEditor::mouseEnter(const juce::MouseEvent& event)
{
    if (auto* peer = getPeer())
        peer->grabFocus();
    grabKeyboardFocus();
    juce::TextEditor::mouseEnter(event);
}

ZaqrwiaczYtScAudioProcessorEditor::ZaqrwiaczYtScAudioProcessorEditor(ZaqrwiaczYtScAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    setSize(480, 340);
    setWantsKeyboardFocus(true);

    urlInput.setMultiLine(false);
    urlInput.setReturnKeyStartsNewLine(false);
    urlInput.setScrollbarsShown(false);
    urlInput.setCaretVisible(true);
    urlInput.setPopupMenuEnabled(true);
    urlInput.setWantsKeyboardFocus(true);
    urlInput.setTextToShowWhenEmpty("Wklej link z YouTube lub SoundCloud (https://...)", juce::Colour(0xff6b7280));
    urlInput.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff161822));
    urlInput.setColour(juce::TextEditor::textColourId, juce::Colours::white);
    urlInput.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff2a2e3f));
    urlInput.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff7c5cff));
    urlInput.setFont(juce::Font(juce::FontOptions(14.0f)));
    urlInput.setBorder(juce::BorderSize(8, 12, 8, 12));
    urlInput.onBeforePaste = [this] { justPasted = true; };
    urlInput.onReturnKey = [this] { triggerDownload(); };
    urlInput.onTextChange = [this]
    {
        auto txt = urlInput.getText().trim();
        int lenDiff = txt.length() - previousUrlText.length();
        previousUrlText = txt;

        bool wasPasteAction = justPasted || (lenDiff > 5);
        justPasted = false;

        if (wasPasteAction && !cachedState.isBusy
            && (txt.startsWithIgnoreCase("http://") || txt.startsWithIgnoreCase("https://")))
        {
            triggerDownload();
        }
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
    {
        urlInput.setText(clip, false);
        previousUrlText = clip;
    }

    juce::MessageManager::callAsync([this] { ensureUrlFocus(); });

    cachedState = audioProcessor.getStateSnapshot();
    startTimer(35);
}

ZaqrwiaczYtScAudioProcessorEditor::~ZaqrwiaczYtScAudioProcessorEditor()
{
    stopTimer();
}

void ZaqrwiaczYtScAudioProcessorEditor::ensureUrlFocus()
{
    if (!isShowing())
        return;

    if (auto* peer = getPeer())
    {
        if (!peer->isFocused())
            peer->grabFocus();
    }

    if (!urlInput.hasKeyboardFocus(true))
        urlInput.grabKeyboardFocus();
}

void ZaqrwiaczYtScAudioProcessorEditor::pasteIntoUrlBox()
{
    ensureUrlFocus();
    justPasted = true;
    urlInput.paste();
}

void ZaqrwiaczYtScAudioProcessorEditor::deleteLineInUrlBox()
{
    ensureUrlFocus();
    justPasted = false;
    urlInput.moveCaretToStartOfLine(true);
    urlInput.insertTextAtCaret({});
}

bool ZaqrwiaczYtScAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (key.getModifiers().isCommandDown())
    {
        if (key.isKeyCode(juce::KeyPress::backspaceKey))
        {
            deleteLineInUrlBox();
            return true;
        }

        auto ch = juce::CharacterFunctions::toLowerCase((juce::juce_wchar) key.getKeyCode());
        if (ch == 'v')
        {
            pasteIntoUrlBox();
            return true;
        }
        if (ch == 'a')
        {
            ensureUrlFocus();
            urlInput.selectAll();
            return true;
        }
        if (ch == 'c')
        {
            urlInput.copy();
            return true;
        }
        if (ch == 'x')
        {
            urlInput.cut();
            return true;
        }
    }
    return juce::AudioProcessorEditor::keyPressed(key);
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
            previousUrlText = url;
        }
    }

    displayedProgress = 0.0f;
    audioProcessor.startDownload(url);
}

void ZaqrwiaczYtScAudioProcessorEditor::timerCallback()
{
    cachedState = audioProcessor.getStateSnapshot();

    bool mouseOverEditor = isMouseOver(true);
    if (mouseOverEditor)
        ensureUrlFocus();

    if (mouseOverEditor || urlInput.hasKeyboardFocus(true))
    {
        auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
        if (mods.isCommandDown())
        {
            bool vDown = juce::KeyPress::isKeyCurrentlyDown('V') || juce::KeyPress::isKeyCurrentlyDown('v');
            bool cDown = juce::KeyPress::isKeyCurrentlyDown('C') || juce::KeyPress::isKeyCurrentlyDown('c');
            bool aDown = juce::KeyPress::isKeyCurrentlyDown('A') || juce::KeyPress::isKeyCurrentlyDown('a');
            bool bsDown = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::backspaceKey);

            if (vDown || cDown || aDown || bsDown)
            {
                if (!cmdShortcutLatch)
                {
                    cmdShortcutLatch = true;
                    if (vDown)
                        pasteIntoUrlBox();
                    else if (cDown)
                    {
                        ensureUrlFocus();
                        urlInput.copy();
                    }
                    else if (aDown)
                    {
                        ensureUrlFocus();
urlInput.selectAll();
}
else if (bsDown)
deleteLineInUrlBox();
}
}
else
{
cmdShortcutLatch = false;
}
}
else
{
cmdShortcutLatch = false;
}
}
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
if (pulsePhase > 6.2831853f)
pulsePhase -= 6.2831853f;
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
auto metaCard = dragAreaBounds.toFloat().withY(118.0f);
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
dragAreaBounds.setBounds(20, 206, getWidth() - 40, 74);
}
void ZaqrwiaczYtScAudioProcessorEditor::mouseEnter(const juce::MouseEvent&)
{
ensureUrlFocus();
}
void ZaqrwiaczYtScAudioProcessorEditor::mouseDown(const juce::MouseEvent&)
{
dragStartedInGesture = false;
ensureUrlFocus();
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
juce::DragAndDropContainer::performExternalDragDropOfFiles(files, false, this);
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
