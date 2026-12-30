#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "UI/JuraFontData.h"
#include <cmath>
#include <algorithm>
#include <cctype>

namespace {

// 5x7 dot-matrix character bitmap (7 rows, each 5 bits wide: bit 4 = left col, bit 0 = right col)
struct Glyph5x7 {
    uint8_t rows[7];
};

Glyph5x7 get5x7Glyph(char ch) {
    switch (ch) {
        case 'A': return {{0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}};
        case 'B': return {{0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}};
        case 'C': return {{0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}};
        case 'D': return {{0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}};
        case 'E': return {{0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}};
        case 'F': return {{0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}};
        case 'G': return {{0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}};
        case 'H': return {{0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}};
        case 'I': return {{0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}};
        case 'J': return {{0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}};
        case 'K': return {{0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}};
        case 'L': return {{0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}};
        case 'M': return {{0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}};
        case 'N': return {{0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}};
        case 'O': return {{0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}};
        case 'P': return {{0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}};
        case 'Q': return {{0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}};
        case 'R': return {{0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}};
        case 'S': return {{0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}};
        case 'T': return {{0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}};
        case 'U': return {{0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}};
        case 'V': return {{0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}};
        case 'W': return {{0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}};
        case 'X': return {{0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}};
        case 'Y': return {{0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}};
        case 'Z': return {{0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}};

        // Lowercase units ('s', 'm', 'k', 'z', 'c', 'd', 'h')
        case 's': return {{0x00, 0x00, 0x0E, 0x10, 0x0E, 0x01, 0x1E}};
        case 'm': return {{0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11}};
        case 'k': return {{0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}};
        case 'z': return {{0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}};
        case 'c': return {{0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E}};
        case 'd': return {{0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F}};
        case 'h': return {{0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11}};

        // Digits 0..9
        case '0': return {{0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}};
        case '1': return {{0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}};
        case '2': return {{0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}};
        case '3': return {{0x1F, 0x02, 0x04, 0x06, 0x01, 0x11, 0x0E}};
        case '4': return {{0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}};
        case '5': return {{0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}};
        case '6': return {{0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}};
        case '7': return {{0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}};
        case '8': return {{0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}};
        case '9': return {{0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}};

        // Punctuation & symbols
        case '=': return {{0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}};
        case '-': return {{0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}};
        case '+': return {{0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}};
        case '.': return {{0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}};
        case ',': return {{0x00, 0x00, 0x00, 0x00, 0x06, 0x04, 0x08}};
        case '%': return {{0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}};
        case '/': return {{0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}};
        case '*': return {{0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}};
        case '_': return {{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}};
        case '&': return {{0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}};
        case '#': return {{0x0A, 0x1F, 0x0A, 0x0A, 0x1F, 0x0A, 0x00}};
        case '~': return {{0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00}};
        case '<': return {{0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}};
        case '>': return {{0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}};
        case '[': return {{0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}};
        case ']': return {{0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}};
        case '!': return {{0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}};
        case ' ':
        default:
            if (ch >= 'a' && ch <= 'z') {
                return get5x7Glyph(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
            }
            return {{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}};
    }
}

} // namespace

// ==============================================================================

AeroHardwareLookAndFeel::AeroHardwareLookAndFeel() {
    setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffa8ff20));
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff081404));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff244214));
    setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff0d1216));
    setColour(juce::ComboBox::textColourId, juce::Colour(0xffecf2f6));
    setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff2c3842));
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff10151a));
    setColour(juce::PopupMenu::textColourId, juce::Colour(0xffe2eaf0));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xffa8ff20));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(0xff080c10));
}

void AeroHardwareLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                               float sliderPos, float rotaryStartAngle,
                                               float rotaryEndAngle, juce::Slider& slider) {
    const float radius = static_cast<float>(juce::jmin(width / 2, height / 2)) - 8.0f;
    const float centreX = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
    const float centreY = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
    const float rx = centreX - radius;
    const float ry = centreY - radius;
    const float rw = radius * 2.0f;
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    // 11 white radial tick marks around perimeter (matching SPX90 INPUT knob)
    g.setColour(juce::Colour(0xffe8ecf0).withAlpha(slider.isEnabled() ? 1.0f : 0.3f));
    for (int i = 0; i <= 10; ++i) {
        float t = static_cast<float>(i) / 10.0f;
        float a = rotaryStartAngle + t * (rotaryEndAngle - rotaryStartAngle) - juce::MathConstants<float>::halfPi;
        float r1 = radius + 2.5f;
        float r2 = radius + 6.5f;
        g.drawLine(centreX + std::cos(a) * r1, centreY + std::sin(a) * r1,
                   centreX + std::cos(a) * r2, centreY + std::sin(a) * r2, 1.5f);
    }

    // Deep glossy drop shadow
    g.setColour(juce::Colours::black.withAlpha(0.82f));
    g.fillEllipse(rx + 2.0f, ry + 3.5f, rw, rw);

    // Anodized satin-gloss black outer skirt with top specular highlight
    juce::ColourGradient outerGrad(juce::Colour(0xff3e434c), centreX - radius * 0.6f, centreY - radius,
                                   juce::Colour(0xff0e1014), centreX + radius * 0.6f, centreY + radius, false);
    outerGrad.addColour(0.45, juce::Colour(0xff22262c));
    g.setGradientFill(outerGrad);
    g.fillEllipse(rx, ry, rw, rw);

    // Metallic rim highlight
    g.setColour(juce::Colour(0xff5a626e).withAlpha(0.75f));
    g.drawEllipse(rx, ry, rw, rw, 1.2f);

    // Glossy inner cap with specular dome reflection
    const float innerR = radius * 0.76f;
    juce::ColourGradient capGrad(juce::Colour(0xff323740), centreX, centreY - innerR,
                                 juce::Colour(0xff121418), centreX, centreY + innerR, false);
    capGrad.addColour(0.35, juce::Colour(0xff1e2228));
    g.setGradientFill(capGrad);
    g.fillEllipse(centreX - innerR, centreY - innerR, innerR * 2.0f, innerR * 2.0f);

    // Top glossy crescent reflection on knob cap
    juce::Path glossArc;
    glossArc.addArc(centreX - innerR * 0.82f, centreY - innerR * 0.85f,
                    innerR * 1.64f, innerR * 1.1f, -0.9f, 0.9f, true);
    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.strokePath(glossArc, juce::PathStrokeType(1.8f));

    g.setColour(juce::Colour(0xff0a0c0e));
    g.drawEllipse(centreX - innerR, centreY - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);

    // Crisp pointer line near outer edge
    juce::Path pointer;
    const float pLen = radius * 0.44f;
    const float pThick = 2.5f;
    pointer.addRoundedRectangle(-pThick * 0.5f, -radius + 2.0f, pThick, pLen, 1.0f);
    g.setColour(slider.isEnabled() ? juce::Colours::white : juce::Colour(0xff555a60));
    g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centreX, centreY));
}

void AeroHardwareLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                                   const juce::Colour& /*backgroundColour*/,
                                                   bool isHighlighted, bool isDown) {
    auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);

    // Deep recessed well around hardware keycap
    g.setColour(juce::Colour(0xff050608));
    g.fillRoundedRectangle(bounds.expanded(1.5f), 2.5f);

    // Satin-gloss sculpted keycap gradient
    juce::Colour topCol = juce::Colour(0xff383c44);
    juce::Colour midCol = juce::Colour(0xff23262b);
    juce::Colour botCol = juce::Colour(0xff16181c);

    if (isHighlighted) {
        topCol = topCol.brighter(0.10f);
        midCol = midCol.brighter(0.06f);
    }
    if (isDown) {
        std::swap(topCol, botCol);
        bounds.translate(0.0f, 1.0f);
    }

    juce::ColourGradient btnGrad(topCol, bounds.getX(), bounds.getY(),
                                 botCol, bounds.getX(), bounds.getBottom(), false);
    btnGrad.addColour(0.32, midCol);
    g.setGradientFill(btnGrad);
    g.fillRoundedRectangle(bounds, 2.0f);

    // Glossy top-half sheen overlay (gives modern glossy hardware keycap feel)
    if (!isDown) {
        auto glossBand = bounds.withHeight(bounds.getHeight() * 0.42f).reduced(1.5f, 1.0f);
        juce::ColourGradient glossGrad(juce::Colours::white.withAlpha(0.14f), glossBand.getX(), glossBand.getY(),
                                       juce::Colours::white.withAlpha(0.01f), glossBand.getX(), glossBand.getBottom(), false);
        g.setGradientFill(glossGrad);
        g.fillRoundedRectangle(glossBand, 1.5f);
    }

    // Crisp top specular edge
    g.setColour(juce::Colours::white.withAlpha(isDown ? 0.05f : 0.22f));
    g.drawHorizontalLine(static_cast<int>(bounds.getY() + 1.0f), bounds.getX() + 2.0f, bounds.getRight() - 2.0f);

    // Keycap border
    g.setColour(juce::Colour(0xff454a54));
    g.drawRoundedRectangle(bounds, 2.0f, 1.0f);
}

void AeroHardwareLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                             bool /*isHighlighted*/, bool isDown) {
    auto b = button.getLocalBounds().toFloat();
    if (isDown) b.translate(0.0f, 1.0f);

    const juce::String txt = button.getButtonText();

    // Large hollow white triangle arrows for UP / DOWN buttons
    if (txt == "UP" || txt == "DOWN") {
        juce::Path tri;
        float cx = b.getCentreX();
        float cy = b.getCentreY();
        float w = std::min(b.getWidth(), b.getHeight()) * 0.48f;
        float h = w * 1.10f;
        if (txt == "UP") {
            tri.addTriangle(cx, cy - h * 0.5f, cx - w * 0.55f, cy + h * 0.5f, cx + w * 0.55f, cy + h * 0.5f);
        } else {
            tri.addTriangle(cx - w * 0.55f, cy - h * 0.5f, cx + w * 0.55f, cy - h * 0.5f, cx, cy + h * 0.5f);
        }
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.strokePath(tri, juce::PathStrokeType(2.2f), juce::AffineTransform::translation(0.0f, 1.0f));
        g.setColour(juce::Colour(0xfff0f4f8));
        g.strokePath(tri, juce::PathStrokeType(1.7f));
        return;
    }

    // Horizontal Ruby-Red LED lens bar on PARAMETER and BYPASS buttons
    const bool hasRedLedBar = txt.startsWith("PARAM") || (txt == "BYPASS") || button.getProperties().contains("ledBar");
    if (hasRedLedBar) {
        juce::Rectangle<float> ledRect(b.getCentreX() - 10.5f, b.getY() + 6.0f, 21.0f, 5.0f);
        bool lit = button.getToggleState();

        // Recessed dark bezel around LED lens
        g.setColour(juce::Colour(0xff090404));
        g.fillRoundedRectangle(ledRect.expanded(1.0f), 1.5f);

        if (lit) {
            // Outer red halo bloom
            g.setColour(juce::Colour(0xffff1a1a).withAlpha(0.42f));
            g.fillRoundedRectangle(ledRect.expanded(3.5f), 3.0f);
            g.setColour(juce::Colour(0xffff2e24));
            g.fillRoundedRectangle(ledRect, 1.0f);
            // White hot core highlight
            g.setColour(juce::Colour(0xffffb0a8).withAlpha(0.75f));
            g.fillRect(ledRect.reduced(3.0f, 1.6f));
        } else {
            g.setColour(juce::Colour(0xff4a1012));
            g.fillRoundedRectangle(ledRect, 1.0f);
            g.setColour(juce::Colours::white.withAlpha(0.15f));
            g.drawHorizontalLine(static_cast<int>(ledRect.getY() + 1.0f), ledRect.getX() + 2.0f, ledRect.getRight() - 2.0f);
        }
        b.removeFromTop(12.0f);
    }

    if (button.getProperties().contains("lamp")) {
        const juce::Rectangle<float> lamp(b.getX() + 8.0f, b.getCentreY() - 2.5f, 10.0f, 5.0f);
        g.setColour(juce::Colour(0xff090404));
        g.fillRoundedRectangle(lamp.expanded(1.0f), 1.5f);
        if (button.getToggleState()) {
            g.setColour(juce::Colour(0xffff1a1a).withAlpha(0.42f));
            g.fillRoundedRectangle(lamp.expanded(3.0f), 3.0f);
        }
        g.setColour(juce::Colour(button.getToggleState() ? 0xffff2e24 : 0xff4a1012));
        g.fillRoundedRectangle(lamp, 1.0f);
        b.removeFromLeft(18.0f);
    }

    auto font = juce::Font(juce::FontOptions(10.0f, juce::Font::bold));
    g.setFont(font);
    g.setColour(juce::Colour(0xfff0f4f8));
    g.drawFittedText(txt, b.toNearestInt().reduced(3, 2), juce::Justification::centred, 2);
}

// ==============================================================================

AeroFX90AudioProcessorEditor::AeroFX90AudioProcessorEditor(AeroFX90AudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p) {
    setLookAndFeel(&hardwareLnf_);

    juraRegularTypeface_ = juce::Typeface::createSystemTypefaceFor(
        aero::fonts::kJuraRegularTtf, sizeof(aero::fonts::kJuraRegularTtf));
    juraSemiBoldTypeface_ = juce::Typeface::createSystemTypefaceFor(
        aero::fonts::kJuraSemiBoldTtf, sizeof(aero::fonts::kJuraSemiBoldTtf));

    powerBtn_.setClickingTogglesState(true);
    powerBtn_.setToggleState(true, juce::dontSendNotification);
    powerBtn_.onClick = [this]() {
        unitPowerOn_ = powerBtn_.getToggleState();
        if (auto* byp = audioProcessor.apvts.getParameter("bypass")) {
            byp->setValueNotifyingHost(unitPowerOn_ ? 0.0f : 1.0f);
        }
        repaint();
    };
    addAndMakeVisible(powerBtn_);

    inputLevelSlider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    inputLevelSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible(inputLevelSlider_);
    inputLevelAtt_ = std::make_unique<SliderAttachment>(audioProcessor.apvts, "inputLevel", inputLevelSlider_);

    paramBtn_.onClick = [this]() { if (unitPowerOn_) { audioProcessor.pressParam(); repaint(); } };
    valUpBtn_.onClick = [this]() {
        if (!unitPowerOn_) return;
        bool shift = juce::ModifierKeys::currentModifiers.isShiftDown();
        audioProcessor.pressValueUp(shift);
        syncProgramKnobsFromProcessor();
        repaint();
    };
    valDownBtn_.onClick = [this]() {
        if (!unitPowerOn_) return;
        bool shift = juce::ModifierKeys::currentModifiers.isShiftDown();
        audioProcessor.pressValueDown(shift);
        syncProgramKnobsFromProcessor();
        repaint();
    };
    balanceBtn_.onClick = [this]() { if (unitPowerOn_) { audioProcessor.pressBalance(); repaint(); } };

    storeBtn_.onClick = [this]() { if (unitPowerOn_) { audioProcessor.pressStore(); repaint(); } };
    memUpBtn_.onClick = [this]() { if (unitPowerOn_) { audioProcessor.pressMemoryUp(); repaint(); } };
    memDownBtn_.onClick = [this]() { if (unitPowerOn_) { audioProcessor.pressMemoryDown(); repaint(); } };
    recallBtn_.onClick = [this]() {
        if (!unitPowerOn_) return;
        audioProcessor.pressRecall();
        syncProgramKnobsFromProcessor();
        repaint();
    };

    utilityBtn_.onClick = [this]() { if (unitPowerOn_) { audioProcessor.pressUtility(); repaint(); } };
    midiTrigBtn_.onClick = [this]() {
        if (!unitPowerOn_) return;
        audioProcessor.pressMidiTrigger();
        syncProgramKnobsFromProcessor();
        repaint();
    };
    bypassBtn_.onClick = [this]() { if (unitPowerOn_) { audioProcessor.pressBypass(); repaint(); } };

    for (auto* b : {&paramBtn_, &valUpBtn_, &valDownBtn_, &balanceBtn_,
                    &storeBtn_, &memUpBtn_, &memDownBtn_, &recallBtn_,
                    &utilityBtn_, &midiTrigBtn_, &bypassBtn_}) {
        addAndMakeVisible(*b);
    }
    // Memory UP/DOWN are not shown on the rack panel (programs are chosen from Studio View or MIDI)
    memUpBtn_.setVisible(false);
    memDownBtn_.setVisible(false);

    modernViewToggleBtn_.setButtonText(juce::CharPointer_UTF8("ALL CONTROLS \xe2\x96\xbc"));
    modernViewToggleBtn_.onClick = [this]() { toggleModernView(); };
    addAndMakeVisible(modernViewToggleBtn_);

    // --- Studio View Controls ---
    for (int i = 0; i < aero::kTotalMemorySlots; ++i) {
        presetSelector_.addItem(audioProcessor.getProgramName(i), i + 1);
    }
    presetSelector_.setSelectedId(audioProcessor.getActiveSlotIndex() + 1, juce::dontSendNotification);
    presetSelector_.onChange = [this]() {
        int idx = presetSelector_.getSelectedId() - 1;
        if (idx >= 0 && idx < aero::kTotalMemorySlots) {
            audioProcessor.recallSlotDirectly(idx);
            syncProgramKnobsFromProcessor();
            repaint();
        }
    };
    addAndMakeVisible(presetSelector_);

    for (int i = 0; i < aero::kMaxProgramParams; ++i) {
        auto& s = progParamSliders_[static_cast<size_t>(i)];
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 18);
        s.onValueChange = [this, i]() {
            audioProcessor.setActiveProgramParamValue(
                i, static_cast<float>(progParamSliders_[static_cast<size_t>(i)].getValue()));
            repaint();
        };
        addAndMakeVisible(s);

        for (int k = 0; k < kMaxSwitchChoices; ++k) {
            auto& b = progParamSwitches_[static_cast<size_t>(i)][static_cast<size_t>(k)];
            b.getProperties().set("lamp", true); // drawn by the hardware look and feel
            b.onClick = [this, i, k]() {
                const auto& m = audioProcessor.getCurrentParamMetas()[static_cast<size_t>(i)];
                const float value = m.minVal + static_cast<float>(k);
                audioProcessor.setActiveProgramParamValue(i, value);
                showSwitchValue(i, value);
                repaint();
            };
            addChildComponent(b);
        }

        auto& lbl = progParamLabels_[static_cast<size_t>(i)];
        lbl.setJustificationType(juce::Justification::centred);
        lbl.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        lbl.setColour(juce::Label::textColourId, juce::Colour(0xffedf2f7));
        addAndMakeVisible(lbl);
    }

    for (auto* sl : {&modernBalanceSlider_, &modernOutLevelSlider_}) {
        sl->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        sl->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 72, 18);
        sl->setTextValueSuffix(" %");
        addAndMakeVisible(*sl);
    }
    balanceAtt_ = std::make_unique<SliderAttachment>(audioProcessor.apvts, "balance", modernBalanceSlider_);
    outLevelAtt_ = std::make_unique<SliderAttachment>(audioProcessor.apvts, "outLevel", modernOutLevelSlider_);

    modernBalanceLabel_.setText("BALANCE", juce::dontSendNotification);
    modernBalanceLabel_.setJustificationType(juce::Justification::centred);
    modernBalanceLabel_.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    modernBalanceLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffedf2f7));
    addAndMakeVisible(modernBalanceLabel_);

    modernOutLevelLabel_.setText("OUTPUT LEVEL", juce::dontSendNotification);
    modernOutLevelLabel_.setJustificationType(juce::Justification::centred);
    modernOutLevelLabel_.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    modernOutLevelLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffedf2f7));
    addAndMakeVisible(modernOutLevelLabel_);


    ramModelCombo_.addItemList({"SPX90", "SPX90 II"}, 1);
    addAndMakeVisible(ramModelCombo_);
    ramModelAtt_ = std::make_unique<ComboBoxAttachment>(audioProcessor.apvts, "ramModel", ramModelCombo_);

    for (auto* sl : {&converterDriveSlider_}) {
        sl->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        sl->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
        addAndMakeVisible(*sl);
    }
    converterDriveSlider_.setTextValueSuffix(" dB");

    converterDriveAtt_ = std::make_unique<SliderAttachment>(audioProcessor.apvts, "converterDrive", converterDriveSlider_);

    converterDriveLabel_.setText("DRIVE", juce::dontSendNotification);
    for (auto* l : {&converterDriveLabel_}) {
        l->setJustificationType(juce::Justification::centred);
        l->setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        l->setColour(juce::Label::textColourId, juce::Colour(0xffedf2f7));
        addAndMakeVisible(*l);
    }

    for (auto* tb : {&multiChainToggle_, &chainModToggle_,
                     &chainPitchToggle_, &chainDelayToggle_, &chainReverbToggle_}) {
        tb->setClickingTogglesState(true);
        tb->getProperties().set("ledBar", true);
        addAndMakeVisible(*tb);
    }

    multiChainAtt_  = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "multiChain", multiChainToggle_);
    chainModAtt_    = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "chainMod", chainModToggle_);
    chainPitchAtt_  = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "chainPitch", chainPitchToggle_);
    chainDelayAtt_  = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "chainDelay", chainDelayToggle_);
    chainReverbAtt_ = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "chainReverb", chainReverbToggle_);

    setResizable(false, false);
    // Readouts and selectors use the unit's green-on-black display colours
    const juce::Colour lcdInk(0xffa8ff20), lcdBack(0xff081404), lcdEdge(0xff244214);
    for (int i = 0; i < getNumChildComponents(); ++i) {
        if (auto* sl = dynamic_cast<juce::Slider*>(getChildComponent(i))) {
            sl->setColour(juce::Slider::textBoxTextColourId, lcdInk);
            sl->setColour(juce::Slider::textBoxBackgroundColourId, lcdBack);
            sl->setColour(juce::Slider::textBoxOutlineColourId, lcdEdge);
        } else if (auto* box = dynamic_cast<juce::ComboBox*>(getChildComponent(i))) {
            box->setColour(juce::ComboBox::textColourId, lcdInk);
            box->setColour(juce::ComboBox::backgroundColourId, lcdBack);
            box->setColour(juce::ComboBox::outlineColourId, lcdEdge);
            box->setColour(juce::ComboBox::arrowColourId, lcdInk);
        }
    }

    setSize(aero_ui::kRackWidth, aero_ui::kRackHeight);

    syncProgramKnobsFromProcessor();
    paramBtn_.setToggleState(true, juce::dontSendNotification);
    startTimerHz(60);

    // Optional automated UI snapshot export for visual inspection
    auto snapDir = juce::SystemStats::getEnvironmentVariable("AEROFX90_SNAPSHOT_DIR", "");
    if (snapDir.isNotEmpty()) {
        juce::File outDir(snapDir);
        outDir.createDirectory();

        // 1. Collapsed Ultra-Sleek 1U Rack View (kRackWidth x kRackHeight)
        {
            juce::PNGImageFormat png;
            auto imgRack = createComponentSnapshot(getLocalBounds(), true, 1.5f);
            auto f = outDir.getChildFile("aero_fx90_rack_closed.png");
            f.deleteFile();
            juce::FileOutputStream fos(f);
            if (fos.openedOk()) png.writeImageToStream(imgRack, fos);
        }

        // 2. Central Display Window Close-Up (2x scale)
        {
            juce::PNGImageFormat png;
            auto imgDisp = createComponentSnapshot(displayWindowArea_.getSmallestIntegerContainer().expanded(14, 12), true, 2.0f);
            auto f = outDir.getChildFile("aero_fx90_display_closeup.png");
            f.deleteFile();
            juce::FileOutputStream fos(f);
            if (fos.openedOk()) png.writeImageToStream(imgDisp, fos);
        }

        // 3. Expanded Studio View (kRackWidth x kRackHeight + kDrawerHeight)
        {
            showModernView_ = true;
            drawerAnimProgress_ = 1.0f;
            modernViewToggleBtn_.setButtonText(juce::CharPointer_UTF8("ALL CONTROLS \xe2\x96\xb2"));
            setSize(aero_ui::kRackWidth, aero_ui::kRackHeight + aero_ui::kDrawerHeight);

            juce::PNGImageFormat png;
            auto imgStudio = createComponentSnapshot(getLocalBounds(), true, 1.5f);
            auto f = outDir.getChildFile("aero_fx90_studio_open.png");
            f.deleteFile();
            juce::FileOutputStream fos(f);
            if (fos.openedOk()) png.writeImageToStream(imgStudio, fos);

            showModernView_ = false;
            drawerAnimProgress_ = 0.0f;
            modernViewToggleBtn_.setButtonText(juce::CharPointer_UTF8("ALL CONTROLS \xe2\x96\xbc"));
            setSize(aero_ui::kRackWidth, aero_ui::kRackHeight);
        }

        if (auto* app = juce::JUCEApplicationBase::getInstance()) {
            app->systemRequestedQuit();
        }
    }
}

