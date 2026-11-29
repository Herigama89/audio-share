// Multi Master Comp - SSL G bus compressor model (measured).
// Feed-forward, log-domain peak detector, stereo-linked:
//   target(n) = Table_R( 20log10(max|sc|) + cal - (4/3)*threshold )      [dB, <= 0]
//   G: charges toward target with the attack time, discharges toward 0 dB with the release time.
//   Auto release: a second slow capacitor follows G; the deeper of the two wins.
// No static colouration: all harmonics come from detector ripple, as in the measured unit.
#pragma once
#include <cmath>
#include <algorithm>
#include "SSLData.h"

namespace mmc {

inline float lookupTable (const float* t, float u)
{
    using namespace ssldata;
    float p = u - kTableU0;
    if (p <= 0.0f) return t[0];
    const int last = kTableSize - 1;
    if (p >= (float) last) return t[last] + (t[last] - t[last - 1]) * (p - (float) last);
    const int i = (int) p; const float f = p - (float) i;
    return t[i] + (t[i + 1] - t[i]) * f;
}

// Interpolate a value list defined at label points, in log-log space.
inline float logInterp (const float* labels, const float* values, int n, float x)
{
    x = std::max (x, 1.0e-6f);
    if (x <= labels[0]) return values[0] * (x / labels[0]);
    if (x >= labels[n - 1]) return values[n - 1] * (x / labels[n - 1]);
    int i = 0; while (i < n - 2 && x > labels[i + 1]) ++i;
    const float t = (std::log (x) - std::log (labels[i])) / (std::log (labels[i + 1]) - std::log (labels[i]));
    return std::exp (std::log (values[i]) + t * (std::log (values[i + 1]) - std::log (values[i])));
}

class SSLComp
{
    struct Hp { float z1 = 0, z2 = 0, x1 = 0, y1 = 0; };
public:
    void prepare (double sampleRate) { fs = (float) sampleRate; reset(); updateCoefs(); updateFilter(); }
    void reset() { G = 0.0f; Gs = 0.0f; hpL = {}; hpR = {}; lastGr = 0.0f; }

    // threshold: SSL knob -15..+15.  ratio: continuous (1..20); exactly 2/4/10 = measured tables.
    // attackMs: knob label value (0.1..30). releaseS: label value (0.1..1.2), autoRelease overrides.
    // scHz: SSL knob label (0 = off).
    void setParameters (float thresholdKnob, float ratioValue, float attackMs, float releaseS,
                        bool autoRelease, float makeupDb, float scHzLabel)
    {
        thr = thresholdKnob; ratio = std::clamp (ratioValue, 1.0f, 20.0f);
        if (attackMs != atkMs || releaseS != relS || autoRelease != autoRel)
        { atkMs = attackMs; relS = releaseS; autoRel = autoRelease; updateCoefs(); }
        makeupGain = std::pow (10.0f, makeupDb / 20.0f);
        if (scHzLabel != scLabel) { scLabel = scHzLabel; updateFilter(); }
    }

    // Returns linear gain to apply (includes makeup). Sidechain = the two channels' input samples.
    inline float processSidechain (float scL, float scR)
    {
        if (scOn) { scL = hpf (scL, hpL); scR = hpf (scR, hpR); }
        const float peak = std::max (std::fabs (scL), std::fabs (scR));
        const float L = 20.0f * std::log10 (peak + 1.0e-9f);
        float t = tableGr (L + ssldata::kCalDb - ssldata::kThrScale * thr);
        if (t > 0.0f) t = 0.0f;
        if (t < G) G += ca * (t - G); else G *= kr;
        float Go = G;
        if (autoRel)
        {
            if (G < Gs) Gs += csa * (G - Gs); else Gs *= ksr;
            Go = std::min (Go, ssldata::kAutoSlowWeight * Gs);
        }
        lastGr = Go;
        return std::pow (10.0f, Go / 20.0f) * makeupGain;
    }

    float getGainReductionDb() const { return lastGr; }

private:
    float tableGr (float u) const
    {
        using namespace ssldata;
        const float r = ratio;
        if (r <= 2.0f) return lookupTable (kRatio2, u) * ((1.0f - 1.0f / r) / 0.5f);
        if (r >= 10.0f) return lookupTable (kRatio10, u) * ((1.0f - 1.0f / r) / 0.9f);
        const float* a; const float* b; float ra, rb;
        if (r <= 4.0f) { a = kRatio2; b = kRatio4; ra = 2.0f; rb = 4.0f; }
        else           { a = kRatio4; b = kRatio10; ra = 4.0f; rb = 10.0f; }
        const float w = (std::log (r) - std::log (ra)) / (std::log (rb) - std::log (ra));
        return lookupTable (a, u) * (1.0f - w) + lookupTable (b, u) * w;
    }
    void updateCoefs()
    {
        using namespace ssldata;
        const float ta = logInterp (kAtkLabel, kAtkTau, 6, atkMs);
        const float tr = autoRel ? kAutoFastTau : logInterp (kRelLabel, kRelTau, 4, relS);
        ca  = 1.0f - std::exp (-1.0f / (ta * fs));
        kr  = std::exp (-1.0f / (tr * fs));
        csa = 1.0f - std::exp (-1.0f / (kAutoSlowAtk * fs));
        ksr = std::exp (-1.0f / (kAutoSlowRel * fs));
    }
    void updateFilter()
    {
        scOn = scLabel > 0.0f;
        if (! scOn) return;
        const float pi = 3.14159265f;
        const float f2 = std::min (scLabel * ssldata::kScFc2Scale, 0.45f * fs);
        const float w0 = 2.0f * pi * f2 / fs, cw = std::cos (w0), al = std::sin (w0) / (2.0f * ssldata::kScQ);
        const float a0 = 1.0f + al;
        b0 = (1.0f + cw) * 0.5f / a0; b1 = -(1.0f + cw) / a0; b2 = b0; a1 = -2.0f * cw / a0; a2 = (1.0f - al) / a0;
        const float f1 = std::min (scLabel * ssldata::kScFc1Scale, 0.45f * fs);
        const float K = std::tan (pi * f1 / fs);
        c0 = 1.0f / (1.0f + K); c1 = -c0; d1 = (K - 1.0f) / (K + 1.0f);
    }
    inline float hpf (float s, Hp& h) const
    {
        const float o = b0 * s + h.z1; h.z1 = b1 * s - a1 * o + h.z2; h.z2 = b2 * s - a2 * o;
        const float o2 = c0 * o + c1 * h.x1 - d1 * h.y1; h.x1 = o; h.y1 = o2; return o2;
    }

    float fs = 48000.0f;
    float thr = 0.0f, ratio = 4.0f, atkMs = 10.0f, relS = 0.1f, scLabel = 0.0f, makeupGain = 1.0f;
    bool autoRel = true, scOn = false;
    float ca = 1.0f, kr = 0.999f, csa = 0.0f, ksr = 0.999f;
    float G = 0.0f, Gs = 0.0f, lastGr = 0.0f;
    Hp hpL, hpR;
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, c0 = 1, c1 = 0, d1 = 0;
};

} // namespace mmc
