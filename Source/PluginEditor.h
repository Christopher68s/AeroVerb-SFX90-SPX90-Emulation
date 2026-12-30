#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include <array>

namespace aero_ui {
inline constexpr int kRackWidth = 1170;
inline constexpr int kRackHeight = 214;
inline constexpr int kDrawerHeight = 390;
}

class AeroHardwareLookAndFeel : public juce::LookAndFeel_V4 {
public:
    AeroHardwareLookAndFeel();

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;

    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;
};

class AeroFX90AudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer {
public:
    explicit AeroFX90AudioProcessorEditor(AeroFX90AudioProcessor&);
    ~AeroFX90AudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void toggleModernView();
    void syncProgramKnobsFromProcessor();
    void blinkTitleCursor(std::string& line) const;
    void dimChainKeys();

    void drawRackFaceplate(juce::Graphics& g, juce::Rectangle<int> bounds);
    void renderStaticRackFaceplate(juce::Graphics& g, juce::Rectangle<int> bounds);
    void drawAeroVerbDsx90Badge(juce::Graphics& g, juce::Rectangle<float> badgeArea);
    void drawSevenSegmentDisplay(juce::Graphics& g, juce::Rectangle<float> area, int number,
                                 bool flashOff, bool powerOn);
    void drawSlantedSevenSegmentDigit(juce::Graphics& g, juce::Rectangle<float> digitRect,
                                      int digit, bool lit, bool blankIfOff);
    void drawDotMatrixLcd(juce::Graphics& g, juce::Rectangle<float> lcdBounds,
                          const std::string& line1, const std::string& line2, bool powerOn);
    void drawLedMeterLadder(juce::Graphics& g, juce::Rectangle<float> meterBounds,
                            float peakLevel, bool overflow, bool powerOn);
    void drawManufacturerBadge(juce::Graphics& g, juce::Rectangle<float> area);
    void drawModernDrawerBackground(juce::Graphics& g, juce::Rectangle<int> drawerBounds);

    AeroFX90AudioProcessor& audioProcessor;
    AeroHardwareLookAndFeel hardwareLnf_;

    bool showModernView_ = false;
    float drawerAnimProgress_ = 0.0f; // 0.0 = closed, 1.0 = open
    bool unitPowerOn_ = true;
    int blinkCounter_ = 0;
    int lastSyncedSlot_ = -1;
    aero::AlgorithmType lastSyncedAlg_ = aero::AlgorithmType::Count;

    // --- 1U Hardware Rack Controls (Matching SPX90 Front Panel Reference) ---
    juce::TextButton powerBtn_{""};
    juce::Slider inputLevelSlider_;

    // Cluster 1: PARAMETER | UP/DOWN | BALANCE
    juce::TextButton paramBtn_{"PARAMETER"};
    juce::TextButton valUpBtn_{"UP"};
    juce::TextButton valDownBtn_{"DOWN"};
    juce::TextButton balanceBtn_{"BALANCE"};

    // Cluster 2: STORE | UP/DOWN | RECALL
    juce::TextButton storeBtn_{"STORE"};
    juce::TextButton memUpBtn_{"UP"};
    juce::TextButton memDownBtn_{"DOWN"};
    juce::TextButton recallBtn_{"RECALL"};

    // Cluster 3: UTILITY | FOOT TRIGGER / BYPASS
    juce::TextButton utilityBtn_{"UTILITY"};
    juce::TextButton midiTrigBtn_{"TRIGGER"};
    juce::TextButton bypassBtn_{"BYPASS"};

    // Drawer Toggle
    juce::TextButton modernViewToggleBtn_{"ALL CONTROLS ▼"};

    // --- Modern Studio View Controls ---
    juce::ComboBox presetSelector_;
    std::array<juce::Slider, aero::kMaxProgramParams> progParamSliders_;
    std::array<juce::Label, aero::kMaxProgramParams> progParamLabels_;

    // Settings with a few fixed choices are shown as a stack of switches instead of a knob.
    static constexpr int kMaxSwitchChoices = 4;
    std::array<std::array<juce::TextButton, kMaxSwitchChoices>, aero::kMaxProgramParams> progParamSwitches_;
    std::array<int, aero::kMaxProgramParams> slotChoices_{}; // 0 = knob
    std::array<bool, aero::kMaxProgramParams> slotActive_{};
    void showSwitchValue(int slot, float value);
    bool hostShowsProgramList() const {
        return audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_VST3;
    }

    juce::Slider modernBalanceSlider_;
    juce::Label modernBalanceLabel_;
    juce::Slider modernOutLevelSlider_;
    juce::Label modernOutLevelLabel_;

    juce::ComboBox ramModelCombo_;
    juce::Slider converterDriveSlider_;
    juce::Label converterDriveLabel_;

    // Multi-Chain Controls
    juce::TextButton multiChainToggle_{"CHAIN MODE"};
    juce::TextButton chainModToggle_{"SYMPHONIC"};
    juce::TextButton chainPitchToggle_{"PITCH C"};
    juce::TextButton chainDelayToggle_{"ECHO"};
    juce::TextButton chainReverbToggle_{"HALL REVERB"};

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttachment> inputLevelAtt_;
    std::unique_ptr<SliderAttachment> balanceAtt_;
    std::unique_ptr<SliderAttachment> outLevelAtt_;
    std::unique_ptr<ComboBoxAttachment> ramModelAtt_;
    std::unique_ptr<SliderAttachment> converterDriveAtt_;
    std::unique_ptr<ButtonAttachment> multiChainAtt_;
    std::unique_ptr<ButtonAttachment> chainModAtt_;
    std::unique_ptr<ButtonAttachment> chainPitchAtt_;
    std::unique_ptr<ButtonAttachment> chainDelayAtt_;
    std::unique_ptr<ButtonAttachment> chainReverbAtt_;

    // Cached layout areas for painting
    juce::Rectangle<int> rackArea_;
    juce::Rectangle<float> displayWindowArea_;
    juce::Rectangle<float> badgeArea_;
    juce::Rectangle<float> meterArea_;
    juce::Rectangle<float> sevenSegArea_;
    juce::Rectangle<float> lcdArea_;
    juce::Rectangle<float> manufacturerBadgeArea_;
    juce::Rectangle<int> modernArea_;

    juce::Typeface::Ptr juraRegularTypeface_;
    juce::Typeface::Ptr juraSemiBoldTypeface_;

    juce::Image cachedFaceplate_;
    float cachedFaceplateScale_ = 0.0f;

    // Dirty-tracking state for 60Hz timerCallback
    std::string lastLcdLine1_;
    std::string lastLcdLine2_;
    int lastDispSlot_ = -1;
    bool lastFlashOff_ = false;
    int lastMeterMask_ = -1;
    bool lastOverflow_ = false;
    bool lastPowerOn_ = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AeroFX90AudioProcessorEditor)
};

// Scales the fixed-size rack panel to whatever space a touch screen or AUv3 host gives it.
class AeroScaledEditor : public juce::AudioProcessorEditor {
public:
    explicit AeroScaledEditor(AeroFX90AudioProcessor&);

    void paint(juce::Graphics&) override;
    void resized() override;
    void childBoundsChanged(juce::Component*) override;

private:
    AeroFX90AudioProcessorEditor panel_;
};
