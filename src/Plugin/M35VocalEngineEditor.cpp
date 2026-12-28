#include "M35VocalEngineEditor.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace
{

const juce::Colour backgroundColour (0xff0a0c10);
const juce::Colour panelColour (0xff141820);
const juce::Colour panelLightColour (0xff28313d);
const juce::Colour violetColour (0xffd93650);
const juce::Colour blueColour (0xffff7185);
const juce::Colour textColour (0xfff2f4f7);
const juce::Colour mutedColour (0xff98a2b1);

std::filesystem::path fromJuceFile (const juce::File& file)
{
    return std::filesystem::path (file.getFullPathName().toStdString());
}

std::string mappingToString (const std::map<int, int>& mapping)
{
    std::ostringstream stream;
    for (const auto& [note, slice] : mapping) stream << note << '=' << slice << '\n';
    return stream.str();
}

std::map<int, int> mappingFromString (const juce::String& text)
{
    std::map<int, int> result;
    std::istringstream stream (text.toStdString());
    std::string line;
    while (std::getline (stream, line))
    {
        const auto first = line.find_first_not_of (" \t\r");
        if (first == std::string::npos || line[first] == '#') continue;
        const auto last = line.find_last_not_of (" \t\r");
        line = line.substr (first, last - first + 1);
        const auto separator = line.find ('=');
        if (separator == std::string::npos) throw std::invalid_argument ("Invalid MIDI mapping line: " + line);
        const auto note = std::stoi (line.substr (0, separator));
        const auto slice = std::stoi (line.substr (separator + 1));
        if (note < 0 || note > 127 || slice < 0) throw std::invalid_argument ("MIDI mapping is out of range");
        result[note] = slice;
    }
    return result;
}

std::filesystem::path uniqueAudioDestination (const std::filesystem::path& directory,
                                               const std::filesystem::path& filename)
{
    auto candidate = directory / filename;
    for (int index = 2; std::filesystem::exists (candidate) && index < 10000; ++index)
        candidate = directory / (filename.stem().string() + " " + std::to_string (index) + filename.extension().string());
    return candidate;
}

} // namespace

M35LookAndFeel::M35LookAndFeel()
{
    setColour (juce::TextButton::buttonColourId, panelLightColour);
    setColour (juce::TextButton::buttonOnColourId, violetColour);
    setColour (juce::TextButton::textColourOnId, backgroundColour);
    setColour (juce::TextButton::textColourOffId, textColour);
    setColour (juce::ToggleButton::textColourId, textColour);
    setColour (juce::ToggleButton::tickColourId, violetColour);
    setColour (juce::ToggleButton::tickDisabledColourId, mutedColour);
    setColour (juce::TextEditor::backgroundColourId, panelColour);
    setColour (juce::TextEditor::textColourId, textColour);
    setColour (juce::TextEditor::highlightColourId, violetColour);
    setColour (juce::TextEditor::highlightedTextColourId, backgroundColour);
    setColour (juce::TextEditor::outlineColourId, panelLightColour);
    setColour (juce::TextEditor::focusedOutlineColourId, violetColour);
    setColour (juce::ComboBox::backgroundColourId, panelColour);
    setColour (juce::ComboBox::textColourId, textColour);
    setColour (juce::ComboBox::outlineColourId, panelLightColour);
    setColour (juce::ComboBox::buttonColourId, panelLightColour);
    setColour (juce::ComboBox::arrowColourId, blueColour);
    setColour (juce::ComboBox::focusedOutlineColourId, violetColour);
    setColour (juce::Label::textColourId, textColour);
    setColour (juce::ListBox::backgroundColourId, panelColour);
    setColour (juce::ListBox::outlineColourId, panelLightColour);
    setColour (juce::ListBox::textColourId, textColour);
    setColour (juce::Slider::thumbColourId, violetColour);
    setColour (juce::Slider::trackColourId, blueColour);
    setColour (juce::Slider::rotarySliderFillColourId, violetColour);
    setColour (juce::Slider::rotarySliderOutlineColourId, panelLightColour);
    setColour (juce::Slider::textBoxTextColourId, textColour);
    setColour (juce::Slider::textBoxBackgroundColourId, panelColour);
    setColour (juce::Slider::textBoxHighlightColourId, violetColour);
    setColour (juce::Slider::textBoxOutlineColourId, panelLightColour);
}

void M35LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                            const juce::Colour& backgroundColour,
                                            bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    if (dynamic_cast<juce::TextButton*> (&button) == nullptr)
    {
        juce::LookAndFeel_V4::drawButtonBackground (g, button, backgroundColour,
                                                     shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
        return;
    }

    auto bounds = button.getLocalBounds().toFloat().reduced (2.0f);
    auto colour = button.findColour (button.getToggleState() ? juce::TextButton::buttonOnColourId
                                                              : juce::TextButton::buttonColourId);
    if (shouldDrawButtonAsDown) colour = colour.darker (0.18f);
    else if (shouldDrawButtonAsHighlighted) colour = colour.brighter (0.16f);
    g.setColour (colour);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (colour.brighter (0.16f).withAlpha (0.42f));
    g.fillRect (bounds.getX() + 7.0f, bounds.getY() + 1.0f,
                juce::jmax (0.0f, bounds.getWidth() - 14.0f), 1.0f);
    g.setColour ((button.getToggleState() ? violetColour : panelLightColour).withAlpha (0.95f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.1f);
}

void M35LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                        float sliderPos, const float rotaryStartAngle,
                                        const float rotaryEndAngle, juce::Slider&)
{
    auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                          static_cast<float> (width), static_cast<float> (height)).reduced (10.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    if (radius <= 2.0f) return;
    const auto centreX = bounds.getCentreX();
    const auto centreY = bounds.getCentreY();
    g.setColour (panelLightColour.withAlpha (0.42f));
    g.fillEllipse (centreX - radius, centreY - radius, radius * 2.0f, radius * 2.0f);
    juce::Path track;
    track.addCentredArc (centreX, centreY, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (panelLightColour);
    g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path value;
    value.addCentredArc (centreX, centreY, radius, radius, 0.0f, rotaryStartAngle,
                         rotaryStartAngle + (rotaryEndAngle - rotaryStartAngle) * sliderPos, true);
    g.setColour (violetColour);
    g.strokePath (value, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const auto angle = rotaryStartAngle + (rotaryEndAngle - rotaryStartAngle) * sliderPos;
    g.setColour (blueColour);
    g.fillEllipse (centreX + std::cos (angle) * radius - 3.0f,
                   centreY + std::sin (angle) * radius - 3.0f, 6.0f, 6.0f);
}

void M35WaveformView::setPeaks (std::vector<float> newPeaks)
{
    if (peaks == newPeaks) return;
    peaks = std::move (newPeaks);
    repaint();
}

void M35WaveformView::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff10151d));
    g.setColour (panelLightColour);
    for (int i = 1; i < 4; ++i)
    {
        const auto y = getHeight() * i / 4;
        g.drawLine (0.0f, static_cast<float> (y), static_cast<float> (getWidth()), static_cast<float> (y));
    }
    const auto middle = getHeight() * 0.5f;
    g.setColour (mutedColour.withAlpha (0.35f));
    g.drawLine (0.0f, middle, static_cast<float> (getWidth()), middle);
    if (peaks.empty())
    {
        g.setColour (mutedColour);
        g.setFont (14.0f);
        g.drawText ("NO SAMPLE LOADED", getLocalBounds(), juce::Justification::centred);
        return;
    }
    const auto count = static_cast<int> (peaks.size());
    const auto width = getWidth();
    for (int x = 0; x < width; ++x)
    {
        const auto index = juce::jlimit (0, count - 1, x * count / juce::jmax (1, width));
        const auto peak = juce::jlimit (0.0f, 1.0f, peaks[static_cast<std::size_t> (index)]);
        const auto amplitude = peak * (getHeight() * 0.46f);
        g.setColour (x % 3 == 0 ? blueColour : violetColour);
        g.drawLine (static_cast<float> (x), middle - amplitude,
                    static_cast<float> (x), middle + amplitude, 1.0f);
    }
}

