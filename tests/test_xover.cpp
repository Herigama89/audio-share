#include "../Source/Crossover.h"
#include <cstdio>
#include <vector>
#include <complex>
int main()
{
    const float fs = 48000; const int N = 1 << 15;
    for (int nb : {2, 4, 8})
    {
        mmc::MultibandSplitter s; s.prepare (fs);
        float f[7] = { 80, 250, 700, 1800, 4000, 8000, 14000 };
        if (nb == 2) f[0] = 1000; if (nb == 4) { f[0] = 120; f[1] = 1200; f[2] = 6000; }
        s.setCrossovers (f, nb);
        std::vector<float> y (N); float b[8];
        for (int i = 0; i < N; ++i) { s.process (0, i == 0 ? 1.f : 0.f, b); float sum = 0; for (int k = 0; k < nb; ++k) sum += b[k]; y[i] = sum; }
        double worst = 0;
        for (double fr : {20., 50., 100., 120., 300., 1000., 1200., 3000., 6000., 10000., 16000., 20000.})
        {
            std::complex<double> acc = 0; for (int i = 0; i < N; ++i) acc += (double) y[i] * std::polar (1.0, -2 * M_PI * fr * i / fs);
            double db = 20 * std::log10 (std::abs (acc)); worst = std::max (worst, std::fabs (db));
        }
        printf ("%d bands: summed response deviation max %.4f dB\n", nb, worst);
    }
}
