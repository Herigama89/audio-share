#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

static const float kXoverDefaults[7] = { 120.f, 1200.f, 6000.f, 10000.f, 12000.f, 14000.f, 16000.f };

// Band threshold is shown as dBFS where compression starts; the SSL model's knob is derived from it.
static inline float bandThreshToSslKnob (float dbfs) { return (dbfs + 30.0f) / mmc::ssldata::kThrScale; }

APVTS::ParameterLayout MultiMasterCompProcessor::createLayout()
{
    using namespace juce;
    APVTS::ParameterLayout L;
    auto pct = AudioParameterFloatAttributes().withLabel ("%");
    auto db  = AudioParameterFloatAttributes().withLabel ("dB");

    // ---------- master bus compressor (SSL G model) ----------
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mThresh, 1 }, "Master Threshold", NormalisableRange<float> (-15.f, 15.f, 0.1f), 0.f, db));
    L.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::mRatio, 1 }, "Master Ratio", StringArray { "2:1", "4:1", "10:1" }, 1));
    L.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::mAttack, 1 }, "Master Attack", StringArray { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" }, 4));
    L.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::mRelease, 1 }, "Master Release", StringArray { "0.1 s", "0.3 s", "0.6 s", "1.2 s", "Auto" }, 4));
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mMakeup, 1 }, "Master Makeup", NormalisableRange<float> (0.f, 15.f, 0.1f), 0.f, db));
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mMix, 1 }, "Master Mix", NormalisableRange<float> (0.f, 100.f, 1.f), 100.f, pct));
    L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::mBypass, 1 }, "Master Bypass", false));
    L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::mAutoMk, 1 }, "Master Auto Makeup", false));
    L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::mFast, 1 }, "Master Fast Attack", false));
    L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::mScOn, 1 }, "Sidechain HPF On", false));
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mScFreq, 1 }, "Sidechain HPF", NormalisableRange<float> (20.f, 500.f, 1.f, 0.5f), 100.f, AudioParameterFloatAttributes().withLabel ("Hz")));
    L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::mLink, 1 }, "Link Band Thresholds", false));
    L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::mOutput, 1 }, "Output", NormalisableRange<float> (-12.f, 12.f, 0.1f), 0.f, db));
    L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::mPower, 1 }, "Power", true));

    // ---------- multiband ----------
    L.add (std::make_unique<AudioParameterBool> (ParameterID { ids::mbOn, 1 }, "Multiband On", true));
    L.add (std::make_unique<AudioParameterInt>  (ParameterID { ids::numBands, 1 }, "Band Count", 1, kMaxBands, 4));
    for (int i = 0; i < kMaxBands - 1; ++i)
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::xover (i), 1 }, "Crossover " + String (i + 1),
                    NormalisableRange<float> (20.f, 20000.f, 1.f, 0.25f), kXoverDefaults[i], AudioParameterFloatAttributes().withLabel ("Hz")));
    for (int b = 0; b < kMaxBands; ++b)
    {
        const String n = "Band " + String (b + 1) + " ";
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::band (b, "thresh"), 1 }, n + "Threshold", NormalisableRange<float> (-60.f, 0.f, 0.1f), -24.f, db));
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::band (b, "ratio"), 1 }, n + "Ratio", NormalisableRange<float> (1.f, 20.f, 0.01f, 0.4f), 2.f));
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::band (b, "attack"), 1 }, n + "Attack", NormalisableRange<float> (0.1f, 30.f, 0.01f, 0.3f), 10.f, AudioParameterFloatAttributes().withLabel ("ms")));
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::band (b, "release"), 1 }, n + "Release (top = Auto)", NormalisableRange<float> (0.05f, 1.6f, 0.001f, 0.4f), 0.3f, AudioParameterFloatAttributes().withLabel ("s")));
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::band (b, "mix"), 1 }, n + "Mix", NormalisableRange<float> (0.f, 100.f, 1.f), 100.f, pct));
        L.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::band (b, "makeup"), 1 }, n + "Makeup", NormalisableRange<float> (-12.f, 12.f, 0.1f), 0.f, db));
        L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::band (b, "solo"), 1 }, n + "Solo", false));
        L.add (std::make_unique<AudioParameterBool>  (ParameterID { ids::band (b, "bypass"), 1 }, n + "Bypass", false));
    }
    return L;
}

