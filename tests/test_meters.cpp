#include "../Source/Meters.h"
#include <cstdio>
int main()
{   // 1 kHz sine at -20 dBFS in both channels -> BS.1770: about -20 + 0.69 - 3 + 3 = -16.31 LUFS? (stereo sum adds +3 dB)
    const double fs = 48000; mmc::LoudnessMeter m; m.prepare (fs); mmc::TruePeak tp; float tpk = 0;
    const float a = std::pow (10.f, -20.f / 20.f);
    for (int i = 0; i < 48000 * 5; ++i) { float s = a * std::sin (2 * M_PI * 997 * i / fs); m.push (s, s); tpk = std::max (tpk, tp.push (0, s)); }
    printf ("M %.2f  S %.2f  I %.2f  TP %.2f dBTP\n", m.momentary, m.shortTerm, m.integrated, 20 * std::log10 (tpk));
    // 0 dBFS sine at fs/4 phase 45deg -> sample peaks -3 dB, true peak 0 dB
    mmc::TruePeak tp2; float p2 = 0, sp = 0;
    for (int i = 0; i < 4800; ++i) { float s = std::sin (2 * M_PI * 12000 * i / fs + M_PI / 4); sp = std::max (sp, std::fabs (s)); p2 = std::max (p2, tp2.push (0, s)); }
    printf ("fs/4 test: sample peak %.2f dB, true peak %.2f dB\n", 20 * std::log10 (sp), 20 * std::log10 (p2));
}