M35VocalEngineEditor::M35VocalEngineEditor (M35VocalEngineProcessor& processorToUse)
    : juce::AudioProcessorEditor (processorToUse), processor (processorToUse)
{
    // Return a correctly sized but lightweight view immediately. Component
    // creation, APVTS attachments and callbacks are initialized on the next
    // message-loop turn, outside the host's VST3 createEditor() callback.
    setSize (1050, 675);
    juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis]
    {
        if (auto* self = safeThis.getComponent(); self != nullptr)
            self->initializeUI();
    });
}

void M35VocalEngineEditor::initializeUI()
{
    if (uiInitialized) return;
setLookAndFeel (&lookAndFeel);
    canvas.setBounds (0, 0, 1400, 900);
    canvas.setTransform (juce::AffineTransform::scale (uiScale));
    juce::AudioProcessorEditor::addAndMakeVisible (canvas);

    for (auto* label : { &browserTitle, &centerTitle, &effectsTitle })
    {
        label->setFont (juce::FontOptions (13.0f, juce::Font::bold));
        label->setColour (juce::Label::textColourId, blueColour);
        canvas.addAndMakeVisible (*label);
    }
    browserTitle.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    browserTitle.setColour (juce::Label::textColourId, textColour);
    presetCountLabel.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    presetCountLabel.setColour (juce::Label::textColourId, mutedColour);
    presetCountLabel.setJustificationType (juce::Justification::right);
    canvas.addAndMakeVisible (presetCountLabel);
    emptyLibraryLabel.setFont (juce::FontOptions (13.0f));
    emptyLibraryLabel.setColour (juce::Label::textColourId, mutedColour);
    emptyLibraryLabel.setJustificationType (juce::Justification::centred);
    emptyLibraryLabel.setInterceptsMouseClicks (false, false);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    infoLabel.setFont (juce::FontOptions (12.0f));
    infoLabel.setColour (juce::Label::textColourId, mutedColour);
    canvas.addAndMakeVisible (infoLabel);
    statusLabel.setFont (juce::FontOptions (11.0f));
    statusLabel.setColour (juce::Label::textColourId, mutedColour);
    statusLabel.setJustificationType (juce::Justification::right);
    canvas.addAndMakeVisible (statusLabel);

    loadingStartedAt = juce::Time::getMillisecondCounter();
    loadingLabel.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    loadingLabel.setColour (juce::Label::textColourId, mutedColour);
    canvas.addAndMakeVisible (loadingLabel);
    loadingBar.setPercentageDisplay (false);
    loadingBar.setColour (juce::ProgressBar::backgroundColourId, panelLightColour);
    loadingBar.setColour (juce::ProgressBar::foregroundColourId, blueColour);
    canvas.addAndMakeVisible (loadingBar);

    logTitle.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    logTitle.setColour (juce::Label::textColourId, blueColour);
    canvas.addAndMakeVisible (logTitle);
    logPanel.setMultiLine (true);
    logPanel.setReadOnly (true);
    logPanel.setScrollbarsShown (true);
    logPanel.setCaretVisible (false);
    logPanel.setPopupMenuEnabled (false);
    logPanel.setFont (juce::FontOptions (11.0f));
    logPanel.setColour (juce::TextEditor::backgroundColourId, backgroundColour);
    logPanel.setColour (juce::TextEditor::textColourId, mutedColour);
    logPanel.setColour (juce::TextEditor::outlineColourId, panelLightColour);
    canvas.addAndMakeVisible (logPanel);
    appendLog ("M35 Vocal Engine ready. Waiting for library initialization...");

    searchEditor.setTooltip ("Search preset name, category, author or description");
    searchEditor.setTextToShowWhenEmpty ("Search presets...", mutedColour);
    canvas.addAndMakeVisible (searchEditor);
    nameEditor.setTooltip ("Preset name");
    canvas.addAndMakeVisible (nameEditor);
    descriptionEditor.setMultiLine (true);
    descriptionEditor.setReturnKeyStartsNewLine (true);
    descriptionEditor.setTooltip ("Preset description");
    canvas.addAndMakeVisible (descriptionEditor);
    categoryNameEditor.setTooltip ("Category used by NEW CATEGORY and when saving");
    canvas.addAndMakeVisible (categoryNameEditor);
    midiMappingEditor.setTooltip ("MIDI mapping: one note=slice per line, for example 60=0 or 62=1");
    midiMappingEditor.setMultiLine (true);
    midiMappingEditor.setReturnKeyStartsNewLine (true);
    canvas.addAndMakeVisible (midiMappingEditor);

    categoryBox.addItem ("All categories", 1);
    canvas.addAndMakeVisible (categoryBox);
    engineBox.addItem ("NOTES", 1);
    engineBox.addItem ("SLICES", 2);
    engineBox.addItem ("LOOPS", 3);
    canvas.addAndMakeVisible (engineBox);
    playbackBox.addItem ("ONE SHOT", 1);
    playbackBox.addItem ("LOOP", 2);
    playbackBox.addItem ("GATED", 3);
    canvas.addAndMakeVisible (playbackBox);
    canvas.addAndMakeVisible (sampleBox);

    presetList.setModel (this);
    presetList.setRowHeight (58);
    presetList.setColour (juce::ListBox::backgroundColourId, panelColour);
    presetList.setColour (juce::ListBox::outlineColourId, panelLightColour);
    presetList.setColour (juce::ListBox::textColourId, textColour);
    canvas.addAndMakeVisible (presetList);
    canvas.addAndMakeVisible (emptyLibraryLabel);
    emptyLibraryLabel.setVisible (false);
    canvas.addAndMakeVisible (waveform);

    for (auto* button : { &rescanButton, &importButton, &importFolderButton, &libraryButton,
                          &newCategoryButton, &favoriteButton, &deletePresetButton, &newPresetButton,
                          &savePresetButton, &saveAsButton, &duplicateButton, &deleteButton,
                          &addSampleButton, &removeSampleButton })
    {
        button->setColour (juce::TextButton::buttonColourId, panelLightColour);
        button->setColour (juce::TextButton::textColourOffId, textColour);
        canvas.addAndMakeVisible (*button);
    }
    canvas.addAndMakeVisible (favoritesOnlyButton);
    canvas.addAndMakeVisible (reverseButton);
    canvas.addAndMakeVisible (loopButton);

    addControl ("attack", "ATTACK");
    addControl ("decay", "DECAY");
    addControl ("sustain", "SUSTAIN");
    addControl ("release", "RELEASE");
    addControl ("root_note", "ROOT NOTE");
    addControl ("sample_volume", "VOLUME");
    addControl ("sample_pitch", "PITCH");
    addControl ("sample_pan", "PAN");
    for (const auto& [id, name] : std::vector<std::pair<std::string, juce::String>> {
             { "reverb", "REVERB" }, { "delay", "DELAY" }, { "chorus", "CHORUS" },
             { "phaser", "PHASER" }, { "flanger", "FLANGER" }, { "distortion", "DISTORTION" },
             { "eq_low", "LOW EQ" }, { "eq_mid", "MID EQ" }, { "eq_high", "HIGH EQ" },
             { "low_pass", "LOW PASS" }, { "high_pass", "HIGH PASS" }, { "compressor", "COMPRESSOR" } })
        addControl (id, name);
    addControl ("master_volume", "MASTER", true);
    addControl ("pitch_shift", "PITCH SHIFT", true);
    addControl ("time_stretch", "TIME STRETCH", true);
    addControl ("start", "START", true);
    addControl ("end", "END", true);
    addControl ("loop_beats", "LOOP BEATS", true);
    addControl ("slice_count", "SLICES", true);

    comboAttachments["engine"] = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processor.apvts, "engine", engineBox);
    comboAttachments["playback"] = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processor.apvts, "playback", playbackBox);
    buttonAttachments["reverse"] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, "reverse", reverseButton);
    buttonAttachments["loop"] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, "loop", loopButton);

    searchEditor.onTextChange = [this] { if (! updating) refreshBrowser(); };
    categoryBox.onChange = [this] { if (! updating) refreshBrowser(); };
    favoritesOnlyButton.onClick = [this] { if (! updating) refreshBrowser(); };
    sampleBox.onChange = [this]
    {
        if (updating || sampleBox.getSelectedId() <= 0) return;
        const auto index = sampleBox.getSelectedId() - 1;
        runOnMessageThread ([index] (M35VocalEngineEditor& editor)
        {
            editor.processor.setSelectedSample (index);
            editor.waveform.setPeaks (editor.processor.getWaveformPeaks (160));
        });
    };
    rescanButton.onClick = [this]
    {
        runLibraryOperation ([] (m35::PresetLibrary& library) { library.rescan(); });
    };
    libraryButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> ("Select an M35 library folder");
        juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safeThis] (const juce::FileChooser& chooser)
            {
                if (auto* self = safeThis.getComponent(); self != nullptr && chooser.getResult() != juce::File())
                {
                    const auto path = chooser.getResult().getFullPathName();
                    self->runLibraryOperation (
                        [path] (m35::PresetLibrary& library)
                        {
                            if (! library.addRoot (std::filesystem::path (path.toStdString())))
                                throw std::runtime_error ("Library folder does not exist");
                        },
                        [path] (M35VocalEngineEditor& editor, const std::string&)
                        {
                            editor.activeLibraryRoot = path;
                            editor.refreshBrowser();
                        });
                }
            });
    };
    importButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> ("Import NKA preset", juce::File(), "*.nka");
        juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safeThis] (const juce::FileChooser& chooser)
            {
                auto* self = safeThis.getComponent();
                if (self == nullptr || chooser.getResults().isEmpty()) return;
                const auto source = fromJuceFile (chooser.getResult());
                const auto root = self->importRoot().toStdString();
                auto loaded = std::make_shared<m35::Preset>();
                self->runLibraryOperation (
                    [source, root, loaded] (m35::PresetLibrary& library)
                    {
                        std::filesystem::create_directories (root);
                        const auto imported = library.importFile (source, root, "Custom");
                        *loaded = library.loadPreset (imported);
                    },
                    [loaded] (M35VocalEngineEditor& editor, const std::string&)
                    {
                        editor.processor.loadPresetData (*loaded);
                        editor.refreshAfterLibraryChange();
                    });
            });
    };
    importFolderButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> ("Import a folder of NKA presets");
        juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safeThis] (const juce::FileChooser& chooser)
            {
                auto* self = safeThis.getComponent();
                if (self == nullptr || chooser.getResult() == juce::File()) return;
                const auto source = fromJuceFile (chooser.getResult());
                const auto root = self->importRoot().toStdString();
                auto loaded = std::make_shared<std::vector<m35::Preset>>();
                self->runLibraryOperation (
                    [source, root, loaded] (m35::PresetLibrary& library)
                    {
                        std::filesystem::create_directories (root);
                        const auto imported = library.importFolder (source, root, "");
                        if (! imported.empty()) loaded->push_back (library.loadPreset (imported.front()));
                    },
                    [loaded] (M35VocalEngineEditor& editor, const std::string&)
                    {
                        if (! loaded->empty()) editor.processor.loadPresetData (loaded->front());
                        editor.refreshAfterLibraryChange();
                    });
            });
    };
    newCategoryButton.onClick = [this]
    {
        try
        {
            const auto name = categoryNameEditor.getText().trim();
            if (name.isEmpty()) { showError ("Enter a category name first"); return; }
            const auto root = importRoot().toStdString();
            runLibraryOperation ([root, name] (m35::PresetLibrary& library)
            {
                library.createCategory (root, name.toStdString());
            });
        }
        catch (const std::exception& error) { showError (error.what()); }
    };
    favoriteButton.onClick = [this]
    {
        if (selectedRow < 0 || selectedRow >= static_cast<int> (visibleEntries.size())) return;
        const auto path = visibleEntries[static_cast<std::size_t> (selectedRow)].path;
        const auto favorite = ! visibleEntries[static_cast<std::size_t> (selectedRow)].favorite;
        runLibraryOperation ([path, favorite] (m35::PresetLibrary& library)
        {
            library.setFavorite (path, favorite);
        });
    };

    newPresetButton.onClick = [this]
    {
        runOnMessageThread ([] (M35VocalEngineEditor& editor)
        {
            editor.processor.newPreset();
            editor.refreshBrowser();
        });
    };
    savePresetButton.onClick = [this]
    {
        if (! syncPresetFromEditor()) return;
        const auto saved = preset;
        const auto selected = processor.getSelectedSample();
        auto loaded = std::make_shared<m35::Preset>();
        runLibraryOperation (
            [saved, loaded] (m35::PresetLibrary& library)
            {
                const auto path = library.savePreset (saved);
                *loaded = library.loadPreset (path);
            },
            [loaded, selected] (M35VocalEngineEditor& editor, const std::string&)
            {
                editor.processor.loadPresetData (*loaded);
                editor.processor.setSelectedSample (selected);
                editor.refreshAfterLibraryChange();
            });
    };
    saveAsButton.onClick = [this]
    {
        if (! syncPresetFromEditor()) return;
        fileChooser = std::make_unique<juce::FileChooser> ("Save preset as", juce::File ("Preset.nka"), "*.nka");
        juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
        fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [safeThis] (const juce::FileChooser& chooser)
            {
                auto* self = safeThis.getComponent();
                if (self == nullptr || chooser.getResult() == juce::File()) return;
                auto path = fromJuceFile (chooser.getResult());
                if (path.extension().empty()) path.replace_extension (".nka");
                const auto saved = self->preset;
                const auto selected = self->processor.getSelectedSample();
                auto loaded = std::make_shared<m35::Preset>();
                self->runLibraryOperation (
                    [saved, path, loaded] (m35::PresetLibrary& library)
                    {
                        const auto savedPath = library.savePreset (saved, path);
                        *loaded = library.loadPreset (savedPath);
                    },
                    [loaded, selected] (M35VocalEngineEditor& editor, const std::string&)
                    {
                        editor.processor.loadPresetData (*loaded);
                        editor.processor.setSelectedSample (selected);
                        editor.refreshAfterLibraryChange();
                    });
            });
    };
    duplicateButton.onClick = [this]
    {
        if (! syncPresetFromEditor()) return;
        const auto source = processor.getCurrentPresetPath();
        const auto saved = preset;
        auto loaded = std::make_shared<m35::Preset>();
        runLibraryOperation (
            [source, saved, loaded] (m35::PresetLibrary& library)
            {
                auto path = source;
                if (path.empty()) path = library.savePreset (saved);
                if (path.empty()) throw std::runtime_error ("Could not save the preset before duplicating it");
                const auto duplicated = library.duplicatePreset (path);
                *loaded = library.loadPreset (duplicated);
            },
            [loaded] (M35VocalEngineEditor& editor, const std::string&)
            {
                editor.processor.loadPresetData (*loaded);
                editor.refreshAfterLibraryChange();
            });
    };
    auto confirmDelete = [this]
    {
        auto path = processor.getCurrentPresetPath();
        if (selectedRow >= 0 && selectedRow < static_cast<int> (visibleEntries.size()))
            path = visibleEntries[static_cast<std::size_t> (selectedRow)].path;
        if (path.empty()) return;
        juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
        juce::AlertWindow::showYesNoCancelBox (juce::AlertWindow::WarningIcon,
            "Delete preset", "Delete this NKA file? Samples will not be deleted.",
            "Delete", "Cancel", juce::String(), this,
            juce::ModalCallbackFunction::create ([safeThis, path] (int answer)
            {
                auto* self = safeThis.getComponent();
                if (self == nullptr || answer != 1) return;
                self->runLibraryOperation (
                    [path] (m35::PresetLibrary& library)
                    {
                        if (! library.deletePreset (path))
                            throw std::runtime_error ("Could not delete the selected preset");
                    },
                    [path] (M35VocalEngineEditor& editor, const std::string&)
                    {
                        if (path == editor.processor.getCurrentPresetPath()) editor.processor.newPreset();
                        editor.refreshAfterLibraryChange();
                    });
            }));
    };
    deleteButton.onClick = confirmDelete;
    deletePresetButton.onClick = confirmDelete;

    addSampleButton.onClick = [this]
    {
        if (! syncPresetFromEditor()) return;
        fileChooser = std::make_unique<juce::FileChooser> ("Add an audio sample",
            juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safeThis] (const juce::FileChooser& chooser)
            {
                auto* self = safeThis.getComponent();
                if (self == nullptr || chooser.getResult() == juce::File()) return;
                if (! self->syncPresetFromEditor()) return;
                const auto source = fromJuceFile (chooser.getResult());
                const auto root = std::filesystem::path (self->importRoot().toStdString());
                auto destination = std::make_shared<std::filesystem::path>();
                auto updated = self->preset;
                updated.library_root = root;
                self->runLibraryOperation (
                    [source, root, destination] (m35::PresetLibrary&)
                    {
                        const auto directory = root / "Samples" / "Custom";
                        std::filesystem::create_directories (directory);
                        *destination = uniqueAudioDestination (directory, source.filename());
                        std::filesystem::copy_file (source, *destination, std::filesystem::copy_options::none);
                    },
                    [updated, destination] (M35VocalEngineEditor& editor, const std::string&) mutable
                    {
                        m35::SampleSpec sample;
                        sample.file = "Samples/Custom/" + destination->filename().string();
                        sample.root_note = 60;
                        sample.volume = 1.0f;
                        sample.end = 1.0f;
                        updated.samples.push_back (sample);
                        editor.processor.loadPresetData (updated);
                        editor.processor.setSelectedSample (static_cast<int> (updated.samples.size() - 1));
                        editor.refreshAfterLibraryChange();
                    });
            });
    };
    removeSampleButton.onClick = [this]
    {
        if (! syncPresetFromEditor()) return;
        const auto selected = processor.getSelectedSample();
        if (selected < 0 || selected >= static_cast<int> (preset.samples.size())) return;
        auto updated = preset;
        updated.samples.erase (updated.samples.begin() + selected);
        runOnMessageThread ([updated, selected] (M35VocalEngineEditor& editor)
        {
            editor.processor.loadPresetData (updated);
            editor.processor.setSelectedSample (juce::jlimit (0, juce::jmax (0, static_cast<int> (updated.samples.size() - 1)), selected));
            editor.refreshAfterLibraryChange();
        });
    };

    juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
    processor.getLibrary().setRescanCallback ([safeThis]
    {
        juce::MessageManager::callAsync ([safeThis]
        {
            if (auto* self = safeThis.getComponent(); self != nullptr) self->refreshBrowser();
        });
    });
    processor.setPresetChangedCallback ([safeThis] (const m35::Preset& changed)
    {
        juce::MessageManager::callAsync ([safeThis, changed]
        {
            if (auto* self = safeThis.getComponent(); self != nullptr) self->refreshPreset (changed);
        });
    });
    // Finish constructing the controls only after the host's createEditor()
    // callback has returned. FL Studio can re-enter VST3 parameter listeners
    // while attachments are being created, so none are built in the host call.
    uiInitialized = true;
    resized();
    processor.startLibraryInitialization();
    refreshBrowser();
    refreshPreset (processor.getCurrentPreset());
    startTimerHz (2);

}

