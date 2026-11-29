// Multi Master Comp - MultiMeter DSP: ITU-R BS.1770 loudness (momentary / short-term / integrated),
// 4x oversampled true peak, peak/RMS levels and stereo correlation. Audio thread only; the
// processor publishes results to the UI through atomics.
#pragma once
#include <cmath>
#include <vector>
#include <deque>
#include <algorithm>
#include <array>

namespace mmc {
constexpr double kPi = 3.14159265358979323846;

struct KWeight
{
    // Two biquads (high shelf + RLB high-pass) derived for any sample rate (BS.1770 prototypes).
    struct BQ { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
        inline double p (double x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    BQ shelf {}, hp {};
    void prepare (double fs)
    {
        { const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
          const double K = std::tan (kPi * f0 / fs), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
          const double a0 = 1.0 + K / Q + K * K;
          shelf = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                    2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 }; }
        { const double f0 = 38.13547087602444, Q = 0.5003270373238773;
          const double K = std::tan (kPi * f0 / fs), a0 = 1.0 + K / Q + K * K;
          hp = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 }; }
    }
    inline double process (double x) { return hp.p (shelf.p (x)); }
};

class LoudnessMeter
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate; for (auto& k : kw) k.prepare (fs);
        blockLen = (int) std::round (fs * 0.1); acc = 0; accN = 0; blocks.clear(); gated.clear();
        momentary = shortTerm = integrated = -70.0f;
    }
    void resetIntegrated() { gated.clear(); integrated = -70.0f; }
    inline void push (float l, float r)
    {
        const double a = kw[0].process (l), b = kw[1].process (r);
        acc += a * a + b * b;
        if (++accN >= blockLen) { endBlock(); }
    }
    float momentary = -70, shortTerm = -70, integrated = -70;

private:
    static double toLufs (double ms) { return ms > 0 ? -0.691 + 10.0 * std::log10 (ms) : -70.0; }
    void endBlock()
    {
        blocks.push_back (acc / accN); acc = 0; accN = 0;
        while (blocks.size() > 30) blocks.pop_front();
        auto meanLast = [this] (size_t n) { n = std::min (n, blocks.size()); double s = 0; for (size_t i = blocks.size() - n; i < blocks.size(); ++i) s += blocks[i]; return s / (double) std::max<size_t> (n, 1); };
        const double m = meanLast (4);
        momentary = (float) std::max (-70.0, toLufs (m));
        shortTerm = (float) std::max (-70.0, toLufs (meanLast (30)));
        if (blocks.size() >= 4 && toLufs (m) > -70.0) gated.push_back (m);   // 400 ms windows, 75% overlap
        if (gated.size() > 36000) gated.erase (gated.begin(), gated.begin() + 1000);
        if (! gated.empty())
        {
            double s = 0; for (double g : gated) s += g;
            const double rel = toLufs (s / gated.size()) - 10.0;
            double s2 = 0; size_t n2 = 0; for (double g : gated) if (toLufs (g) > rel) { s2 += g; ++n2; }
            integrated = (float) std::max (-70.0, n2 ? toLufs (s2 / n2) : -70.0);
        }
    }
    double fs = 48000; KWeight kw[2]; int blockLen = 4800; double acc = 0; int accN = 0;
    std::deque<double> blocks; std::vector<double> gated;
};

// 4x oversampled true-peak detector (windowed-sinc polyphase interpolator).
class TruePeak
{
public:
    TruePeak()
    {
        for (int ph = 0; ph < 4; ++ph)
            for (int t = 0; t < kTaps; ++t)
            {
                const double x = (t - kTaps / 2) + ph / 4.0;
                const double sinc = std::fabs (x) < 1e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
                const double w = 0.5 * (1 + std::cos (kPi * x / (kTaps / 2 + 1)));
                coef[ph][t] = (float) (sinc * w);
            }
    }
    inline float push (int ch, float x)
    {
        auto& h = hist[(size_t) ch]; h[pos[ch]] = x; pos[ch] = (pos[ch] + 1) % kTaps;
        float peak = std::fabs (x);
        for (int ph = 1; ph < 4; ++ph)
        {
            float s = 0; for (int t = 0; t < kTaps; ++t) s += coef[ph][t] * h[(size_t) ((pos[ch] + t) % kTaps)];
            peak = std::max (peak, std::fabs (s));
        }
        return peak;
    }
private:
    static constexpr int kTaps = 16;
    float coef[4][kTaps] {};
    std::array<std::array<float, kTaps>, 2> hist {};
    int pos[2] { 0, 0 };
};

struct Correlation
{
    double lr = 0, ll = 0, rr = 0, k = 0.9995;
    void prepare (double fs) { k = std::exp (-1.0 / (0.3 * fs)); }
    inline void push (float l, float r) { lr = k * lr + (1 - k) * l * r; ll = k * ll + (1 - k) * l * l; rr = k * rr + (1 - k) * r * r; }
    float value() const { const double d = std::sqrt (ll * rr); return d > 1e-12 ? (float) std::clamp (lr / d, -1.0, 1.0) : 0.0f; }
};

} // namespace mmc
