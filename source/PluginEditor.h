#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "i18n/Localisation.h"

// Editor (stage 8, after the concept PNG). Shows real data only: without a
// signal or an analysis there are statuses, never placeholder numbers (A8, A10).
class MoonPhaseAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit MoonPhaseAudioProcessorEditor (MoonPhaseAudioProcessor&);
    ~MoonPhaseAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // persist = false: switch only this window (used by tests / snapshots).
    void setLanguage (moonphase::i18n::Lang lang, bool persist);

    // Refreshes everything immediately (normally done by a timer). For tests.
    void refreshNow() { refreshStatuses(); }

    // STEREO CORRECT unit shown in the per-band controls: 0..5 bands, 6 = L/R delay, -1 = none.
    void selectStereoUnit (int unit);
    int getSelectedStereoUnit() const noexcept { return selectedUnit; }

private:
    class MoonLookAndFeel;
    class CorrelationGraph;
    class Goniometer;
    class LevelMeters;
    class BandView;

    struct StatusRow
    {
        juce::Label name, value;
    };

    struct Tile
    {
        juce::Label name, value;
    };

    void timerCallback() override;
    void refreshTexts();
    void refreshStatuses();
    void refreshAnalysis();
    void refreshStereo();
    void refreshBandControls();
    void setStatus (StatusRow& row, moonphase::SignalStatus status);
    void layoutRow (StatusRow& row, juce::Rectangle<int> area, float scale);
    void showSizeMenu();
    int unitWithLargestCorrection() const;

    MoonPhaseAudioProcessor& processor;
    std::unique_ptr<MoonLookAndFeel> lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    moonphase::i18n::Lang lang = moonphase::i18n::Lang::En;
    bool sizeRestored = false;

    // ---- header / footer
    juce::TextButton languageButton, sizeButton, abButton;
    juce::ToggleButton bypassButton, originalButton, monoButton, deltaButton;
    juce::Label proofLabel;
    std::array<Tile, 4> tiles;           // correlation, mono, width, M/S
    juce::Label cpuLabel;

    // ---- TRACK ALIGN
    juce::ToggleButton trackAlignToggle, invertButton, followButton;
    juce::TextButton analyzeButton, applyButton;
    StatusRow taMainRow, taSidechainRow, taLatencyRow;
    StatusRow analysisRow, shiftRow, polarityRow, gainRow, stabilityRow, typeRow, currentRow;
    juce::Slider delaySlider, rotationSlider;
    juce::Label delayLabel, rotationLabel;
    std::unique_ptr<CorrelationGraph> graph;

    // ---- STEREO CORRECT
    juce::ToggleButton stereoToggle;
    juce::TextButton stereoAnalyzeButton, backToAutoButton, resetAllButton;
    StatusRow stereoRow, stereoAnalysisRow;
    std::unique_ptr<Goniometer> goniometer;
    std::unique_ptr<LevelMeters> meters;
    std::unique_ptr<BandView> bandView;
    juce::Slider amountSlider, widthSlider, balanceSlider, phaseSlider;
    juce::Label amountLabel, widthLabel, balanceLabel, phaseLabel, unitLabel, unitHint;
    int selectedUnit = -1;
    bool unitChosenByUser = false;

    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAttachment> taAttachment, scAttachment, bypassAttachment, originalAttachment, invertAttachment;
    std::unique_ptr<ButtonAttachment> monoAttachment, deltaAttachment, followAttachment;
    std::unique_ptr<SliderAttachment> delayAttachment, rotationAttachment, amountAttachment;
    std::unique_ptr<SliderAttachment> widthAttachment, balanceAttachment, phaseAttachment;

    juce::Rectangle<int> headerArea, trackAlignArea, stereoArea, footerArea, moonArea, resultsArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MoonPhaseAudioProcessorEditor)
};