M35VocalEngineEditor::~M35VocalEngineEditor()
{
    stopTimer();
    processor.getLibrary().setRescanCallback (nullptr);
    processor.setPresetChangedCallback (nullptr);
    setLookAndFeel (nullptr);
}

juce::Label& M35VocalEngineEditor::addLabel (juce::Label& label)
{
    canvas.addAndMakeVisible (label);
    return label;
}

juce::Slider& M35VocalEngineEditor::addControl (const std::string& id, const juce::String& name, bool linear)
{
    auto control = std::make_unique<Control>();
    control->slider.setSliderStyle (linear ? juce::Slider::LinearHorizontal : juce::Slider::RotaryHorizontalVerticalDrag);
    control->slider.setTextBoxStyle (linear ? juce::Slider::TextBoxRight : juce::Slider::TextBoxBelow,
                                     false, linear ? 62 : 52, 18);
    control->slider.setTooltip (name);
    control->label.setText (name, juce::dontSendNotification);
    control->label.setJustificationType (juce::Justification::centred);
    control->label.setFont (juce::FontOptions (10.0f));
    control->label.setColour (juce::Label::textColourId, mutedColour);
    canvas.addAndMakeVisible (control->slider);
    canvas.addAndMakeVisible (control->label);
    auto& result = control->slider;
    controls[id] = std::move (control);
    sliderAttachments[id] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.apvts, id, result);
    return result;
}