AeroFX90AudioProcessorEditor::~AeroFX90AudioProcessorEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void AeroFX90AudioProcessorEditor::toggleModernView() {
    showModernView_ = !showModernView_;
    modernViewToggleBtn_.setButtonText(
        juce::CharPointer_UTF8(showModernView_ ? "ALL CONTROLS \xe2\x96\xb2" : "ALL CONTROLS \xe2\x96\xbc"));
}

// The value at the top of a knob's travel. Times and frequencies cover huge ranges, so they
// are spread so that the everyday values get most of the dial.
static double knobMidPoint(const aero::ParamMeta& m) {
    const double lo = m.minVal, hi = m.maxVal;
    const double geometric = std::sqrt(std::max(lo, 1.0) * hi);
    switch (m.format) {
        case aero::ParamFormat::FloatMilliseconds:
            if (lo < 0.0) break;                          // trigger delay: centred on zero
            return hi > 1000.0 ? geometric : lo + (hi - lo) * 0.2;
        case aero::ParamFormat::FloatSeconds:
        case aero::ParamFormat::FloatHertz:
        case aero::ParamFormat::FilterHpf:
        case aero::ParamFormat::FilterLpf:
            return std::sqrt(lo * hi);
        default:
            break;
    }
    return 0.5 * (lo + hi);
}

void AeroFX90AudioProcessorEditor::showSwitchValue(int slot, float value) {
    const auto& m = audioProcessor.getCurrentParamMetas()[static_cast<size_t>(slot)];
    const int selected = static_cast<int>(std::round(value - m.minVal));
    for (int k = 0; k < kMaxSwitchChoices; ++k) {
        progParamSwitches_[static_cast<size_t>(slot)][static_cast<size_t>(k)].setToggleState(
            k == selected, juce::dontSendNotification);
    }
}

void AeroFX90AudioProcessorEditor::syncProgramKnobsFromProcessor() {
    const auto prog = audioProcessor.getCurrentActiveProgramCopy();
    const auto& metas = audioProcessor.getCurrentParamMetas();
    const auto ramModel = static_cast<aero::RamModel>(
        std::clamp(static_cast<int>(audioProcessor.apvts.getRawParameterValue("ramModel")->load()), 0, 1));

    presetSelector_.setSelectedId(audioProcessor.getActiveSlotIndex() + 1, juce::dontSendNotification);

    for (int i = 0; i < aero::kMaxProgramParams; ++i) {
        const auto& m = metas[static_cast<size_t>(i)];
        auto& sl = progParamSliders_[static_cast<size_t>(i)];
        auto& lb = progParamLabels_[static_cast<size_t>(i)];

        const bool isChoice = m.format == aero::ParamFormat::ErType || m.format == aero::ParamFormat::PanDirection ||
                              m.format == aero::ParamFormat::FreezeMode || m.format == aero::ParamFormat::OnOff;
        slotActive_[static_cast<size_t>(i)] = m.active;
        slotChoices_[static_cast<size_t>(i)] = (m.active && isChoice)
            ? std::min(kMaxSwitchChoices, static_cast<int>(std::round(m.maxVal - m.minVal)) + 1) : 0;

        if (m.active) {
            sl.setRange(m.minVal, m.maxVal, m.step);
            sl.setSkewFactor(1.0);
            sl.setSkewFactorFromMidPoint(knobMidPoint(m));
            sl.setValue(prog.params[static_cast<size_t>(i)], juce::dontSendNotification);
            sl.textFromValueFunction = [m, ramModel](double val) {
                return juce::String(aero::Spx90PresetDatabase::formatParamValue(static_cast<float>(val), m, ramModel));
            };
            sl.updateText();
            lb.setText(juce::String(m.name).toUpperCase(), juce::dontSendNotification);

            for (int k = 0; k < slotChoices_[static_cast<size_t>(i)]; ++k) {
                progParamSwitches_[static_cast<size_t>(i)][static_cast<size_t>(k)].setButtonText(
                    juce::String(aero::Spx90PresetDatabase::formatParamValue(m.minVal + static_cast<float>(k), m, ramModel)));
            }
            showSwitchValue(i, prog.params[static_cast<size_t>(i)]);
        }
    }
    resized(); // the row holds only this program's settings
    lastSyncedSlot_ = audioProcessor.getActiveSlotIndex();
    lastSyncedAlg_ = prog.algorithm;
}

