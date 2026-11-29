// Multi Master Comp - Linkwitz-Riley 24 dB/oct multiband splitter, 1..8 bands.
// Bands are split low-to-high; each lower band is passed through the all-pass of every
// crossover above it, so the sum of all bands is flat (an all-pass of the input).
#pragma once
#include <cmath>
#include <array>
#include <algorithm>

namespace mmc {

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;
    inline float process (float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void reset() { z1 = z2 = 0; }

    enum Type { LP, HP, AP };
    void set (Type t, float fc, float fs, float Q = 0.70710678f)
    {
        const float w0 = 2.0f * 3.14159265f * std::clamp (fc, 10.0f, 0.45f * fs) / fs;
        const float c = std::cos (w0), al = std::sin (w0) / (2.0f * Q), a0 = 1.0f + al;
        switch (t)
        {
            case LP: b0 = (1 - c) * 0.5f; b1 = 1 - c; b2 = (1 - c) * 0.5f; break;
            case HP: b0 = (1 + c) * 0.5f; b1 = -(1 + c); b2 = (1 + c) * 0.5f; break;
            case AP: b0 = 1 - al; b1 = -2 * c; b2 = 1 + al; break;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
};

// LR4 = two identical Butterworth 2nd-order sections.
struct LR4
{
    Biquad s1, s2;
    void set (Biquad::Type t, float fc, float fs) { s1.set (t, fc, fs); s2.set (t, fc, fs); }
    inline float process (float x) { return s2.process (s1.process (x)); }
    void reset() { s1.reset(); s2.reset(); }
};

class MultibandSplitter
{
public:
    static constexpr int kMaxBands = 8;
    static constexpr int kMaxChannels = 2;

    void prepare (double sampleRate) { fs = (float) sampleRate; reset(); }
    void reset()
    {
        for (auto& ch : chans)
        {
            for (auto& f : ch.lp) f.reset();
            for (auto& f : ch.hp) f.reset();
            for (auto& row : ch.ap) for (auto& f : row) f.reset();
        }
    }

    // freqs: numBands-1 ascending crossover frequencies (Hz).
    void setCrossovers (const float* freqs, int numBands)
    {
        nb = std::clamp (numBands, 1, kMaxBands);
        bool changed = false;
        for (int i = 0; i < nb - 1; ++i)
            if (std::fabs (freqs[i] - fc[i]) > 0.01f) { fc[i] = freqs[i]; changed = true; }
        if (! changed && nb == lastNb) return;
        lastNb = nb;
        for (auto& ch : chans)
            for (int i = 0; i < nb - 1; ++i)
            {
                ch.lp[i].set (Biquad::LP, fc[i], fs);
                ch.hp[i].set (Biquad::HP, fc[i], fs);
                for (int j = i + 1; j < nb - 1; ++j) ch.ap[i][j].set (Biquad::AP, fc[j], fs);
            }
    }

    int numBands() const { return nb; }

    // Splits one sample of one channel into nb band samples.
    inline void process (int channel, float x, float* bandsOut)
    {
        auto& ch = chans[(size_t) channel];
        float rest = x;
        for (int i = 0; i < nb - 1; ++i)
        {
            float low = ch.lp[i].process (rest);
            rest = ch.hp[i].process (rest);
            for (int j = i + 1; j < nb - 1; ++j) low = ch.ap[i][j].process (low);
            bandsOut[i] = low;
        }
        bandsOut[nb - 1] = rest;
    }

private:
    struct Chan
    {
        std::array<LR4, kMaxBands - 1> lp, hp;
        std::array<std::array<Biquad, kMaxBands - 1>, kMaxBands - 1> ap;
    };
    std::array<Chan, kMaxChannels> chans;
    std::array<float, kMaxBands - 1> fc { 120.f, 1200.f, 6000.f, 10000.f, 12000.f, 14000.f, 16000.f };
    float fs = 48000.0f;
    int nb = 4, lastNb = -1;
};

} // namespace mmc