double M35VocalEngineEditor::controlValue (const std::string& id) const
{
    const auto found = controls.find (id);
    return found == controls.end() ? 0.0 : found->second->slider.getValue();
}

void M35VocalEngineEditor::layoutControl (const std::string& id, juce::Rectangle<int> bounds)
{
    const auto found = controls.find (id);
    if (found == controls.end()) return;
    auto& control = *found->second;
    control.label.setBounds (bounds.removeFromTop (16));
    control.slider.setBounds (bounds);
}

void M35VocalEngineEditor::refreshBrowser()
{
    juce::ScopedValueSetter<bool> guard (updating, true);
    observedLibraryRevision = processor.getLibrary().getRevision();
    const auto categories = processor.getLibrary().categories();
    const auto previousCategory = categoryBox.getSelectedId() == 1 ? juce::String() : categoryBox.getText();
    categoryBox.clear();
    categoryBox.addItem ("All presets", 1);
    int id = 2;
    juce::String selectedId = "1";
    for (const auto& category : categories)
    {
        categoryBox.addItem (category, id);
        if (! previousCategory.isEmpty() && category == previousCategory) selectedId = juce::String (id);
        ++id;
    }
    categoryBox.setSelectedId (selectedId.getIntValue(), juce::dontSendNotification);

    const auto category = categoryBox.getSelectedId() == 1 ? juce::String() : categoryBox.getText();
    std::size_t totalEntries = 0;
    visibleEntries = processor.getLibrary().query (searchEditor.getText().toStdString(),
                                                   category.toStdString(), favoritesOnlyButton.getToggleState(),
                                                   &totalEntries);
    selectedRow = -1;
    const auto currentPath = processor.getCurrentPresetPath();
    for (std::size_t i = 0; i < visibleEntries.size(); ++i)
        if (visibleEntries[i].path == currentPath) { selectedRow = static_cast<int> (i); break; }

    presetCountLabel.setText (juce::String (static_cast<int> (visibleEntries.size())) + " / "
                              + juce::String (static_cast<int> (totalEntries)) + " PRESETS",
                              juce::dontSendNotification);
    emptyLibraryLabel.setVisible (visibleEntries.empty());
    if (visibleEntries.empty())
        emptyLibraryLabel.setText (totalEntries == 0 ? "No presets found - choose LIBRARY or RESCAN"
                                                     : "No matches - try another search",
                                   juce::dontSendNotification);

    presetList.updateContent();
    if (selectedRow >= 0) presetList.selectRow (selectedRow);
    presetList.repaint();
}