void AeroFX90AudioProcessorEditor::blinkTitleCursor(std::string& line) const {
    const int cursor = audioProcessor.getTitleCursor();
    if (cursor >= 0 && cursor < static_cast<int>(line.size()) && (blinkCounter_ / 18) % 2 == 0)
        line[static_cast<size_t>(cursor)] = '_';
}

// The effect keys only do anything while CHAIN MODE is on, so they look inactive until then
void AeroFX90AudioProcessorEditor::dimChainKeys() {
    const float alpha = multiChainToggle_.getToggleState() ? 1.0f : 0.35f;
    for (auto* b : {&chainModToggle_, &chainPitchToggle_, &chainDelayToggle_, &chainReverbToggle_})
        b->setAlpha(alpha);
}

void AeroFX90AudioProcessorEditor::timerCallback() {
    ++blinkCounter_;
    dimChainKeys();

    const int slot = audioProcessor.getActiveSlotIndex();
    const auto slotName = audioProcessor.getProgramName(slot);
    if (presetSelector_.getItemText(slot) != slotName) {
        presetSelector_.changeItemText(slot + 1, slotName);
        if (presetSelector_.getSelectedId() == slot + 1)
            presetSelector_.setText(slotName, juce::dontSendNotification);
    }

    const float targetAnim = showModernView_ ? 1.0f : 0.0f;
    if (std::abs(drawerAnimProgress_ - targetAnim) > 0.001f) {
        const float step = 0.034f; // ~0.48s graceful glide at 60Hz
        if (drawerAnimProgress_ < targetAnim)
            drawerAnimProgress_ = std::min(1.0f, drawerAnimProgress_ + step);
        else
            drawerAnimProgress_ = std::max(0.0f, drawerAnimProgress_ - step);

        const float t = drawerAnimProgress_;
        const float eased = t * t * (3.0f - 2.0f * t);
        const int targetH = aero_ui::kRackHeight + static_cast<int>(std::round(eased * static_cast<float>(aero_ui::kDrawerHeight)));
        if (getHeight() != targetH) {
            setSize(getWidth(), targetH);
        }
    }

    const bool isBypass = audioProcessor.apvts.getRawParameterValue("bypass")->load(std::memory_order_relaxed) >= 0.5f;
    const bool wantBypassToggle = unitPowerOn_ && isBypass;
    if (bypassBtn_.getToggleState() != wantBypassToggle) {
        bypassBtn_.setToggleState(wantBypassToggle, juce::dontSendNotification);
    }

    const auto mode = audioProcessor.getPanelMode();
    const bool wantParamToggle = unitPowerOn_ &&
        (mode == AeroFX90AudioProcessor::PanelDisplayMode::ParamSelect ||
         mode == AeroFX90AudioProcessor::PanelDisplayMode::ProgramPlay);
    if (paramBtn_.getToggleState() != wantParamToggle) {
        paramBtn_.setToggleState(wantParamToggle, juce::dontSendNotification);
    }

    const auto prog = audioProcessor.getCurrentActiveProgramCopy();
    if (audioProcessor.getActiveSlotIndex() != lastSyncedSlot_ || prog.algorithm != lastSyncedAlg_) {
        syncProgramKnobsFromProcessor();
    } else if (showModernView_ || getHeight() > aero_ui::kRackHeight + 2) {
        for (int i = 0; i < aero::kMaxProgramParams; ++i) {
            auto& sl = progParamSliders_[static_cast<size_t>(i)];
            if (!sl.isMouseButtonDown()) {
                const double targetVal = static_cast<double>(prog.params[static_cast<size_t>(i)]);
                if (std::abs(sl.getValue() - targetVal) > 1e-4) {
                    sl.setValue(targetVal, juce::dontSendNotification);
                    sl.updateText();
                }
            }
            if (slotChoices_[static_cast<size_t>(i)] > 0)
                showSwitchValue(i, prog.params[static_cast<size_t>(i)]);
        }
    }

    // Dirty check for the central display window (LCD, 7-seg, LED meter ladder)
    std::string line1, line2;
    audioProcessor.getLcdLines(line1, line2);
    blinkTitleCursor(line1);

    const bool isPending = audioProcessor.isPreviewPending();
    const bool flashOff = isPending && ((blinkCounter_ / 12) % 2 == 1);
    const int displaySlotNum = (isPending ? audioProcessor.getPreviewSlotIndex()
                                          : audioProcessor.getActiveSlotIndex()) + 1;

    const float peak = audioProcessor.getPeakMeterLevel();
    const float db = (peak > 1e-5f) ? 20.0f * std::log10(peak) : -100.0f;
    static constexpr float kThresholds[7] = {0.0f, -3.0f, -6.0f, -10.0f, -15.0f, -20.0f, -30.0f};
    int meterMask = 0;
    for (int i = 0; i < 7; ++i) {
        if (db >= kThresholds[i]) meterMask |= (1 << i);
    }
    const bool overflow = audioProcessor.getOverflowLed();

    if (line1 != lastLcdLine1_ || line2 != lastLcdLine2_ ||
        displaySlotNum != lastDispSlot_ || flashOff != lastFlashOff_ ||
        meterMask != lastMeterMask_ || overflow != lastOverflow_ ||
        unitPowerOn_ != lastPowerOn_) {
        lastLcdLine1_ = line1;
        lastLcdLine2_ = line2;
        lastDispSlot_ = displaySlotNum;
        lastFlashOff_ = flashOff;
        lastMeterMask_ = meterMask;
        lastOverflow_ = overflow;
        lastPowerOn_ = unitPowerOn_;
        repaint(displayWindowArea_.toNearestInt().expanded(4));
    }
}

void AeroFX90AudioProcessorEditor::resized() {
    const int totalW = getWidth();
    constexpr int kRackHeight = aero_ui::kRackHeight;
    constexpr int kDrawerFullHeight = aero_ui::kDrawerHeight;

    rackArea_ = juce::Rectangle<int>(0, 0, totalW, kRackHeight);
    modernArea_ = juce::Rectangle<int>(0, kRackHeight, totalW, kDrawerFullHeight);

    // 1. Centre: recessed display window (unchanged size), centred across the panel
    const int winW = 700;
    const int winH = 136;
    const int winX = (totalW - winW) / 2;
    const int winY = 10;
    const int winCy = winY + winH / 2;
    displayWindowArea_ = juce::Rectangle<float>(static_cast<float>(winX), static_cast<float>(winY),
                                                static_cast<float>(winW), static_cast<float>(winH));

    badgeArea_ = juce::Rectangle<float>(displayWindowArea_.getX() + 18.0f,
                                        displayWindowArea_.getY() + 24.0f,
                                        134.0f, 84.0f);

    meterArea_ = juce::Rectangle<float>(displayWindowArea_.getX() + 164.0f,
                                        displayWindowArea_.getY() + 14.0f,
                                        46.0f, 108.0f);

    sevenSegArea_ = juce::Rectangle<float>(displayWindowArea_.getX() + 220.0f,
                                           displayWindowArea_.getY() + 14.0f,
                                           98.0f, 108.0f);

    // Wide 16x2 Dot-Matrix LCD (~4.7 : 1 aspect ratio matching original hardware LCD module)
    lcdArea_ = juce::Rectangle<float>(displayWindowArea_.getX() + 330.0f,
                                      displayWindowArea_.getY() + 31.0f,
                                      352.0f, 74.0f);

    // 2. Left bay: POWER switch & INPUT knob, manufacturer lockup along the bottom
    
    powerBtn_.setBounds(winX - 200, winCy - 21, 40, 42);
    inputLevelSlider_.setBounds(winX - 130, winCy - 31, 62, 62);
    manufacturerBadgeArea_ = juce::Rectangle<float>(24.0f,
                                                    static_cast<float>(winY + winH + 20), 180.0f, 32.0f);

    // 3. Right of the display: the two UP / DOWN pairs (parameter value, memory)
    const int bw = 46;
    const int bhStack = (winH - 2) / 2;   // two tall buttons spanning the display height
    const int zoneW = winX;                              // right zone mirrors the left zone
    const int arrowX = winX + winW + (zoneW - bw) / 2;
    valUpBtn_.setBounds(arrowX, winY, bw, bhStack);
    valDownBtn_.setBounds(arrowX, winY + winH - bhStack, bw, bhStack);
    memUpBtn_.setBounds(0, 0, 0, 0);
    memDownBtn_.setBounds(0, 0, 0, 0);

    // 4. Button row underneath the display, side by side
    const int rowY = winY + winH + 10;
    const int rowH = 44;
    const int slotW = winW / 7;
    int slot = 0;
    for (auto* b : {&paramBtn_, &balanceBtn_, &storeBtn_, &recallBtn_,
                    &utilityBtn_, &midiTrigBtn_, &bypassBtn_}) {
        b->setBounds(winX + slot * slotW + 3, rowY, slotW - 6, rowH);
        ++slot;
    }

    // 6. Studio View drawer button, bottom right
    modernViewToggleBtn_.setBounds(winX + winW + (zoneW - 104) / 2, rowY + (rowH - 28) / 2, 104, 28);

    // --- Studio Expansion Console View Layout ---
    const bool drawerVisible = (getHeight() > aero_ui::kRackHeight + 2 || showModernView_ || drawerAnimProgress_ > 0.001f);
    for (auto* c : {static_cast<juce::Component*>(&presetSelector_),
                    static_cast<juce::Component*>(&modernBalanceSlider_),
                    static_cast<juce::Component*>(&modernBalanceLabel_),
                    static_cast<juce::Component*>(&modernOutLevelSlider_),
                    static_cast<juce::Component*>(&modernOutLevelLabel_),
                    static_cast<juce::Component*>(&ramModelCombo_),
                    static_cast<juce::Component*>(&converterDriveSlider_),
                    static_cast<juce::Component*>(&converterDriveLabel_),
                    static_cast<juce::Component*>(&multiChainToggle_),
                    static_cast<juce::Component*>(&chainModToggle_),
                    static_cast<juce::Component*>(&chainPitchToggle_),
                    static_cast<juce::Component*>(&chainDelayToggle_),
                    static_cast<juce::Component*>(&chainReverbToggle_)}) {
        c->setVisible(drawerVisible);
    }
    if (hostShowsProgramList()) presetSelector_.setVisible(false);

    for (int i = 0; i < aero::kMaxProgramParams; ++i) {
        const auto n = static_cast<size_t>(i);
        progParamSliders_[n].setVisible(drawerVisible && slotActive_[n] && slotChoices_[n] == 0);
        progParamLabels_[n].setVisible(drawerVisible && slotActive_[n]);
        for (int k = 0; k < kMaxSwitchChoices; ++k)
            progParamSwitches_[n][static_cast<size_t>(k)].setVisible(drawerVisible && k < slotChoices_[n]);
    }

    auto modPad = modernArea_.reduced(24, 14);

    auto headerRow = modPad.removeFromTop(36);
    presetSelector_.setBounds(headerRow.getX() + 145, headerRow.getY() + 4, 250, 28);
    ramModelCombo_.setBounds(headerRow.getX() + 525, headerRow.getY() + 4, 200, 28);

    modPad.removeFromTop(10);

    auto knobRow = modPad.removeFromTop(154);
    const int numCols = aero::kMaxProgramParams + 2;   // program knobs, balance, output
    const int colW = knobRow.getWidth() / numCols;

    // Centre this program's settings, followed by balance and output level
    int used = 2;
    for (bool active : slotActive_) used += active ? 1 : 0;
    knobRow = knobRow.withSizeKeepingCentre(colW * used, knobRow.getHeight());

    for (int i = 0; i < aero::kMaxProgramParams; ++i) {
        const auto n = static_cast<size_t>(i);
        if (!slotActive_[n]) continue;
        auto cell = knobRow.removeFromLeft(colW).reduced(4, 4);
        progParamLabels_[n].setBounds(cell.removeFromTop(20));
        progParamSliders_[n].setBounds(cell);

        auto stack = cell.withSizeKeepingCentre(cell.getWidth(), slotChoices_[n] * 28);
        for (int k = 0; k < slotChoices_[n]; ++k)
            progParamSwitches_[n][static_cast<size_t>(k)].setBounds(stack.removeFromTop(28).reduced(2, 2));
    }

    auto balCell = knobRow.removeFromLeft(colW).reduced(4, 4);
    modernBalanceLabel_.setBounds(balCell.removeFromTop(20));
    modernBalanceSlider_.setBounds(balCell);

    auto outCell = knobRow.removeFromLeft(colW).reduced(4, 4);
    modernOutLevelLabel_.setBounds(outCell.removeFromTop(20));
    modernOutLevelSlider_.setBounds(outCell);

    modPad.removeFromTop(10);

    auto bottomRow = modPad;
    auto driveBox = bottomRow.removeFromLeft(220).reduced(12, 6);
    driveBox.removeFromTop(22);
    auto drvCell = driveBox.withSizeKeepingCentre(130, driveBox.getHeight());
    converterDriveLabel_.setBounds(drvCell.removeFromTop(18));
    converterDriveSlider_.setBounds(drvCell);

    bottomRow.removeFromLeft(16);
    auto chainBox = bottomRow.reduced(14, 6);
    chainBox.removeFromTop(22);

    // The master key stands apart on the left; the four effects it chains follow the divider
    const int keyW = (chainBox.getWidth() - 24) / 5;
    multiChainToggle_.setBounds(chainBox.getX() + 3, chainBox.getY() + 28, keyW - 6, 44);
    int key = 0;
    for (auto* b : {&chainModToggle_, &chainPitchToggle_, &chainDelayToggle_, &chainReverbToggle_}) {
        b->setBounds(chainBox.getX() + keyW + 24 + keyW * key++ + 3, chainBox.getY() + 28, keyW - 6, 44);
    }
    dimChainKeys();
}

