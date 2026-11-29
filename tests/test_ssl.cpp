// Runs the SSL engine on the test signal with each bounced setting and compares to the UADx bounce.
#include "../Source/SSLComp.h"
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
static std::vector<float> readWav (const std::string& p)
{
    FILE* f = fopen (p.c_str(), "rb"); if (! f) { printf ("cannot open %s\n", p.c_str()); exit (1); }
    std::vector<uint8_t> d; uint8_t buf[65536]; size_t n;
    while ((n = fread (buf, 1, sizeof buf, f)) > 0) d.insert (d.end(), buf, buf + n);
    fclose (f);
    size_t i = 12; int ch = 0, bits = 0, tag = 0; std::vector<float> out;
    while (i + 8 <= d.size())
    {
        uint32_t sz; memcpy (&sz, &d[i + 4], 4);
        if (! memcmp (&d[i], "fmt ", 4)) { tag = d[i+8] | d[i+9] << 8; ch = d[i+10] | d[i+11] << 8; bits = d[i+22] | d[i+23] << 8; }
        if (! memcmp (&d[i], "data", 4))
        {
            const uint8_t* p8 = &d[i + 8]; size_t frames = sz / (ch * bits / 8);
            out.resize (frames);
            for (size_t k = 0; k < frames; ++k)
            {
                const uint8_t* s = p8 + k * ch * bits / 8;   // channel 0
                if (bits == 32 && (tag == 3 || tag == 0xFFFE)) { float v; memcpy (&v, s, 4); out[k] = v; }
                else if (bits == 24) { int32_t v = s[0] | s[1] << 8 | s[2] << 16; if (v & 0x800000) v -= 0x1000000; out[k] = v / 8388607.0f; }
            }
            break;
        }
        i += 8 + sz + (sz & 1);
    }
    return out;
}
struct Case { const char* file; float thr; float ratio; float atk; float rel; bool autoRel; float mk; float sc; };
int main (int argc, char** argv)
{
    std::string dir = argv[1]; auto x = readWav (argv[2]);
    Case cases[] = {
        { "T01_r2_thrP15.wav", 15, 2, 1, 0.1f, false, 0, 0 },
        { "T02_ratio4_thrP15.wav", 15, 4, 1, 0.1f, false, 0, 0 },
        { "T03_ratio10_thrP15.wav", 15, 10, 1, 0.1f, false, 0, 0 },
        { "T04_ratio4_thr0.wav", -0.2f, 4, 1, 0.1f, false, 0, 0 },
        { "T05_r4_thrM15_atk0.1_rel0.1.wav", -15, 4, 0.1f, 0.1f, false, 0, 0 },
        { "T06_r4_thrM15_atk3_rel0.1.wav", -15, 4, 3, 0.1f, false, 0, 0 },
        { "T07_r4_thrM15_atk30_rel0.1.wav", -15, 4, 30, 0.1f, false, 0, 0 },
        { "T08_r4_thrM15_atk1_rel0.3.wav", -15, 4, 1, 0.3f, false, 0, 0 },
        { "T09_r4_thrM15_atk1_rel1.2.wav", -15, 4, 1, 1.2f, false, 0, 0 },
        { "T10_r4_thrM15_atk1_relAuto.wav", -15, 4, 1, 0.1f, true, 0, 0 },
        { "T11_r4_thrM15_atk1_rel0.1_SCmax.wav", -15, 4, 1, 0.1f, false, 0, 500 },
        { "T12_SSL_power_off_reference.wav", 15, 2, 1, 0.1f, false, 0, -1 },
        { "T13_r2_thrP15_makeupMax.wav", 15, 2, 1, 0.1f, false, 15, 0 },
    };
    printf ("%-38s %8s %8s %8s\n", "setting", "rms dB", "p99 dB", "max dB");
    for (auto& c : cases)
    {
        auto m = readWav (dir + "/" + c.file);
        std::vector<float> y (x.size());
        if (c.sc < 0) y = x;   // power-off reference
        else
        {
            mmc::SSLComp comp; comp.prepare (48000.0);
            comp.setParameters (c.thr, c.ratio, c.atk, c.rel, c.autoRel, c.mk, c.sc);
            for (size_t i = 0; i < x.size(); ++i) y[i] = x[i] * comp.processSidechain (x[i], x[i]);
        }
        const size_t n = std::min (x.size(), m.size()), W = 480;  // 10 ms windows
        std::vector<double> err;
        for (size_t s = 0; s + W <= n; s += W)
        {
            double a = 0, b = 0, in = 0;
            for (size_t k = s; k < s + W; ++k) { a += (double) y[k] * y[k]; b += (double) m[k] * m[k]; in += (double) x[k] * x[k]; }
            if (in / W < 1e-7) continue;   // skip silence (< -70 dB)
            err.push_back (std::fabs (10 * std::log10 ((a + 1e-20) / (b + 1e-20))));
        }
        std::vector<double> e2 = err; std::sort (e2.begin(), e2.end());
        double rms = 0; for (double e : err) rms += e * e; rms = std::sqrt (rms / err.size());
        printf ("%-38s %8.3f %8.3f %8.3f\n", c.file, rms, e2[(size_t) (0.99 * e2.size())], e2.back());
    }
}