void M35VocalEngineEditor::refreshPreset (const m35::Preset& changed)
{
    juce::ScopedValueSetter<bool> guard (updating, true);
    // Initial parameter values may have been applied silently while the
    // processor was being constructed. Synchronize the widgets without
    // sending another notification back to the host.
    for (auto& [id, control] : controls)
    {
        if (auto* parameter = processor.apvts.getParameter (juce::String (id)))
            control->slider.setValue (parameter->convertFrom0to1 (parameter->getValue()),
                                      juce::dontSendNotification);
    }
    preset = changed;
    if (! changed.library_root.empty()) activeLibraryRoot = juce::String::fromUTF8 (changed.library_root.string().c_str());
    nameEditor.setText (changed.name, juce::dontSendNotification);
    descriptionEditor.setText (changed.description, juce::dontSendNotification);
    categoryNameEditor.setText (changed.category, juce::dontSendNotification);
    midiMappingEditor.setText (juce::String (mappingToString (changed.midi_mapping)), juce::dontSendNotification);
    engineBox.setSelectedItemIndex (static_cast<int> (changed.engine), juce::dontSendNotification);
    playbackBox.setSelectedItemIndex (static_cast<int> (changed.playback), juce::dontSendNotification);
    sampleBox.clear();
    if (changed.samples.empty()) sampleBox.addItem ("No samples", 1);
    else
    {
        for (std::size_t i = 0; i < changed.samples.size(); ++i)
            sampleBox.addItem (juce::String::fromUTF8 (changed.samples[i].file.c_str()), static_cast<int> (i + 1));
    }
    const auto selected = processor.getSelectedSample();
    const auto hasSelectedSample = selected >= 0 && selected < static_cast<int> (changed.samples.size());
    sampleBox.setSelectedId (selected + 1, juce::dontSendNotification);
    sampleBox.setEnabled (! changed.samples.empty());
    reverseButton.setToggleState (hasSelectedSample ? changed.samples[static_cast<std::size_t> (selected)].reverse : false,
                                  juce::dontSendNotification);
    loopButton.setToggleState (hasSelectedSample ? changed.samples[static_cast<std::size_t> (selected)].loop : false,
                               juce::dontSendNotification);
    infoLabel.setText (juce::String (changed.description) + "\n" + juce::String (changed.samples.size()) + " layer(s)  |  "
                       + juce::String::fromUTF8 (changed.category.c_str()), juce::dontSendNotification);
    const auto error = processor.getLastError();
    statusLabel.setText (error.isNotEmpty() ? error
                       : juce::String::fromUTF8 (processor.getCurrentPresetPath().string().c_str()), juce::dontSendNotification);
    waveform.setPeaks (processor.getWaveformPeaks (160));
}