void AeroFX90AudioProcessorEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xff08090c));
    if (getHeight() > aero_ui::kRackHeight + 2) {
        drawModernDrawerBackground(g, modernArea_);
        // Deep 3D shadow cast by the 1U rack unit onto the sliding Studio View drawer
        juce::ColourGradient lipShadow(juce::Colours::black.withAlpha(0.85f), 0.0f, static_cast<float>(aero_ui::kRackHeight),
                                       juce::Colours::transparentBlack, 0.0f, static_cast<float>(aero_ui::kRackHeight + 18), false);
        g.setGradientFill(lipShadow);
        g.fillRect(0, aero_ui::kRackHeight, getWidth(), 18);
    }
    drawRackFaceplate(g, rackArea_);
}

void AeroFX90AudioProcessorEditor::drawRackFaceplate(juce::Graphics& g, juce::Rectangle<int> bounds) {
    if (bounds.isEmpty()) return;

    const float currentScale = std::max(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int targetPxW = static_cast<int>(std::ceil(static_cast<float>(bounds.getWidth()) * currentScale));
    const int targetPxH = static_cast<int>(std::ceil(static_cast<float>(bounds.getHeight()) * currentScale));

    if (!cachedFaceplate_.isValid() ||
        cachedFaceplate_.getWidth() != targetPxW ||
        cachedFaceplate_.getHeight() != targetPxH ||
        std::abs(cachedFaceplateScale_ - currentScale) > 0.01f) {
        cachedFaceplate_ = juce::Image(juce::Image::ARGB, targetPxW, targetPxH, true);
        cachedFaceplateScale_ = currentScale;
        juce::Graphics imgG(cachedFaceplate_);
        imgG.addTransform(juce::AffineTransform::scale(currentScale));
        renderStaticRackFaceplate(imgG, bounds.withZeroOrigin());
    }

    g.drawImage(cachedFaceplate_, bounds.toFloat(), juce::RectanglePlacement::stretchToFit);

    // Dynamic Display Elements inside the recessed window
    // 2. Inside Window: 7-Bar Horizontal LED Meter Ladder (0, -3, -6, -10, -15, -20, -30)
    drawLedMeterLadder(g, meterArea_, audioProcessor.getPeakMeterLevel(),
                       audioProcessor.getOverflowLed(), unitPowerOn_);

    // 3. Inside Window: Slanted Red 7-Segment MEMORY Readout
    const bool isPending = audioProcessor.isPreviewPending();
    const bool flashOff = isPending && ((blinkCounter_ / 12) % 2 == 1);
    const int displaySlotNum = (isPending ? audioProcessor.getPreviewSlotIndex()
                                          : audioProcessor.getActiveSlotIndex()) + 1;
    drawSevenSegmentDisplay(g, sevenSegArea_, displaySlotNum, flashOff, unitPowerOn_);

    // 4. Inside Window Right: True 5x7 Pixel Bitmap Dot-Matrix LCD
    std::string line1, line2;
    audioProcessor.getLcdLines(line1, line2);
    blinkTitleCursor(line1);
    drawDotMatrixLcd(g, lcdArea_, line1, line2, unitPowerOn_);

    // 5. Smoked-Acrylic Specular Glass Reflection Overlay across the Display Window
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(displayWindowArea_.toNearestInt());

        // Top glossy acrylic reflection band + diagonal light sweep
        juce::Path glassSweep;
        glassSweep.startNewSubPath(displayWindowArea_.getX(), displayWindowArea_.getY());
        glassSweep.lineTo(displayWindowArea_.getRight(), displayWindowArea_.getY());
        glassSweep.lineTo(displayWindowArea_.getRight() - 95.0f, displayWindowArea_.getY() + 52.0f);
        glassSweep.lineTo(displayWindowArea_.getX(), displayWindowArea_.getY() + 26.0f);
        glassSweep.closeSubPath();

        juce::ColourGradient sweepGrad(juce::Colours::white.withAlpha(0.085f),
                                       displayWindowArea_.getX(), displayWindowArea_.getY(),
                                       juce::Colours::white.withAlpha(0.0f),
                                       displayWindowArea_.getX(), displayWindowArea_.getY() + 54.0f, false);
        g.setGradientFill(sweepGrad);
        g.fillPath(glassSweep);

        // Diagonal subtle glass streak on left and right
        juce::Path streak;
        float sx = displayWindowArea_.getX() + 185.0f;
        streak.startNewSubPath(sx, displayWindowArea_.getY());
        streak.lineTo(sx + 38.0f, displayWindowArea_.getY());
        streak.lineTo(sx - 24.0f, displayWindowArea_.getBottom());
        streak.lineTo(sx - 62.0f, displayWindowArea_.getBottom());
        streak.closeSubPath();
        g.setColour(juce::Colours::white.withAlpha(0.03f));
        g.fillPath(streak);
    }

    // Inner specular rim on smoked-glass window
    g.setColour(juce::Colours::white.withAlpha(0.16f));
    g.drawHorizontalLine(static_cast<int>(displayWindowArea_.getY() + 1.0f),
                         displayWindowArea_.getX() + 2.0f, displayWindowArea_.getRight() - 2.0f);
    g.setColour(juce::Colour(0xff383d46));
    g.drawRoundedRectangle(displayWindowArea_, 3.0f, 1.5f);
}

