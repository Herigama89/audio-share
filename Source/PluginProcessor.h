#pragma once
#include <JuceHeader.h>
#include "SSLComp.h"
#include "Crossover.h"
#include "Meters.h"

namespace ids
{
    // master (SSL G bus model)
    inline const juce::String mThresh = "m_thresh", mRatio = "m_ratio", mAttack = "m_attack", mRelease = "m_release",
        mMakeup = "m_makeup", mMix = "m_mix", mBypass = "m_bypass", mAutoMk = "m_automakeup", mFast = "m_fastattack",
        mScOn = "m_sc_on", mScFreq = "m_sc_freq", mLink = "m_link", mOutput = "out_gain", mPower = "power";
    // multiband
    inline const juce::String mbOn = "mb_on", numBands = "mb_count";
    inline juce::String xover (int i) { return "xover" + juce::String (i + 1); }
    inline juce::String band (int b, const char* p) { return "b" + juce::String (b + 1) + "_" + p; }
}

class MultiMasterCompProcessor : public juce::AudioProcessor
{
public:
    static constexpr int kMaxBands = mmc::MultibandSplitter::kMaxBands;
    static constexpr int kDesignW = 1240, kDesignH = 640;

    MultiMasterCompProcessor();
    ~MultiMasterCompProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // ---- UI state kept in the plugin state (restored when the window reopens) ----
    juce::Point<int> getSavedEditorSize() const { return { editorW.load(), editorH.load() }; }
    void setSavedEditorSize (int w, int h) { editorW = w; editorH = h; }
    std::atomic<int> editorW { kDesignW }, editorH { kDesignH };
    std::atomic<int> selectedBand { 0 };
    std::atomic<int> analyzerMode { 0 };   // 0 = MultiMeter, 1 = Rack display
    std::atomic<int> meterSource { 0 };    // 0 = master GR, 1 = selected band GR

    // ---- band editing helpers (message thread) ----
    int  getNumBands() const;
    void addBandAt (float freqHz);
    void addBandInWidestGap();
    void removeBand (int bandIndex);
    float getCrossoverHz (int i) const;

    // ---- A/B compare ----
    void switchAB (int slot);
    int  getABSlot() const { return abSlot; }

    // ---- presets ----
    static juce::StringArray getPresetNames();
    void loadPreset (int index);
    int  currentPreset = 0;

    // ---- metering (audio -> UI) ----
    std::atomic<float> masterGrDb { 0 }, bandGrDb[kMaxBands] {};
    std::atomic<float> peakL { -100 }, peakR { -100 }, lufsM { -70 }, lufsS { -70 }, lufsI { -70 }, truePeakDb { -100 }, correlation { 0 };
    std::atomic<float> masterAutoMakeupDb { 0 };
    void resetIntegratedLoudness() { resetLufs = true; }

    // spectrum + goniometer sample FIFOs
    static constexpr int kFifoSize = 1 << 15;
    juce::AbstractFifo specFifo { kFifoSize }, gonioFifo { kFifoSize };
    std::vector<float> specBuf = std::vector<float> (kFifoSize), gonioL = std::vector<float> (kFifoSize), gonioR = std::vector<float> (kFifoSize);
    double getCurrentSampleRate() const { return sr.load(); }

private:
    void readParams();

    mmc::SSLComp master;
    std::array<mmc::SSLComp, kMaxBands> bandComp;
    mmc::MultibandSplitter splitter;
    mmc::LoudnessMeter lufs;
    mmc::TruePeak truePeak;
    mmc::Correlation corr;
    std::atomic<double> sr { 48000.0 };
    std::atomic<bool> resetLufs { false };

    juce::SmoothedValue<float> outGain, masterMix, mbMix;
    std::array<juce::SmoothedValue<float>, kMaxBands> bandMix, bandMakeup;
    float autoMkSmoothed = 0.0f;
    float peakHoldL = 0, peakHoldR = 0, tpHold = 0; int meterCounter = 0;

    juce::ValueTree abSlots[2];
    int abSlot = 0;

    std::atomic<float>* p (const juce::String& id) { return apvts.getRawParameterValue (id); }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MultiMasterCompProcessor)
};