bool M35VocalEngineEditor::syncPresetFromEditor()
{
    try { preset.midi_mapping = mappingFromString (midiMappingEditor.getText()); }
    catch (const std::exception& error) { showError (error.what()); return false; }
    preset.name = nameEditor.getText().trim().isEmpty() ? "Untitled" : nameEditor.getText().trim().toStdString();
    preset.category = categoryNameEditor.getText().trim().isEmpty() ? "Custom" : categoryNameEditor.getText().trim().toStdString();
    preset.description = descriptionEditor.getText().toStdString();
    preset.engine = static_cast<m35::EngineMode> (juce::jlimit (0, 2, engineBox.getSelectedItemIndex()));
    preset.playback = static_cast<m35::PlaybackMode> (juce::jlimit (0, 2, playbackBox.getSelectedItemIndex()));
    preset.master_volume = static_cast<float> (controlValue ("master_volume"));
    preset.pitch_shift = static_cast<float> (controlValue ("pitch_shift"));
    preset.time_stretch = static_cast<float> (controlValue ("time_stretch"));
    preset.envelope = { static_cast<float> (controlValue ("attack")), static_cast<float> (controlValue ("decay")),
                        static_cast<float> (controlValue ("sustain")), static_cast<float> (controlValue ("release")) };
    preset.effects.reverb = static_cast<float> (controlValue ("reverb"));
    preset.effects.delay = static_cast<float> (controlValue ("delay"));
    preset.effects.chorus = static_cast<float> (controlValue ("chorus"));
    preset.effects.phaser = static_cast<float> (controlValue ("phaser"));
    preset.effects.flanger = static_cast<float> (controlValue ("flanger"));
    preset.effects.distortion = static_cast<float> (controlValue ("distortion"));
    preset.effects.eq_low = static_cast<float> (controlValue ("eq_low"));
    preset.effects.eq_mid = static_cast<float> (controlValue ("eq_mid"));
    preset.effects.eq_high = static_cast<float> (controlValue ("eq_high"));
    preset.effects.low_pass = static_cast<float> (controlValue ("low_pass"));
    preset.effects.high_pass = static_cast<float> (controlValue ("high_pass"));
    preset.effects.compressor = static_cast<float> (controlValue ("compressor"));
    preset.loop_beats = static_cast<float> (controlValue ("loop_beats"));
    preset.slice_count = juce::roundToInt (controlValue ("slice_count"));
    const auto selected = processor.getSelectedSample();
    if (selected >= 0 && selected < static_cast<int> (preset.samples.size()))
    {
        auto& sample = preset.samples[static_cast<std::size_t> (selected)];
        sample.root_note = juce::roundToInt (controlValue ("root_note"));
        sample.volume = static_cast<float> (controlValue ("sample_volume"));
        sample.pitch = static_cast<float> (controlValue ("sample_pitch"));
        sample.pan = static_cast<float> (controlValue ("sample_pan"));
        sample.start = static_cast<float> (controlValue ("start"));
        sample.end = static_cast<float> (controlValue ("end"));
        sample.reverse = reverseButton.getToggleState();
        sample.loop = loopButton.getToggleState();
    }
    if (selectedRow >= 0 && selectedRow < static_cast<int> (visibleEntries.size()))
        preset.favorite = visibleEntries[static_cast<std::size_t> (selectedRow)].favorite;
    preset.source_path = processor.getCurrentPresetPath();
    if (preset.library_root.empty() && preset.source_path.empty() && activeLibraryRoot.isNotEmpty())
        preset.library_root = std::filesystem::path (activeLibraryRoot.toStdString());
    return true;
}

void M35VocalEngineEditor::selectRow (int row)
{
    if (updating || row < 0 || row >= static_cast<int> (visibleEntries.size())) return;
    selectedRow = row;
    presetList.selectRow (row);
    const auto path = visibleEntries[static_cast<std::size_t> (row)].path;
    auto loaded = std::make_shared<m35::Preset>();
    runLibraryOperation (
        [path, loaded] (m35::PresetLibrary& library) { *loaded = library.loadPreset (path); },
        [loaded] (M35VocalEngineEditor& editor, const std::string&)
        {
            editor.processor.loadPresetData (*loaded);
            editor.refreshAfterLibraryChange();
        });
}

void M35VocalEngineEditor::runLibraryOperation (LibraryOperation operation,
                                                 LibraryOperationCompletion completion)
{
    auto* library = &processor.getLibrary();
    juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
    library->runAsync (
        [library, operation = std::move (operation)]() mutable
        {
            operation (*library);
        },
        [safeThis, completion = std::move (completion)] (const std::string& error) mutable
        {
            // The worker must not touch components, APVTS, or host listeners.
            // Posting also makes the completion run after the originating
            // button callback has returned to FL Studio.
            juce::MessageManager::callAsync (
                [safeThis, completion = std::move (completion), error]() mutable
                {
                    if (auto* self = safeThis.getComponent(); self != nullptr)
                    {
                        if (! error.empty()) self->showError (juce::String::fromUTF8 (error.c_str()));
                        else if (completion) completion (*self, error);
                        else self->refreshBrowser();
                    }
                });
        });
}

void M35VocalEngineEditor::runOnMessageThread (UiOperation operation)
{
    juce::Component::SafePointer<M35VocalEngineEditor> safeThis (this);
    juce::MessageManager::callAsync (
        [safeThis, operation = std::move (operation)]() mutable
        {
            if (auto* self = safeThis.getComponent(); self != nullptr) operation (*self);
        });
}

void M35VocalEngineEditor::refreshAfterLibraryChange()
{
    refreshBrowser();
    refreshPreset (processor.getCurrentPreset());
}

juce::String M35VocalEngineEditor::importRoot() const
{
    if (activeLibraryRoot.isNotEmpty() && juce::File (activeLibraryRoot).isDirectory()) return activeLibraryRoot;
    const auto roots = processor.getLibrary().getRoots();
    if (! roots.empty()) return juce::String::fromUTF8 (roots.front().string().c_str());
    const auto current = processor.getCurrentPreset();
    if (! current.library_root.empty()) return juce::String::fromUTF8 (current.library_root.string().c_str());
    // Do not create directories on the message thread. Import operations
    // create the selected root on the library worker instead.
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("M35 Vocal Engine");
    return folder.getFullPathName();
}

void M35VocalEngineEditor::showError (const juce::String& message)
{
    statusLabel.setText (message, juce::dontSendNotification);
    appendLog ("ERROR: " + message);
    DBG (message);
}

void M35VocalEngineEditor::appendLog (const juce::String& message)
{
    if (message.isEmpty()) return;
    const auto timestamp = juce::Time::getCurrentTime().formatted ("%H:%M:%S");
    const auto line = "[" + timestamp + "] " + message + "\n";
    auto current = logPanel.getText();
    if (current.length() > 12000)
    {
        current = current.substring (current.length() - 8000);
        logPanel.setText (current, juce::dontSendNotification);
    }
    logPanel.moveCaretToEnd();
    logPanel.insertTextAtCaret (line);
    logPanel.moveCaretToEnd();
}