void AeroFX90AudioProcessorEditor::renderStaticRackFaceplate(juce::Graphics& g, juce::Rectangle<int> bounds) {
    auto fBounds = bounds.toFloat();

    // Rich Satin-Gloss Black Anodized 1U Rack Chassis with vertical sheen
    juce::ColourGradient chassisGrad(juce::Colour(0xff26252c), fBounds.getX(), fBounds.getY(),
                                     juce::Colour(0xff0e0d12), fBounds.getX(), fBounds.getBottom(), false);
    chassisGrad.addColour(0.14, juce::Colour(0xff2c2b33)); // Upper specular roll
    chassisGrad.addColour(0.50, juce::Colour(0xff18171d));
    chassisGrad.addColour(0.88, juce::Colour(0xff121116));
    g.setGradientFill(chassisGrad);
    g.fillRect(fBounds);

    // Subtle horizontal radial highlight across center of faceplate
    juce::ColourGradient centerSheen(juce::Colours::white.withAlpha(0.0f), fBounds.getX(), fBounds.getCentreY(),
                                     juce::Colours::white.withAlpha(0.0f), fBounds.getRight(), fBounds.getCentreY(), false);
    centerSheen.addColour(0.35, juce::Colours::white.withAlpha(0.035f));
    centerSheen.addColour(0.65, juce::Colours::white.withAlpha(0.025f));
    g.setGradientFill(centerSheen);
    g.fillRect(fBounds);

    // Fine anodized brushed metal grain
    g.setColour(juce::Colours::white.withAlpha(0.014f));
    for (int y = bounds.getY(); y < bounds.getBottom(); y += 2) {
        g.drawHorizontalLine(y, fBounds.getX(), fBounds.getRight());
    }

    // Top specular chrome/anodized bevel edge & bottom shadow edge
    g.setColour(juce::Colours::white.withAlpha(0.18f));
    g.drawHorizontalLine(bounds.getY() + 1, fBounds.getX(), fBounds.getRight());
    g.setColour(juce::Colours::black.withAlpha(0.8f));
    g.drawHorizontalLine(bounds.getBottom() - 1, fBounds.getX(), fBounds.getRight());

    // POWER silkscreen legends (POWER above, ON/OFF legend below)
    g.setColour(juce::Colour(0xffedf2f7));
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.drawText("POWER", powerBtn_.getX() - 8, powerBtn_.getY() - 17,
               powerBtn_.getWidth() + 16, 13, juce::Justification::centred);

    int pwrLegY = powerBtn_.getBottom() + 6;
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.drawRect(powerBtn_.getX() - 4, pwrLegY + 4, 7, 4, 1);
    g.drawText("ON/", powerBtn_.getX() + 5, pwrLegY, 24, 12, juce::Justification::centredLeft);
    g.fillRect(powerBtn_.getX() + 27, pwrLegY + 2, 6, 6);
    g.drawText("OFF", powerBtn_.getX() + 35, pwrLegY, 24, 12, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xffedf2f7));
    // INPUT silkscreen legend above & 0 / 10 below knob
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.drawText("INPUT", inputLevelSlider_.getX(), inputLevelSlider_.getY() - 18,
               inputLevelSlider_.getWidth(), 13, juce::Justification::centred);
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.drawText("0", inputLevelSlider_.getX() + 6, inputLevelSlider_.getBottom() - 2, 16, 12, juce::Justification::centred);
    g.drawText("10", inputLevelSlider_.getRight() - 22, inputLevelSlider_.getBottom() - 2, 20, 12, juce::Justification::centred);

    // =========================================================================
    // Center Recessed Glossy Smoked-Acrylic Display Window (Static Backdrop)
    // =========================================================================
    g.setColour(juce::Colour(0xff020304));
    g.fillRoundedRectangle(displayWindowArea_.expanded(3.0f), 4.0f);

    juce::ColourGradient glassBg(juce::Colour(0xff0b0d12), displayWindowArea_.getX(), displayWindowArea_.getY(),
                                 juce::Colour(0xff030406), displayWindowArea_.getX(), displayWindowArea_.getBottom(), false);
    glassBg.addColour(0.5, juce::Colour(0xff06080b));
    g.setGradientFill(glassBg);
    g.fillRoundedRectangle(displayWindowArea_, 3.0f);

    // 1. Inside Window Left: AeroVerb / DSX90 Badge
    drawAeroVerbDsx90Badge(g, badgeArea_);

    // 7. Far Right Recessed Metallic & Smoked-Enamel "Digital Symphony Instruments" Hardware Badge
    drawManufacturerBadge(g, manufacturerBadgeArea_);
}