MultiMasterCompProcessor::MultiMasterCompProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MMC", createLayout())
{
}

bool MultiMasterCompProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return l.getMainInputChannelSet() == out;
}

void MultiMasterCompProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    master.prepare (sampleRate);
    for (auto& c : bandComp) c.prepare (sampleRate);
    splitter.prepare (sampleRate);
    lufs.prepare (sampleRate);
    corr.prepare (sampleRate);
    for (auto* s : { &outGain, &masterMix, &mbMix }) s->reset (sampleRate, 0.03);
    for (auto& s : bandMix) s.reset (sampleRate, 0.03);
    for (auto& s : bandMakeup) s.reset (sampleRate, 0.03);
    autoMkSmoothed = 0.0f;
    readParams();
}

int MultiMasterCompProcessor::getNumBands() const
{
    return (int) apvts.getRawParameterValue (ids::numBands)->load();
}

float MultiMasterCompProcessor::getCrossoverHz (int i) const
{
    return apvts.getRawParameterValue (ids::xover (i))->load();
}

void MultiMasterCompProcessor::readParams()
{
    // ---- master ----
    static const float atkMs[6] = { 0.1f, 0.3f, 1.f, 3.f, 10.f, 30.f };
    static const float relS[4]  = { 0.1f, 0.3f, 0.6f, 1.2f };
    static const float ratios[3] = { 2.f, 4.f, 10.f };
    const int ri = (int) p (ids::mRatio)->load(), ai = (int) p (ids::mAttack)->load(), li = (int) p (ids::mRelease)->load();
    const bool fast = p (ids::mFast)->load() > 0.5f;
    master.setParameters (p (ids::mThresh)->load(), ratios[juce::jlimit (0, 2, ri)],
                          fast ? 0.1f : atkMs[juce::jlimit (0, 5, ai)],
                          relS[juce::jlimit (0, 3, li)], li >= 4, p (ids::mMakeup)->load(),
                          p (ids::mScOn)->load() > 0.5f ? p (ids::mScFreq)->load() : 0.0f);
    masterMix.setTargetValue (p (ids::mMix)->load() * 0.01f);
    outGain.setTargetValue (juce::Decibels::decibelsToGain (p (ids::mOutput)->load()));
    mbMix.setTargetValue (p (ids::mbOn)->load() > 0.5f ? 1.0f : 0.0f);

    // ---- bands ----
    const int n = juce::jlimit (1, kMaxBands, getNumBands());
    float xo[kMaxBands - 1];
    float lo = 20.0f;
    for (int i = 0; i < n - 1; ++i)
    {
        float f = juce::jlimit (20.0f, 20000.0f, getCrossoverHz (i));
        f = std::max (f, lo * 1.06f);           // keep ascending, at least ~1/10 octave apart
        xo[i] = std::min (f, 20000.0f); lo = xo[i];
    }
    splitter.setCrossovers (xo, n);
    for (int b = 0; b < n; ++b)
    {
        const float rel = p (ids::band (b, "release"))->load();
        bandComp[(size_t) b].setParameters (bandThreshToSslKnob (p (ids::band (b, "thresh"))->load()),
                                            p (ids::band (b, "ratio"))->load(), p (ids::band (b, "attack"))->load(),
                                            std::min (rel, 1.2f), rel >= 1.5f, 0.0f, 0.0f);
        bandMix[(size_t) b].setTargetValue (p (ids::band (b, "mix"))->load() * 0.01f);
        bandMakeup[(size_t) b].setTargetValue (juce::Decibels::decibelsToGain (p (ids::band (b, "makeup"))->load()));
    }
}

void MultiMasterCompProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numCh = juce::jmin (2, buffer.getNumChannels()), N = buffer.getNumSamples();
    for (int c = numCh; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, N);
    readParams();

    if (resetLufs.exchange (false)) lufs.resetIntegrated();
    const bool power = p (ids::mPower)->load() > 0.5f;
    const bool masterOn = ! (p (ids::mBypass)->load() > 0.5f);
    const bool autoMk = p (ids::mAutoMk)->load() > 0.5f;
    const int n = splitter.numBands();
    bool solo[kMaxBands] {}, byp[kMaxBands] {}; bool anySolo = false;
    for (int b = 0; b < n; ++b)
    {
        solo[b] = p (ids::band (b, "solo"))->load() > 0.5f; anySolo |= solo[b];
        byp[b]  = p (ids::band (b, "bypass"))->load() > 0.5f;
    }

    float* L = buffer.getWritePointer (0);
    float* R = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
    float minBandGr[kMaxBands] {}; float minMasterGr = 0.0f;
    const float autoCoef = 1.0f - std::exp (-1.0f / (3.0f * (float) sr.load()));

    for (int i = 0; i < N; ++i)
    {
        const float inL = L[i], inR = R ? R[i] : inL;
        float l = inL, r = inR;
        if (power)
        {
            // ---- multiband (DYN EQ button = multiband on/off, smoothed) ----
            const float mbm = mbMix.getNextValue();
            if (mbm > 0.0f)
            {
                float bl[kMaxBands], br[kMaxBands];
                splitter.process (0, inL, bl);
                splitter.process (1, inR, br);
                float sl = 0, sr2 = 0;
                for (int b = 0; b < n; ++b)
                {
                    float g = bandComp[(size_t) b].processSidechain (bl[b], br[b]);
                    minBandGr[b] = std::min (minBandGr[b], bandComp[(size_t) b].getGainReductionDb());
                    const float mix = bandMix[(size_t) b].getNextValue(), mk = bandMakeup[(size_t) b].getNextValue();
                    if (byp[b]) g = 1.0f; else g = (1.0f - mix) + mix * g * mk;
                    if (anySolo && ! solo[b]) continue;
                    sl += bl[b] * g; sr2 += br[b] * g;
                }
                l = inL * (1.0f - mbm) + sl * mbm;
                r = inR * (1.0f - mbm) + sr2 * mbm;
            }
            else
            {
                for (int b = 0; b < n; ++b) { bandMix[(size_t) b].skip (1); bandMakeup[(size_t) b].skip (1); }
            }

            // ---- master bus compressor (SSL G model), fed from the multiband output ----
            const float mm = masterMix.getNextValue();
            if (masterOn)
            {
                float g = master.processSidechain (l, r);
                const float gr = master.getGainReductionDb();
                minMasterGr = std::min (minMasterGr, gr);
                autoMkSmoothed += autoCoef * (-gr - autoMkSmoothed);
                if (autoMk) g *= juce::Decibels::decibelsToGain (0.6f * autoMkSmoothed);
                const float wet = (1.0f - mm) + mm * g;
                l *= wet; r *= wet;
            }
            const float og = outGain.getNextValue();
            l *= og; r *= og;
        }
        L[i] = l; if (R) R[i] = r;

        // ---- metering ----
        lufs.push (l, r);
        corr.push (l, r);
        peakHoldL = std::max (peakHoldL, std::fabs (l));
        peakHoldR = std::max (peakHoldR, std::fabs (r));
        tpHold = std::max ({ tpHold, truePeak.push (0, l), truePeak.push (1, r) });
    }

    // publish meters
    masterGrDb = masterOn && power ? minMasterGr : 0.0f;
    masterAutoMakeupDb = autoMk ? 0.6f * autoMkSmoothed : 0.0f;
    for (int b = 0; b < kMaxBands; ++b) bandGrDb[b] = (b < n && power) ? minBandGr[b] : 0.0f;
    peakL = juce::Decibels::gainToDecibels (peakHoldL, -100.0f);
    peakR = juce::Decibels::gainToDecibels (peakHoldR, -100.0f);
    peakHoldL *= 0.5f; peakHoldR *= 0.5f;
    truePeakDb = std::max (truePeakDb.load() - 0.05f, juce::Decibels::gainToDecibels (tpHold, -100.0f)); tpHold = 0;
    lufsM = lufs.momentary; lufsS = lufs.shortTerm; lufsI = lufs.integrated;
    correlation = corr.value();

    // spectrum + goniometer FIFOs (dropped if the UI is not reading)
    {
        const auto mono = [&] (int idx) { return R ? 0.5f * (L[idx] + R[idx]) : L[idx]; };
        int s1, n1, s2, n2;
        specFifo.prepareToWrite (N, s1, n1, s2, n2);
        for (int k = 0; k < n1; ++k) specBuf[(size_t) (s1 + k)] = mono (k);
        for (int k = 0; k < n2; ++k) specBuf[(size_t) (s2 + k)] = mono (n1 + k);
        specFifo.finishedWrite (n1 + n2);
        gonioFifo.prepareToWrite (N, s1, n1, s2, n2);
        for (int k = 0; k < n1; ++k) { gonioL[(size_t) (s1 + k)] = L[k]; gonioR[(size_t) (s1 + k)] = R ? R[k] : L[k]; }
        for (int k = 0; k < n2; ++k) { gonioL[(size_t) (s2 + k)] = L[n1 + k]; gonioR[(size_t) (s2 + k)] = R ? R[n1 + k] : L[n1 + k]; }
        gonioFifo.finishedWrite (n1 + n2);
    }
}

