#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

namespace ui
{
    // ---------- shared look ----------
    struct Theme
    {
        static juce::Font orbitron (float h, bool bold = true);
        static juce::Font sans (float h, bool bold = false);
        static juce::Font mono (float h);
        static const juce::Colour cyan, cyanCore, amber, amberCore, purple, purpleCore, text, textDim, panel, display;
        static juce::Colour bandColour (int i);
    };

    // Knob: optional photographed knob image + our own neon pointer (only the line rotates).
    class NeonKnob : public juce::Slider
    {
    public:
        NeonKnob();
        juce::Image image;                       // empty = knob is part of the background picture
        juce::Point<float> pivot { 0.5f, 0.5f }; // pivot as fraction of bounds
        float innerR = 4.0f, outerR = 21.0f, lineW = 3.5f;
        juce::Colour core = Theme::cyanCore, glow = Theme::cyan;
        std::vector<float> stepAngles;           // degrees for stepped (choice) knobs, optional
        std::function<juce::String (double)> formatter;
        juce::String formatValue() { return formatter ? formatter (getValue()) : getTextFromValue (getValue()); }
        void paint (juce::Graphics&) override;
    };

    // Transparent hit area over a button that is part of the picture; glows when on.
    class GlowButton : public juce::Button
    {
    public:
        GlowButton (const juce::String& name, juce::Colour c) : juce::Button (name), colour (c) { setClickingTogglesState (true); }
        juce::Colour colour;
        bool drawLabel = false;        // for buttons we draw ourselves (not in the picture)
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };

    // GR VU meter drawn inside the photographed VU window.
    class VuMeter : public juce::Component
    {
    public:
        void setGr (float grDb, const juce::String& src) { target = grDb; source = src; }
        void tick();
        void paint (juce::Graphics&) override;
    private:
        float target = 0, shown = 0; juce::String source { "MASTER BUS" };
        static float angleFor (float gr);
    };

    class BandDisplay;
}

class MultiMasterCompEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MultiMasterCompEditor (MultiMasterCompProcessor&);
    ~MultiMasterCompEditor() override;
    void paint (juce::Graphics&) override {}
    void resized() override;

    MultiMasterCompProcessor& proc;
    void selectBand (int b);

private:
    void timerCallback() override;
    void rebindBandKnobs();

    struct Canvas : public juce::Component
    {
        explicit Canvas (MultiMasterCompEditor& e) : ed (e) {}
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        MultiMasterCompEditor& ed;
    };
    Canvas canvas { *this };

    juce::Image imgTop, imgRailL, imgRailR, imgBottom, imgKnobC, imgKnobA, imgLogo, imgEmblem;

    // plugin bar
    juce::ComboBox presetBox, zoomBox;
    juce::TextButton btnA { "A" }, btnB { "B" }, btnPower { "POWER" };

    // master (top unit)
    ui::NeonKnob mThresh, mRatio, mAttack, mRelease, mMakeup;
    std::unique_ptr<ui::GlowButton> bSelect, bBypass, bLink, bMeter, bAutoMk, bAutoRel, bFast, bDyn, bSc;
    ui::VuMeter vu;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> masterAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAtt;

    // band unit
    ui::NeonKnob bk[6];
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> bandAtt;
    std::unique_ptr<ui::GlowButton> bSolo, bBandByp;
    juce::TextButton bRemove { juce::String (juce::CharPointer_UTF8 ("\xc3\x97")) }, bAdd { "+ BAND" }, bModeMM { "MULTIMETER" }, bModeRack { "RACK" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloAtt, bandBypAtt;
    std::unique_ptr<ui::BandDisplay> display;
    int boundBand = -1, lastNumBands = -1, prevReleaseChoice = 3;
    bool sizeReady = false;
    float ledLevel = 0.0f, ledTarget = 0.0f;
    juce::String lastReadouts;
    void updateZoomBox();

    friend struct Canvas;
    friend class ui::BandDisplay;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MultiMasterCompEditor)
};