void AeroFX90AudioProcessorEditor::drawManufacturerBadge(juce::Graphics& g, juce::Rectangle<float> area) {
    // Exact reproduction of the .mfr HTML/SVG/CSS lockup:
    // - Color: #d6d0c2
    // - Filter: drop-shadow(0 1px 0 rgba(255,255,255,.16)) drop-shadow(0 -1px 0 rgba(0,0,0,.7))
    // - .dsmark SVG: 32x32 (viewBox 0 0 64 64), opacity 0.5
    // - .rule: 1x28px, opacity 0.35
    // - .txt b: 600 10.5px 'Jura', letter-spacing 0.2em, margin-right -0.2em ("DIGITAL SYMPHONY")
    // - .txt i: 400 8.5px 'Jura', 11 spans ("I".."S") justify-content: space-between, opacity 0.85
    const juce::Colour baseCol(0xffd6d0c2);
    const float mfrX = area.getX();
    const float mfrY = area.getY();
    const float s = 32.0f / 64.0f; // 0.5f scale from viewBox 0 0 64 64 to 32x32px

    // 1. SVG .dsmark (width: 32px; height: 32px; opacity: 0.5)
    auto drawDsMarkPass = [&](float dx, float dy, juce::Colour col) {
        g.setColour(col);
        const float ox = mfrX + dx;
        const float oy = mfrY + dy;

        // <rect x="5" y="9" width="54" height="46" rx="6" stroke-width="2.4"/>
        juce::Path rectPath;
        rectPath.addRoundedRectangle(ox + 5.0f * s, oy + 9.0f * s, 54.0f * s, 46.0f * s, 6.0f * s);
        g.strokePath(rectPath, juce::PathStrokeType(2.4f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // <path d="M19 9V55M32 9V55M45 9V55" stroke-width="2"/>
        juce::Path linesPath;
        linesPath.startNewSubPath(ox + 19.0f * s, oy + 34.0f * s);
        linesPath.lineTo(ox + 19.0f * s, oy + 55.0f * s);
        linesPath.startNewSubPath(ox + 32.0f * s, oy + 9.0f * s);
        linesPath.lineTo(ox + 32.0f * s, oy + 55.0f * s);
        linesPath.startNewSubPath(ox + 45.0f * s, oy + 34.0f * s);
        linesPath.lineTo(ox + 45.0f * s, oy + 55.0f * s);
        g.strokePath(linesPath, juce::PathStrokeType(2.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // <path d="M15.5 9V34H22.5V9Z M41.5 9V34H48.5V9Z" fill="currentColor" stroke="none"/>
        juce::Path blackKeys;
        blackKeys.addRectangle(ox + 15.5f * s, oy + 9.0f * s, 7.0f * s, 25.0f * s);
        blackKeys.addRectangle(ox + 41.5f * s, oy + 9.0f * s, 7.0f * s, 25.0f * s);
        g.fillPath(blackKeys);
    };

    constexpr float kIconAlpha = 0.50f;
    drawDsMarkPass(0.0f, -1.0f, juce::Colours::black.withAlpha(0.70f * kIconAlpha));
    drawDsMarkPass(0.0f,  1.0f, juce::Colours::white.withAlpha(0.16f * kIconAlpha));
    drawDsMarkPass(0.0f,  0.0f, baseCol.withAlpha(kIconAlpha));

    // 2. Vertical Rule .rule (gap: 11px; width: 1px; height: 28px; opacity: 0.35)
    const float ruleX = mfrX + 32.0f + 11.0f;
    const float ruleY = mfrY + (32.0f - 28.0f) * 0.5f;
    constexpr float kRuleAlpha = 0.35f;
    g.setColour(juce::Colours::black.withAlpha(0.70f * kRuleAlpha));
    g.fillRect(ruleX, ruleY - 1.0f, 1.0f, 28.0f);
    g.setColour(juce::Colours::white.withAlpha(0.16f * kRuleAlpha));
    g.fillRect(ruleX, ruleY + 1.0f, 1.0f, 28.0f);
    g.setColour(baseCol.withAlpha(kRuleAlpha));
    g.fillRect(ruleX, ruleY, 1.0f, 28.0f);

    // 3. Text Block .txt (gap: 11px; flex-direction: column; gap: 3px; text-transform: uppercase)
    const float txtX = ruleX + 1.0f + 11.0f;
    juce::Font fontB = juraSemiBoldTypeface_ != nullptr
        ? juce::Font(juce::FontOptions(juraSemiBoldTypeface_).withHeight(10.5f * 1.19f))
        : juce::Font(juce::FontOptions(10.5f * 1.19f, juce::Font::bold));
    juce::Font fontI = juraRegularTypeface_ != nullptr
        ? juce::Font(juce::FontOptions(juraRegularTypeface_).withHeight(8.5f * 1.19f))
        : juce::Font(juce::FontOptions(8.5f * 1.19f, juce::Font::plain));

    const float line1BaselineY = mfrY + 13.0f;
    const float line2BaselineY = mfrY + 24.5f;

    // Line 1: <b>DIGITAL SYMPHONY</b> (font: 600 10.5px 'Jura'; letter-spacing: .2em; margin-right: -.2em)
    const char* line1Str = "DIGITAL SYMPHONY";
    constexpr int kLine1Len = 16;
    constexpr float kLetterSpacingB = 0.2f * 10.5f; // 2.1px

    juce::GlyphArrangement gaB;
    float curX = txtX;
    for (int i = 0; i < kLine1Len; ++i) {
        juce::String chStr = juce::String::charToString(static_cast<juce::juce_wchar>(line1Str[i]));
        gaB.addLineOfText(fontB, chStr, curX, line1BaselineY);
        curX += juce::GlyphArrangement::getStringWidth(fontB, chStr) + ((i < kLine1Len - 1) ? kLetterSpacingB : 0.0f);
    }

    auto bBounds = gaB.getBoundingBox(0, -1, true);
    const float exactLeftEdge = bBounds.getX();
    const float exactRightEdge = bBounds.getRight();

    // Line 2: <i><span>I</span>...<span>S</span></i> (font: 400 8.5px 'Jura'; justify-content: space-between; opacity: .85)
    const char* line2Str = "INSTRUMENTS";
    constexpr int kLine2Len = 11;
    std::array<float, kLine2Len> spanAdv{};
    float sumSpanAdv = 0.0f;
    for (int i = 0; i < kLine2Len; ++i) {
        juce::String chStr = juce::String::charToString(static_cast<juce::juce_wchar>(line2Str[i]));
        spanAdv[static_cast<size_t>(i)] = juce::GlyphArrangement::getStringWidth(fontI, chStr);
        sumSpanAdv += spanAdv[static_cast<size_t>(i)];
    }

    juce::GlyphArrangement gaFirst, gaLast;
    gaFirst.addLineOfText(fontI, "I", 0.0f, line2BaselineY);
    gaLast.addLineOfText(fontI, "S", 0.0f, line2BaselineY);
    const float firstLeftInk = gaFirst.getBoundingBox(0, -1, true).getX();
    const float lastRightInk = gaLast.getBoundingBox(0, -1, true).getRight();

    const float startSpanX = exactLeftEdge - firstLeftInk;
    const float endSpanX = exactRightEdge - lastRightInk + spanAdv[kLine2Len - 1];
    const float flexContainerW = endSpanX - startSpanX;
    const float spaceBetweenGap = (flexContainerW - sumSpanAdv) / static_cast<float>(kLine2Len - 1);

    juce::GlyphArrangement gaI;
    float spanX = startSpanX;
    for (int i = 0; i < kLine2Len; ++i) {
        juce::String chStr = juce::String::charToString(static_cast<juce::juce_wchar>(line2Str[i]));
        gaI.addLineOfText(fontI, chStr, spanX, line2BaselineY);
        spanX += spanAdv[static_cast<size_t>(i)] + spaceBetweenGap;
    }

    juce::Path pathB, pathI;
    gaB.createPath(pathB);
    gaI.createPath(pathI);

    auto drawEngravedPath = [&](const juce::Path& p, float elemAlpha) {
        g.setColour(juce::Colours::black.withAlpha(0.70f * elemAlpha));
        g.fillPath(p, juce::AffineTransform::translation(0.0f, -1.0f));
        g.setColour(juce::Colours::white.withAlpha(0.16f * elemAlpha));
        g.fillPath(p, juce::AffineTransform::translation(0.0f, 1.0f));
        g.setColour(baseCol.withAlpha(elemAlpha));
        g.fillPath(p);
    };

    drawEngravedPath(pathB, 1.00f);
    drawEngravedPath(pathI, 0.85f);
}

void AeroFX90AudioProcessorEditor::drawAeroVerbDsx90Badge(juce::Graphics& g, juce::Rectangle<float> area) {
    // Top bold condensed white "AeroVerb" with subtle drop shadow
    g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)).withHorizontalScale(0.88f));
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawText("AeroVerb", static_cast<int>(area.getX() + 1), static_cast<int>(area.getY() + 7),
               static_cast<int>(area.getWidth()), 26, juce::Justification::centred);
    g.setColour(juce::Colour(0xfff4f8fc));
    g.drawText("AeroVerb", static_cast<int>(area.getX()), static_cast<int>(area.getY() + 6),
               static_cast<int>(area.getWidth()), 26, juce::Justification::centred);

    // Bottom cyan-teal double-line outlined geometric "DSX90" with subtle retro-fi neon bloom
    juce::Rectangle<float> sfxRect(area.getX(), area.getY() + 34.0f, area.getWidth(), 36.0f);
    juce::GlyphArrangement ga;
    auto sfxFont = juce::Font(juce::FontOptions(27.0f, juce::Font::bold)).withHorizontalScale(1.06f);
    ga.addFittedText(sfxFont, "DSX90", sfxRect.getX(), sfxRect.getY(),
                     sfxRect.getWidth(), sfxRect.getHeight(), juce::Justification::centred, 1);

    juce::Path textPath;
    ga.createPath(textPath);

    // Soft cyan-teal outer glow
    g.setColour(juce::Colour(0xff00d8ce).withAlpha(0.22f));
    g.strokePath(textPath, juce::PathStrokeType(4.5f));

    // Double-line retro geometric stroke
    g.setColour(juce::Colour(0xff00c8be));
    g.strokePath(textPath, juce::PathStrokeType(2.3f));
    g.setColour(juce::Colour(0xff05070a));
    g.fillPath(textPath);
    g.setColour(juce::Colour(0xff40f2e8));
    g.strokePath(textPath, juce::PathStrokeType(0.9f));
}

void AeroFX90AudioProcessorEditor::drawSevenSegmentDisplay(juce::Graphics& g,
                                                           juce::Rectangle<float> area,
                                                           int number,
                                                           bool flashOff,
                                                           bool powerOn) {
    int clamped = std::clamp(number, 1, 99);
    int tens = clamped / 10;
    int ones = clamped % 10;

    auto digitsArea = area.withTrimmedTop(12.0f).withTrimmedBottom(26.0f);
    float halfW = digitsArea.getWidth() * 0.5f;

    auto leftDigitRect  = digitsArea.removeFromLeft(halfW).reduced(5.0f, 4.0f);
    auto rightDigitRect = digitsArea.reduced(5.0f, 4.0f);

    drawSlantedSevenSegmentDigit(g, leftDigitRect, tens, powerOn && !flashOff && (tens > 0), true);
    drawSlantedSevenSegmentDigit(g, rightDigitRect, ones, powerOn && !flashOff, false);

    g.setColour(juce::Colour(0xffe6ecf2));
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.drawText("MEMORY", static_cast<int>(area.getX() + 2), static_cast<int>(area.getBottom() - 16),
               64, 12, juce::Justification::centredLeft);
}

void AeroFX90AudioProcessorEditor::drawSlantedSevenSegmentDigit(juce::Graphics& g,
                                                                juce::Rectangle<float> r,
                                                                int digit,
                                                                bool lit,
                                                                bool /*blankIfOff*/) {
    static constexpr uint8_t kSegTable[10] = {
        0b0111111, // 0
        0b0000110, // 1
        0b1011011, // 2
        0b1001111, // 3
        0b1100110, // 4
        0b1101101, // 5
        0b1111101, // 6
        0b0000111, // 7
        0b1111111, // 8
        0b1101111  // 9
    };
    uint8_t mask = (lit && digit >= 0 && digit <= 9) ? kSegTable[digit] : 0;

    const float x = r.getX();
    const float y = r.getY();
    const float w = r.getWidth();
    const float h = r.getHeight();
    const float t = 4.0f;

    std::array<juce::Rectangle<float>, 7> segs = {{
        {x + t,         y,              w - 2 * t, t},
        {x + w - t,     y + t,          t,         h * 0.5f - t},
        {x + w - t,     y + h * 0.5f,   t,         h * 0.5f - t},
        {x + t,         y + h - t,      w - 2 * t, t},
        {x,             y + h * 0.5f,   t,         h * 0.5f - t},
        {x,             y + t,          t,         h * 0.5f - t},
        {x + t,         y + h * 0.5f - t * 0.5f, w - 2 * t, t}
    }};

    auto slant = juce::AffineTransform::translation(-r.getCentreX(), -r.getCentreY())
                     .sheared(-0.12f, 0.0f)
                     .translated(r.getCentreX(), r.getCentreY());

    for (size_t i = 0; i < 7; ++i) {
        bool isOn = (mask & (1u << i)) != 0;
        juce::Path p;
        p.addRoundedRectangle(segs[i], 1.2f);
        p.applyTransform(slant);

        if (isOn) {
            // Soft red LED bloom behind lit segment
            g.setColour(juce::Colour(0xffff1818).withAlpha(0.38f));
            g.strokePath(p, juce::PathStrokeType(3.5f));
            g.setColour(juce::Colour(0xffff2b1e));
            g.fillPath(p);
            g.setColour(juce::Colour(0xffff9a90).withAlpha(0.65f));
            g.strokePath(p, juce::PathStrokeType(0.7f));
        } else {
            g.setColour(juce::Colour(0xff1a0709));
            g.fillPath(p);
        }
    }
}

void AeroFX90AudioProcessorEditor::drawDotMatrixLcd(juce::Graphics& g,
                                                    juce::Rectangle<float> lcdBounds,
                                                    const std::string& line1,
                                                    const std::string& line2,
                                                    bool powerOn) {
    // Recessed dark bezel around the LCD glass module
    g.setColour(juce::Colour(0xff040802));
    g.fillRoundedRectangle(lcdBounds.expanded(2.0f), 3.0f);

    // Rich negative olive-black backlit LCD screen gradient (with subtle center backlight glow)
    if (powerOn) {
        juce::ColourGradient lcdBg(juce::Colour(0xff0b1c04), lcdBounds.getX(), lcdBounds.getY(),
                                   juce::Colour(0xff091703), lcdBounds.getRight(), lcdBounds.getBottom(), false);
        lcdBg.addColour(0.55, juce::Colour(0xff122806));
        g.setGradientFill(lcdBg);
    } else {
        g.setColour(juce::Colour(0xff121512));
    }
    g.fillRoundedRectangle(lcdBounds, 2.5f);

    auto inner = lcdBounds.reduced(8.0f, 6.0f);
    const float cellW = inner.getWidth() / 16.0f;
    const float rowH  = inner.getHeight() * 0.5f;

    const juce::Colour unlitDotCol  = powerOn ? juce::Colour(0xff1f3d0c) : juce::Colour(0xff1a1d1a);
    const juce::Colour cursorRowCol = powerOn ? juce::Colour(0xff2d5413) : juce::Colour(0xff1a1d1a);
    const juce::Colour litDotCol    = juce::Colour(0xffadff1f);
    const juce::Colour litCoreCol   = juce::Colour(0xffd8ff7a);
    const juce::Colour litGlowCol   = juce::Colour(0xff84ff00).withAlpha(0.32f);

    // Enforce square dot pitch so every pixel in the 5x7 matrix is a crisp square
    const float dotPitch = std::min((cellW * 0.85f) / 5.0f, (rowH * 0.88f) / 8.4f);
    const float charAreaW = dotPitch * 5.0f;
    const float charAreaH = dotPitch * 8.2f;
    const float dotSize   = std::max(1.4f, dotPitch * 0.76f);

    auto renderRow = [&](const std::string& text, int rowIdx) {
        const float baseY = inner.getY() + rowIdx * rowH + (rowH - charAreaH) * 0.5f;
        for (int col = 0; col < 16; ++col) {
            const float baseX = inner.getX() + col * cellW + (cellW - charAreaW) * 0.5f;
            char ch = (col < static_cast<int>(text.size())) ? text[static_cast<size_t>(col)] : ' ';
            Glyph5x7 glyph = get5x7Glyph(ch);

            for (int r = 0; r < 7; ++r) {
                uint8_t rowBits = glyph.rows[r];
                float py = baseY + r * dotPitch;
                for (int dx = 0; dx < 5; ++dx) {
                    float px = baseX + dx * dotPitch;
                    bool isLit = powerOn && ((rowBits & (1u << (4 - dx))) != 0);
                    juce::Rectangle<float> dotRect(px, py, dotSize, dotSize);
                    if (isLit) {
                        g.setColour(litGlowCol);
                        g.fillRect(dotRect.expanded(0.75f));
                        g.setColour(litDotCol);
                        g.fillRect(dotRect);
                        g.setColour(litCoreCol);
                        g.fillRect(dotRect.reduced(0.45f));
                    } else {
                        g.setColour(unlitDotCol);
                        g.fillRect(dotRect);
                    }
                }
            }

            // 8th cursor underline dot row beneath each character cell
            float cursorY = baseY + 7.35f * dotPitch;
            g.setColour(cursorRowCol);
            for (int dx = 0; dx < 5; ++dx) {
                float px = baseX + dx * dotPitch;
                g.fillRect(px, cursorY, dotSize, dotSize * 0.70f);
            }
        }
    };

    renderRow(line1, 0);
    renderRow(line2, 1);

    // Glossy glass reflection overlay on the LCD module itself (matching close-up photo sheen!)
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(lcdBounds.toNearestInt());
        juce::Path lcdGloss;
        lcdGloss.startNewSubPath(lcdBounds.getRight() - 95.0f, lcdBounds.getY());
        lcdGloss.lineTo(lcdBounds.getRight(), lcdBounds.getY());
        lcdGloss.lineTo(lcdBounds.getRight(), lcdBounds.getBottom());
        lcdGloss.lineTo(lcdBounds.getRight() - 130.0f, lcdBounds.getBottom());
        lcdGloss.closeSubPath();

        juce::ColourGradient glossGrad(juce::Colours::white.withAlpha(0.075f),
                                       lcdBounds.getRight() - 110.0f, lcdBounds.getY(),
                                       juce::Colours::white.withAlpha(0.01f),
                                       lcdBounds.getRight(), lcdBounds.getBottom(), false);
        g.setGradientFill(glossGrad);
        g.fillPath(lcdGloss);
    }

    // Inner bevel shadow & outer metallic glass rim
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.drawRoundedRectangle(lcdBounds.reduced(0.8f), 2.5f, 1.5f);
    g.setColour(juce::Colour(0xff344e22));
    g.drawRoundedRectangle(lcdBounds, 2.5f, 1.2f);
}