// ---------------- band add / remove (message thread) ----------------
static void setParam (juce::AudioProcessorValueTreeState& s, const juce::String& id, float v)
{
    if (auto* prm = s.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        prm->endChangeGesture();
    }
}
static const char* kBandParams[] = { "thresh", "ratio", "attack", "release", "mix", "makeup", "solo", "bypass" };

void MultiMasterCompProcessor::addBandAt (float freqHz)
{
    const int n = getNumBands();
    if (n >= kMaxBands) return;
    std::vector<float> xo; for (int i = 0; i < n - 1; ++i) xo.push_back (getCrossoverHz (i));
    int k = 0; while (k < (int) xo.size() && xo[(size_t) k] < freqHz) ++k;        // new crossover index; band k splits
    const float loF = k > 0 ? xo[(size_t) k - 1] : 20.0f, hiF = k < (int) xo.size() ? xo[(size_t) k] : 20000.0f;
    if (freqHz < loF * 1.12f || freqHz > hiF / 1.12f) return;                    // too close to a neighbour
    // shift band parameters above band k up by one, new band k+1 copies band k
    for (int b = n - 1; b >= k; --b)
        for (auto* pn : kBandParams)
            setParam (apvts, ids::band (b + 1, pn), apvts.getRawParameterValue (ids::band (b, pn))->load());
    setParam (apvts, ids::band (k + 1, "solo"), 0.0f);
    xo.insert (xo.begin() + k, freqHz);
    for (int i = 0; i < (int) xo.size(); ++i) setParam (apvts, ids::xover (i), xo[(size_t) i]);
    setParam (apvts, ids::numBands, (float) (n + 1));
    selectedBand = k + 1;
}

void MultiMasterCompProcessor::addBandInWidestGap()
{
    const int n = getNumBands();
    std::vector<float> edges { 20.0f }; for (int i = 0; i < n - 1; ++i) edges.push_back (getCrossoverHz (i)); edges.push_back (20000.0f);
    float best = 0, at = 1000;
    for (size_t i = 0; i + 1 < edges.size(); ++i)
    {
        const float w = std::log (edges[i + 1] / edges[i]);
        if (w > best) { best = w; at = std::sqrt (edges[i] * edges[i + 1]); }
    }
    addBandAt (at);
}

void MultiMasterCompProcessor::removeBand (int b)
{
    const int n = getNumBands();
    if (n <= 1 || b < 0 || b >= n) return;
    std::vector<float> xo; for (int i = 0; i < n - 1; ++i) xo.push_back (getCrossoverHz (i));
    xo.erase (xo.begin() + (b == n - 1 ? b - 1 : b));
    for (int i = b; i < n - 1; ++i)
        for (auto* pn : kBandParams)
            setParam (apvts, ids::band (i, pn), apvts.getRawParameterValue (ids::band (i + 1, pn))->load());
    for (int i = 0; i < (int) xo.size(); ++i) setParam (apvts, ids::xover (i), xo[(size_t) i]);
    setParam (apvts, ids::numBands, (float) (n - 1));
    selectedBand = juce::jlimit (0, n - 2, b > 0 ? b - 1 : 0);
}