void M35VocalEngineEditor::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (row < 0 || row >= static_cast<int> (visibleEntries.size())) return;
    const auto& entry = visibleEntries[static_cast<std::size_t> (row)];
    const auto rowBounds = juce::Rectangle<int> (2, 2, juce::jmax (0, width - 4), juce::jmax (0, height - 4));
    if (rowIsSelected)
    {
        g.setColour (violetColour.withAlpha (0.22f));
        g.fillRoundedRectangle (rowBounds.toFloat(), 7.0f);
        g.setColour (violetColour);
        g.fillRect (3, 9, 3, juce::jmax (0, height - 18));
    }
    else if (row % 2 == 0)
    {
        g.setColour (panelLightColour.withAlpha (0.32f));
        g.fillRoundedRectangle (rowBounds.toFloat(), 7.0f);
    }

    g.setColour (rowIsSelected ? textColour : textColour.withAlpha (0.88f));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (juce::String::fromUTF8 (entry.name.c_str()), 14, 5,
                juce::jmax (20, width - 58), 22, juce::Justification::left);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (mutedColour);
    g.drawText (juce::String::fromUTF8 (entry.category.c_str()), 14, 32,
                juce::jmax (20, width - 94), 17, juce::Justification::left);

    // Engine metadata belongs to the NKA body and is intentionally not read
    // until selection, so the browser uses a neutral preset badge.
    const auto mode = juce::String ("PRESET");
    const auto badgeX = juce::jmax (0, width - 78);
    const auto badgeColour = violetColour;
    g.setColour (badgeColour.withAlpha (rowIsSelected ? 0.34f : 0.17f));
    g.fillRoundedRectangle (static_cast<float> (badgeX), 30.0f, 64.0f, 19.0f, 5.0f);
    g.setColour (badgeColour);
    g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    g.drawText (mode, badgeX, 30, 64, 19, juce::Justification::centred);

    if (entry.favorite)
    {
        g.setColour (violetColour);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText ("FAV", juce::jmax (0, width - 36), 7, 30, 16, juce::Justification::centred);
    }
}

void M35VocalEngineEditor::timerCallback()
{
    if (updating) return;
    if (processor.getLibrary().getRevision() != observedLibraryRevision) refreshBrowser();
    waveform.setPeaks (processor.getWaveformPeaks (160));

    const auto scanning = processor.getLibrary().isScanning();
    const auto loading = processor.isInitialLoadPending() || scanning;
    if (loading && ! wasLoading)
    {
        loadingStartedAt = juce::Time::getMillisecondCounter();
        loadingTimeoutLogged = false;
    }
    wasLoading = loading;
    loadingBar.setVisible (loading);
    loadingLabel.setVisible (loading);
    if (loading)
    {
        if (scanning)
        {
            loadingProgress = -1.0;
            loadingLabel.setText ("SCANNING PRESET LIBRARY...", juce::dontSendNotification);
        }
        else
        {
            loadingProgress = 0.72;
            loadingLabel.setText ("LOADING INITIAL PRESET...", juce::dontSendNotification);
        }

        const auto elapsed = juce::Time::getMillisecondCounter() - loadingStartedAt;
        if (elapsed > 45000 && ! loadingTimeoutLogged)
        {
            loadingTimeoutLogged = true;
            appendLog ("WARNING: initialization has taken over 45 seconds. The operation may be stalled; FL Studio is not being force-closed.");
            statusLabel.setText ("INITIALIZATION IS TAKING TOO LONG", juce::dontSendNotification);
        }
    }
    else
    {
        loadingProgress = 1.0;
        if (! loadingTimeoutLogged)
            statusLabel.setText ("READY", juce::dontSendNotification);
    }

    const auto error = processor.getLastError();
    if (error.isNotEmpty() && error != lastLoggedError)
    {
        lastLoggedError = error;
        appendLog ("ERROR: " + error);
        statusLabel.setText (error, juce::dontSendNotification);
    }
}

void M35VocalEngineEditor::paint (juce::Graphics& g)
{
    g.fillAll (backgroundColour);
    g.addTransform (juce::AffineTransform::scale (uiScale));

    // Restrained ambient colour keeps the dark studio theme from looking flat.
    // Subtle studio lighting and a restrained graphite/crimson palette.
    g.setColour (blueColour.withAlpha (0.045f));
    g.fillEllipse (1030.0f, -190.0f, 520.0f, 520.0f);
    g.setColour (violetColour.withAlpha (0.035f));
    g.fillEllipse (-180.0f, 650.0f, 430.0f, 430.0f);

    int panelIndex = 0;
    for (auto* bounds : { &browserBounds, &centerBounds, &effectsBounds, &footerBounds })
    {
        g.setColour (panelColour);
        g.fillRoundedRectangle (bounds->toFloat(), 14.0f);
        g.setColour (panelLightColour.withAlpha (0.95f));
        g.drawRoundedRectangle (bounds->toFloat(), 14.0f, 1.0f);
        const auto accent = panelIndex++ == 0 ? blueColour : violetColour;
        g.setColour (accent.withAlpha (0.9f));
        g.fillRoundedRectangle (bounds->getX() + 14.0f, bounds->getY() + 1.0f, 38.0f, 2.5f, 1.2f);
    }

    g.setColour (violetColour);
    g.fillRoundedRectangle (18.0f, 8.0f, 4.0f, 24.0f, 2.0f);
    g.setColour (textColour);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText ("M35", 31, 4, 64, 30, juce::Justification::left);
    g.setColour (mutedColour);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("VOCAL ENGINE", 99, 12, 150, 16, juce::Justification::left);
    g.setColour (blueColour.withAlpha (0.9f));
    g.fillRoundedRectangle (32.0f, 35.0f, 62.0f, 2.0f, 1.0f);
    g.setColour (panelLightColour);
    g.drawLine (12.0f, 40.0f, canvas.getWidth() - 12.0f, 40.0f, 1.0f);
}