void AeroFX90AudioProcessorEditor::drawLedMeterLadder(juce::Graphics& g,
                                                      juce::Rectangle<float> meterBounds,
                                                      float peakLevel,
                                                      bool overflow,
                                                      bool powerOn) {
    static const char* kLabels[7] = {"0", "-3", "-6", "-10", "-15", "-20", "-30"};
    static constexpr float kThresholds[7] = {0.92f, 0.70f, 0.50f, 0.31f, 0.17f, 0.09f, 0.02f};

    const float rowH = meterBounds.getHeight() / 7.0f;
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));

    for (int i = 0; i < 7; ++i) {
        float y = meterBounds.getY() + i * rowH;
        bool isLit = powerOn && ((i == 0) ? (overflow || peakLevel >= kThresholds[0])
                                          : (peakLevel >= kThresholds[i]));

        juce::Colour onCol = (i == 0) ? juce::Colour(0xffff2626)
                           : (i == 1) ? juce::Colour(0xffffa822)
                                      : juce::Colour(0xff18f028);
        juce::Colour offCol = juce::Colour(0xff383b40);

        juce::Rectangle<float> barRect(meterBounds.getX(), y + 3.0f, 16.0f, rowH - 6.0f);
        if (isLit) {
            g.setColour(onCol.withAlpha(0.35f));
            g.fillRoundedRectangle(barRect.expanded(2.0f), 1.5f);
            g.setColour(onCol);
            g.fillRect(barRect);
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.fillRect(barRect.reduced(3.0f, 2.0f));
        } else {
            g.setColour(offCol);
            g.fillRect(barRect);
        }

        g.setColour(juce::Colour(0xffe4eaf0));
        g.drawText(kLabels[i], static_cast<int>(meterBounds.getX() + 19.0f), static_cast<int>(y),
                   24, static_cast<int>(rowH), juce::Justification::centredLeft);
    }
}

void AeroFX90AudioProcessorEditor::drawModernDrawerBackground(juce::Graphics& g,
                                                              juce::Rectangle<int> drawerBounds) {
    auto b = drawerBounds.toFloat();

    // The same satin black anodised faceplate as the unit above
    juce::ColourGradient chassisGrad(juce::Colour(0xff26252c), b.getX(), b.getY(),
                                     juce::Colour(0xff0e0d12), b.getX(), b.getBottom(), false);
    chassisGrad.addColour(0.14, juce::Colour(0xff2c2b33));
    chassisGrad.addColour(0.50, juce::Colour(0xff18171d));
    chassisGrad.addColour(0.88, juce::Colour(0xff121116));
    g.setGradientFill(chassisGrad);
    g.fillRect(b);

    g.setColour(juce::Colours::white.withAlpha(0.014f));
    for (int y = drawerBounds.getY(); y < drawerBounds.getBottom(); y += 2) {
        g.drawHorizontalLine(y, b.getX(), b.getRight());
    }

    auto pad = drawerBounds.reduced(22, 12).toFloat();
    const juce::Colour silk(0xffedf2f7);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));

    // Silkscreen frame with its legend set into the top line
    auto section = [&g, silk](juce::Rectangle<float> r, const juce::String& title) {
        g.setColour(silk.withAlpha(0.28f));
        g.drawRoundedRectangle(r, 3.0f, 1.0f);
        if (title.isEmpty()) return;
        const float w = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), title) + 16.0f;
        const juce::Rectangle<float> tag(r.getX() + 14.0f, r.getY() - 7.0f, w, 14.0f);
        g.setColour(juce::Colour(0xff17161c));
        g.fillRect(tag);
        g.setColour(silk);
        g.drawText(title, tag, juce::Justification::centred);
    };

    // 1. Top Header Bar Bay
    auto headerRect = pad.removeFromTop(38.0f);
    section(headerRect, {});

    g.setColour(silk);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    if (!hostShowsProgramList())
        g.drawText("PROGRAM SELECT:", static_cast<int>(headerRect.getX() + 14), static_cast<int>(headerRect.getY()),
               130, static_cast<int>(headerRect.getHeight()), juce::Justification::centredLeft);
    g.drawText("MODEL:", static_cast<int>(headerRect.getX() + 405), static_cast<int>(headerRect.getY()),
               115, static_cast<int>(headerRect.getHeight()), juce::Justification::centredLeft);

    pad.removeFromTop(10.0f);

    // 2. Middle Parameter Rotary Bank Bay
    auto midRect = pad.removeFromTop(156.0f);
    section(midRect, "PARAMETER");

    pad.removeFromTop(10.0f);

    // 3. Bottom Split Bays: Converter Lab & Multi-Chain Matrix
    auto botLeft = pad.removeFromLeft(220.0f);
    pad.removeFromLeft(14.0f);
    auto botRight = pad;

    section(botLeft, "EXTRA: INPUT DRIVE");
    section(botRight, "MULTI-CHAIN (NOT ON THE ORIGINAL)");

    // Legend under the master key, and a divider between it and the effects it switches
    const auto master = multiChainToggle_.getBounds().toFloat();
    g.setColour(silk);
    g.drawText("OFF / ON", master.translated(0.0f, master.getHeight() + 3.0f).withHeight(14.0f), juce::Justification::centred);
    g.setColour(silk.withAlpha(0.28f));
    g.drawVerticalLine(static_cast<int>(master.getRight() + 14.0f), master.getY() - 8.0f, master.getBottom() + 18.0f);

}

AeroScaledEditor::AeroScaledEditor(AeroFX90AudioProcessor& p)
    : AudioProcessorEditor(&p), panel_(p) {
    addAndMakeVisible(panel_);
    setResizable(true, false);
    setSize(aero_ui::kRackWidth, aero_ui::kRackHeight + aero_ui::kDrawerHeight);
}

void AeroScaledEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black);
}

void AeroScaledEditor::resized() {
    const auto area = getLocalBounds().toFloat();
    const auto w = static_cast<float>(panel_.getWidth());
    const auto h = static_cast<float>(panel_.getHeight());
    if (area.isEmpty() || w <= 0.0f || h <= 0.0f) return;

    // Centre the panel, following its height as the Studio View drawer opens and closes.
    const float scale = std::min(area.getWidth() / w, area.getHeight() / h);
    panel_.setTransform(juce::AffineTransform::scale(scale).translated(
        (area.getWidth() - w * scale) * 0.5f, (area.getHeight() - h * scale) * 0.5f));
}

void AeroScaledEditor::childBoundsChanged(juce::Component*) {
    resized();
}