// ---------------- A/B and presets ----------------
void MultiMasterCompProcessor::switchAB (int slot)
{
    slot = juce::jlimit (0, 1, slot);
    if (slot == abSlot) return;
    abSlots[abSlot] = apvts.copyState();
    if (abSlots[slot].isValid()) apvts.replaceState (abSlots[slot].createCopy());
    abSlot = slot;
}

juce::StringArray MultiMasterCompProcessor::getPresetNames()
{
    return { "Default", "Mix Glue", "Mastering Gentle", "Drum Bus Smash", "Vocal Bus", "Low End Control" };
}

void MultiMasterCompProcessor::loadPreset (int index)
{
    currentPreset = index;
    // reset every parameter to default first
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
        { r->beginChangeGesture(); r->setValueNotifyingHost (r->getDefaultValue()); r->endChangeGesture(); }
    auto& s = apvts;
    switch (index)
    {
        case 1: setParam (s, ids::mThresh, -4.f); setParam (s, ids::mRatio, 1); setParam (s, ids::mAttack, 4); setParam (s, ids::mRelease, 4); setParam (s, ids::mMakeup, 2.f); setParam (s, ids::mbOn, 0); break;
        case 2: setParam (s, ids::mThresh, 4.f); setParam (s, ids::mRatio, 0); setParam (s, ids::mAttack, 5); setParam (s, ids::mRelease, 4); setParam (s, ids::mMakeup, 1.f);
                for (int b = 0; b < 4; ++b) { setParam (s, ids::band (b, "thresh"), -18.f); setParam (s, ids::band (b, "ratio"), 1.5f); setParam (s, ids::band (b, "attack"), 30.f); setParam (s, ids::band (b, "release"), 1.6f); }
                break;
        case 3: setParam (s, ids::mThresh, -10.f); setParam (s, ids::mRatio, 2); setParam (s, ids::mAttack, 3); setParam (s, ids::mRelease, 0); setParam (s, ids::mMakeup, 6.f); setParam (s, ids::mMix, 50.f); setParam (s, ids::mbOn, 0); break;
        case 4: setParam (s, ids::mThresh, -2.f); setParam (s, ids::mRatio, 1); setParam (s, ids::mAttack, 2); setParam (s, ids::mRelease, 1); setParam (s, ids::mScOn, 1); setParam (s, ids::mScFreq, 150.f);
                setParam (s, ids::band (2, "thresh"), -30.f); setParam (s, ids::band (2, "ratio"), 3.f); setParam (s, ids::band (2, "attack"), 1.f); setParam (s, ids::band (2, "release"), 0.1f); break;
        case 5: setParam (s, ids::numBands, 3); setParam (s, ids::xover (0), 90.f); setParam (s, ids::xover (1), 250.f);
                setParam (s, ids::band (0, "thresh"), -26.f); setParam (s, ids::band (0, "ratio"), 4.f); setParam (s, ids::band (0, "attack"), 10.f); setParam (s, ids::band (0, "release"), 0.3f);
                setParam (s, ids::band (1, "thresh"), -28.f); setParam (s, ids::band (1, "ratio"), 2.5f); setParam (s, ids::mbOn, 1); break;
        default: break;
    }
}

// ---------------- state ----------------
void MultiMasterCompProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("editorW", editorW.load(), nullptr);
    state.setProperty ("editorH", editorH.load(), nullptr);
    state.setProperty ("selectedBand", selectedBand.load(), nullptr);
    state.setProperty ("analyzerMode", analyzerMode.load(), nullptr);
    state.setProperty ("meterSource", meterSource.load(), nullptr);
    state.setProperty ("preset", currentPreset, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void MultiMasterCompProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            editorW = (int) tree.getProperty ("editorW", kDesignW);
            editorH = (int) tree.getProperty ("editorH", kDesignH);
            selectedBand = (int) tree.getProperty ("selectedBand", 0);
            analyzerMode = (int) tree.getProperty ("analyzerMode", 0);
            meterSource = (int) tree.getProperty ("meterSource", 0);
            currentPreset = (int) tree.getProperty ("preset", 0);
            apvts.replaceState (tree);
        }
}

juce::AudioProcessorEditor* MultiMasterCompProcessor::createEditor() { return new MultiMasterCompEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MultiMasterCompProcessor(); }
