#pragma once

#include "M35VocalEngineProcessor.hpp"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

class M35LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    M35LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, const float rotaryStartAngle,
                           const float rotaryEndAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
};

class M35WaveformView final : public juce::Component
{
public:
    void setPeaks (std::vector<float> newPeaks);
    void paint (juce::Graphics&) override;
private:
    std::vector<float> peaks;
};

class M35VocalEngineEditor final : public juce::AudioProcessorEditor,
                                   private juce::ListBoxModel,
                                   private juce::Timer
{
public:
    explicit M35VocalEngineEditor (M35VocalEngineProcessor&);
    ~M35VocalEngineEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Control
    {
        juce::Slider slider;
        juce::Label label;
    };

    M35VocalEngineProcessor& processor;
    M35LookAndFeel lookAndFeel;
    juce::Component canvas;

    juce::Label browserTitle { "PRESET LIBRARY" };
    juce::Label presetCountLabel;
    juce::Label emptyLibraryLabel;
    juce::Label centerTitle { "VOICE / SAMPLE" };
    juce::Label effectsTitle { "EFFECTS / MIX" };
    juce::Label infoLabel;
    juce::Label statusLabel;
    juce::Label loadingLabel { "INITIALIZING LIBRARY" };
    juce::Label logTitle { "ACTIVITY / ERROR LOG" };
    double loadingProgress = -1.0;
    juce::ProgressBar loadingBar { loadingProgress };
    juce::TextEditor logPanel;
    juce::String lastLoggedError;
    juce::uint32 loadingStartedAt = 0;
    bool loadingTimeoutLogged = false;
    bool wasLoading = false;

    juce::TextEditor searchEditor;
    juce::TextEditor nameEditor;
    juce::TextEditor descriptionEditor;
    juce::TextEditor categoryNameEditor;
    juce::TextEditor midiMappingEditor;
    juce::ComboBox categoryBox;
    juce::ComboBox engineBox;
    juce::ComboBox playbackBox;
    juce::ComboBox sampleBox;
    juce::ListBox presetList;
    M35WaveformView waveform;

    juce::TextButton rescanButton { "RESCAN" };
    juce::TextButton importButton { "IMPORT NKA" };
    juce::TextButton importFolderButton { "IMPORT FOLDER" };
    juce::TextButton libraryButton { "LIBRARY" };
    juce::TextButton newCategoryButton { "NEW CATEGORY" };
    juce::TextButton favoriteButton { "FAVORITE" };
    juce::ToggleButton favoritesOnlyButton { "FAVORITES ONLY" };
    juce::TextButton deletePresetButton { "DELETE PRESET" };
    juce::TextButton newPresetButton { "NEW PRESET" };
    juce::TextButton savePresetButton { "SAVE PRESET" };
    juce::TextButton saveAsButton { "SAVE AS" };
    juce::TextButton duplicateButton { "DUPLICATE" };
    juce::TextButton deleteButton { "DELETE" };
    juce::TextButton addSampleButton { "ADD SAMPLE" };
    juce::TextButton removeSampleButton { "REMOVE SAMPLE" };
    juce::ToggleButton reverseButton { "REVERSE" };
    juce::ToggleButton loopButton { "LOOP" };

    std::map<std::string, std::unique_ptr<Control>> controls;
    std::map<std::string, std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::map<std::string, std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::map<std::string, std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;

    std::vector<m35::LibraryEntry> visibleEntries;
    std::uint64_t observedLibraryRevision = 0;
    int selectedRow = -1;
    m35::Preset preset;
    juce::String activeLibraryRoot;
    bool updating = false;
    bool uiInitialized = false;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::Rectangle<int> browserBounds;
    juce::Rectangle<int> centerBounds;
    juce::Rectangle<int> effectsBounds;
    juce::Rectangle<int> footerBounds;
    float uiScale = 0.75f;

    juce::Slider& addControl (const std::string& id, const juce::String& name, bool linear = false);
    juce::Label& addLabel (juce::Label& label);
    void layoutControl (const std::string& id, juce::Rectangle<int> bounds);
    double controlValue (const std::string& id) const;

    using LibraryOperation = std::function<void (m35::PresetLibrary&)>;
    using LibraryOperationCompletion = std::function<void (M35VocalEngineEditor&, const std::string&)>;
    using UiOperation = std::function<void (M35VocalEngineEditor&)>;

    void runLibraryOperation (LibraryOperation operation,
                              LibraryOperationCompletion completion = {});
    // Always returns from the current button callback before running the UI
    // operation. This is important for preset loads that notify the host.
    void runOnMessageThread (UiOperation operation);
    void initializeUI();
    void refreshBrowser();
    void refreshPreset (const m35::Preset&);
    bool syncPresetFromEditor();
    void selectRow (int row);
    void refreshAfterLibraryChange();
    juce::String importRoot() const;
    void showError (const juce::String& message);
    void appendLog (const juce::String& message);

    int getNumRows() override { return static_cast<int> (visibleEntries.size()); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { selectRow (row); }
    void returnKeyPressed (int row) override { selectRow (row); }
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (M35VocalEngineEditor)
};