void M35VocalEngineEditor::resized()
{
    // setSize() can be called by a VST3 host before deferred UI creation.
    if (! uiInitialized) return;

    constexpr int designWidth = 1400;
    constexpr int designHeight = 900;
    // VST3 hosts can briefly report an empty rectangle while attaching a view.
    // A zero scale makes the canvas transform non-invertible and can stall the
    // Windows graphics path; wait for the next valid host size instead.
    if (getWidth() <= 0 || getHeight() <= 0) return;
    const auto newScale = juce::jlimit (0.01f, 4.0f,
        juce::jmin (static_cast<float> (getWidth()) / designWidth,
                    static_cast<float> (getHeight()) / designHeight));
    if (std::abs (newScale - uiScale) > 0.0001f)
    {
        uiScale = newScale;
        canvas.setTransform (juce::AffineTransform::scale (uiScale));
    }
    if (canvas.getWidth() != designWidth || canvas.getHeight() != designHeight)
        canvas.setBounds (0, 0, designWidth, designHeight);

    auto area = canvas.getLocalBounds().reduced (10);
    area.removeFromTop (42);
    footerBounds = area.removeFromBottom (142);
    area.removeFromBottom (8);
    const auto sidebarWidth = juce::jlimit (250, 320, canvas.getWidth() * 23 / 100);
    const auto effectsWidth = juce::jlimit (270, 320, canvas.getWidth() * 23 / 100);
    browserBounds = area.removeFromLeft (sidebarWidth);
    area.removeFromLeft (10);
    effectsBounds = area.removeFromRight (effectsWidth);
    centerBounds = area;

    auto statusArea = canvas.getLocalBounds().removeFromTop (38);
    statusLabel.setBounds (statusArea.removeFromRight (520).reduced (4, 0));

    auto browser = browserBounds.reduced (10);
    auto browserHeader = browser.removeFromTop (30);
    browserTitle.setBounds (browserHeader.removeFromLeft (browserHeader.getWidth() - 104));
    presetCountLabel.setBounds (browserHeader);
    browser.removeFromTop (6);
    searchEditor.setBounds (browser.removeFromTop (30));
    browser.removeFromTop (4);
    categoryBox.setBounds (browser.removeFromTop (28));
    browser.removeFromTop (4);
    auto browserButtons = browser.removeFromTop (28);
    const auto browserButtonWidth = (browserButtons.getWidth() - 8) / 3;
    rescanButton.setBounds (browserButtons.removeFromLeft (browserButtonWidth));
    browserButtons.removeFromLeft (4);
    importButton.setBounds (browserButtons.removeFromLeft (browserButtonWidth));
    browserButtons.removeFromLeft (4);
    libraryButton.setBounds (browserButtons);
    browser.removeFromTop (4);
    auto importButtons = browser.removeFromTop (28);
    importFolderButton.setBounds (importButtons.removeFromLeft (120));
    importButtons.removeFromLeft (4);
    newCategoryButton.setBounds (importButtons);
    browser.removeFromTop (4);
    auto browserBottom = browser.removeFromBottom (86);
    browser = browser.withTrimmedBottom (4);
    presetList.setBounds (browser);
    emptyLibraryLabel.setBounds (browser.reduced (18));
    infoLabel.setBounds (browserBottom.removeFromTop (42));
    auto favoriteRow = browserBottom.removeFromTop (26);
    favoriteButton.setBounds (favoriteRow.removeFromLeft (92));
    favoriteRow.removeFromLeft (4);
    deletePresetButton.setBounds (favoriteRow);
    favoritesOnlyButton.setBounds (browserBottom.removeFromTop (22));
    categoryNameEditor.setBounds (browserBottom.removeFromTop (26));

    auto center = centerBounds.reduced (10);
    centerTitle.setBounds (center.removeFromTop (24));
    nameEditor.setBounds (center.removeFromTop (30));
    center.removeFromTop (4);
    descriptionEditor.setBounds (center.removeFromTop (42));
    center.removeFromTop (4);
    midiMappingEditor.setBounds (center.removeFromTop (42));
    center.removeFromTop (4);
    auto engineRow = center.removeFromTop (30);
    engineBox.setBounds (engineRow.removeFromLeft (engineRow.getWidth() / 2).reduced (0, 0));
    playbackBox.setBounds (engineRow);
    center.removeFromTop (6);
    waveform.setBounds (center.removeFromTop (140));
    center.removeFromTop (6);
    auto sampleSelectorRow = center.removeFromTop (28);
    sampleBox.setBounds (sampleSelectorRow.removeFromLeft (sampleSelectorRow.getWidth() - 190));
    sampleSelectorRow.removeFromLeft (4);
    addSampleButton.setBounds (sampleSelectorRow.removeFromLeft (90));
    sampleSelectorRow.removeFromLeft (4);
    removeSampleButton.setBounds (sampleSelectorRow);
    center.removeFromTop (6);
    auto adsrRow = center.removeFromTop (82);
    const auto adsrWidth = adsrRow.getWidth() / 4;
    layoutControl ("attack", adsrRow.removeFromLeft (adsrWidth));
    layoutControl ("decay", adsrRow.removeFromLeft (adsrWidth));
    layoutControl ("sustain", adsrRow.removeFromLeft (adsrWidth));
    layoutControl ("release", adsrRow);
    center.removeFromTop (4);
    auto sampleRow = center.removeFromTop (82);
    const auto sampleWidth = sampleRow.getWidth() / 4;
    layoutControl ("root_note", sampleRow.removeFromLeft (sampleWidth));
    layoutControl ("sample_volume", sampleRow.removeFromLeft (sampleWidth));
    layoutControl ("sample_pitch", sampleRow.removeFromLeft (sampleWidth));
    layoutControl ("sample_pan", sampleRow.removeFromLeft (sampleWidth));
    center.removeFromTop (4);
    auto toggleRow = center.removeFromTop (26);
    reverseButton.setBounds (toggleRow.removeFromLeft (100));
    toggleRow.removeFromLeft( 6);
    loopButton.setBounds (toggleRow.removeFromLeft (100));

    auto effects = effectsBounds.reduced (8);
    effectsTitle.setBounds (effects.removeFromTop (24));
    effects.removeFromTop (4);
    const std::vector<std::string> effectIds { "reverb", "delay", "chorus", "phaser", "flanger", "distortion",
                                                "eq_low", "eq_mid", "eq_high", "low_pass", "high_pass", "compressor" };
    const auto effectWidth = effects.getWidth() / 3;
    const auto effectHeight = 82;
    for (std::size_t i = 0; i < effectIds.size(); ++i)
    {
        const auto row = static_cast<int> (i / 3);
        const auto column = static_cast<int> (i % 3);
        layoutControl (effectIds[i], juce::Rectangle<int> (effects.getX() + column * effectWidth,
                                                           effects.getY() + row * effectHeight,
                                                           effectWidth, effectHeight));
    }
    effects.removeFromTop (8);
    logTitle.setBounds (effects.removeFromTop (22));
    logPanel.setBounds (effects.reduced (0, 2));

    auto footer = footerBounds.reduced (8);
    auto loadingRow = footer.removeFromTop (22);
    loadingLabel.setBounds (loadingRow.removeFromLeft (190));
    loadingRow.removeFromLeft (6);
    loadingBar.setBounds (loadingRow);
    footer.removeFromTop (4);
    auto saveRow = footer.removeFromTop (30);
    const std::vector<juce::TextButton*> saveButtons { &newPresetButton, &savePresetButton, &saveAsButton,
                                                        &duplicateButton, &deleteButton };
    const auto saveWidth = saveRow.getWidth() / static_cast<int> (saveButtons.size());
    for (auto* button : saveButtons) { button->setBounds (saveRow.removeFromLeft (saveWidth)); saveRow.removeFromLeft (4); }
    footer.removeFromTop (6);
    auto advanced = footer;
    const std::vector<std::string> advancedIds { "master_volume", "pitch_shift", "time_stretch", "start", "end", "loop_beats", "slice_count" };
    const auto advancedWidth = advanced.getWidth() / static_cast<int> (advancedIds.size());
    for (const auto& id : advancedIds)
    {
        layoutControl (id, advanced.removeFromLeft (advancedWidth));
        advanced.removeFromLeft (3);
    }
}
