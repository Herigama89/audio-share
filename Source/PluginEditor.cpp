#include "PluginEditor.h"
#include "BinaryData.h"

using namespace juce;
using SA = AudioProcessorValueTreeState::SliderAttachment;
using BA = AudioProcessorValueTreeState::ButtonAttachment;

// ============================================================================ theme
namespace ui
{
const Colour Theme::cyan       { 0xff33d6ea };
const Colour Theme::cyanCore   { 0xffecfeff };
const Colour Theme::amber      { 0xffffa53a };
const Colour Theme::amberCore  { 0xfffff4de };
const Colour Theme::purple     { 0xffa63bff };
const Colour Theme::purpleCore { 0xfff1e2ff };
const Colour Theme::text       { 0xffe8e4da };
const Colour Theme::textDim    { 0xffa9a59c };
const Colour Theme::panel      { 0xff141518 };
const Colour Theme::display    { 0xff07090b };

Colour Theme::bandColour (int i)
{
    static const uint32 c[] = { 0xff36c6d8, 0xffe59a3c, 0xffa78bfa, 0xff5fd38a, 0xfff472b6, 0xff60a5fa, 0xfffacc15, 0xfff87171 };
    return Colour (c[(size_t) (i % 8)]);
}

static Typeface::Ptr orbitronTypeface()
{
    // Orbitron is used if an Orbitron .ttf was in Resources/ at build time (see README).
    static Typeface::Ptr tf = []
    {
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        {
            const String file (BinaryData::originalFilenames[i]);
            if (file.containsIgnoreCase ("orbitron") && file.endsWithIgnoreCase (".ttf"))
            {
                int size = 0;
                if (auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size))
                    return Typeface::createSystemTypefaceFor (data, (size_t) size);
            }
        }
        return Typeface::Ptr();
    }();
    return tf;
}

Font Theme::orbitron (float h, bool bold)
{
    if (auto tf = orbitronTypeface()) return Font (FontOptions (tf).withHeight (h));
    return Font (FontOptions (h, bold ? Font::bold : Font::plain)).withExtraKerningFactor (0.08f);
}
Font Theme::sans (float h, bool bold) { return Font (FontOptions (h, bold ? Font::bold : Font::plain)); }
Font Theme::mono (float h) { return Font (FontOptions (Font::getDefaultMonospacedFontName(), h, Font::plain)); }

// neon line: several strokes, widest and faintest first
static void neonLine (Graphics& g, Line<float> l, float w, Colour core, Colour glow)
{
    for (int k = 4; k >= 1; --k)
    {
        g.setColour (glow.withAlpha (0.10f + 0.05f * (4 - k)));
        g.drawLine (l, w + (float) k * 3.0f);
    }
    g.setColour (glow); g.drawLine (l, w);
    g.setColour (core); g.drawLine (l, w * 0.45f);
}

// ============================================================================ NeonKnob
NeonKnob::NeonKnob()
{
    setSliderStyle (Slider::RotaryVerticalDrag);
    setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    setMouseDragSensitivity (220);
    setScrollWheelEnabled (true);
    setRotaryParameters (degreesToRadians (-135.0f), degreesToRadians (135.0f), true);
}

void NeonKnob::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    if (image.isValid()) g.drawImage (image, b, RectanglePlacement::stretchToFit);

    float deg;
    if (! stepAngles.empty())
    {
        const int idx = jlimit (0, (int) stepAngles.size() - 1, roundToInt (getValue() - getMinimum()));
        deg = stepAngles[(size_t) idx];
    }
    else
    {
        const double prop = valueToProportionOfLength (getValue());
        deg = -135.0f + (float) prop * 270.0f;
    }
    const auto c = Point<float> (b.getX() + b.getWidth() * pivot.x, b.getY() + b.getHeight() * pivot.y);
    const float a = degreesToRadians (deg);
    const auto dir = Point<float> (std::sin (a), -std::cos (a));
    neonLine (g, { c + dir * innerR, c + dir * outerR }, lineW, core, glow);
}

// ============================================================================ GlowButton
void GlowButton::paintButton (Graphics& g, bool over, bool)
{
    auto b = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    if (drawLabel)
    {
        g.setColour (Colour (0xff0b0c0e)); g.fillRoundedRectangle (b, 3.0f);
        g.setColour (on ? colour : Colour (0xff3a3d42)); g.drawRoundedRectangle (b, 3.0f, 1.0f);
        if (on) { g.setColour (colour.withAlpha (0.25f)); g.drawRoundedRectangle (b.expanded (1.5f), 4.0f, 3.0f); }
        g.setColour (on ? colour : Theme::textDim);
        g.setFont (Theme::sans (10.5f, true));
        g.drawText (getButtonText(), getLocalBounds(), Justification::centred);
        return;
    }
    if (on)
    {
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (colour.withAlpha (0.12f * (float) (4 - k)));
            g.drawRoundedRectangle (b.expanded ((float) k * 1.5f), 5.0f, 2.0f);
        }
        g.setColour (colour.withAlpha (0.10f)); g.fillRoundedRectangle (b, 4.0f);
    }
    else
    {
        g.setColour (Colour (0x8c0a0a0c)); g.fillRoundedRectangle (b, 4.0f);   // dim the lit picture button
    }
    if (over) { g.setColour (Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (b, 4.0f); }
}

// ============================================================================ VU (gain reduction)
// Meter window geometry: 232 x 110, needle pivot at (116, 112), hidden under the bezel.
static const float kGrMarks[][2] = { { 0, 45 }, { 2, 30 }, { 4, 17 }, { 6, 6 }, { 8, -4 }, { 10, -13 }, { 12, -21 }, { 16, -34 }, { 20, -45 } };

float VuMeter::angleFor (float gr)
{
    gr = -gr;   // positive dB of reduction
    if (gr <= 0) return 46.0f;
    for (int i = 1; i < 9; ++i)
        if (gr <= kGrMarks[i][0])
        {
            const float t = (gr - kGrMarks[i - 1][0]) / (kGrMarks[i][0] - kGrMarks[i - 1][0]);
            return kGrMarks[i - 1][1] + t * (kGrMarks[i][1] - kGrMarks[i - 1][1]);
        }
    return -47.0f;
}

void VuMeter::tick()
{
    // VU-style ballistics (about 300 ms to settle)
    const float k = target < shown ? 0.35f : 0.12f;   // fast to deeper GR, slow recovery
    const float before = shown;
    shown += (target - shown) * k;
    if (std::abs (shown - before) < 0.002f) return;    // nothing moved: no redraw
    repaint();
}

void VuMeter::paint (Graphics& g)
{
    const Point<float> pv (116.0f, 112.0f);
    auto at = [&] (float deg, float r) { const float a = degreesToRadians (deg); return Point<float> (pv.x + r * std::sin (a), pv.y - r * std::cos (a)); };
    const Colour ink (0xff2a1c10);

    Path arc; arc.addCentredArc (pv.x, pv.y, 90, 90, 0, degreesToRadians (-45.0f), degreesToRadians (45.0f), true);
    g.setColour (ink); g.strokePath (arc, PathStrokeType (1.2f));
    g.setFont (Theme::orbitron (8.0f));
    for (auto& m : kGrMarks)
    {
        const bool major = ((int) m[0]) % 4 == 0;
        g.setColour (ink);
        g.drawLine (Line<float> (at (m[1], 90), at (m[1], major ? 97.0f : 94.0f)), 1.3f);
        const auto lp = at (m[1], 80);
        g.drawText (String ((int) m[0]), Rectangle<float> (lp.x - 10, lp.y - 5, 20, 10), Justification::centred);
    }
    g.setColour (ink); g.setFont (Theme::orbitron (13.0f));
    g.drawText ("GR", Rectangle<float> (86, 48, 60, 16), Justification::centred);
    g.setColour (Colour (0xff5a3f22)); g.setFont (Theme::orbitron (6.0f, false));
    g.drawText (source, Rectangle<float> (56, 68, 120, 8), Justification::centred);

    // purple neon needle
    const float a = degreesToRadians (angleFor (shown));
    const auto dir = Point<float> (std::sin (a), -std::cos (a));
    neonLine (g, { pv + dir * 30.0f, pv + dir * 98.0f }, 2.2f, Theme::purpleCore, Theme::purple);
}

// ============================================================================ band display
class BandDisplay : public Component
{
public:
    explicit BandDisplay (MultiMasterCompEditor& e) : ed (e), fft (12), window (1 << 12, dsp::WindowingFunction<float>::hann)
    {
        fifo.resize (1 << 12); fftData.resize (2 << 12); bars.fill (0); peaks.fill (0); curve.resize (200, -90.f);
        gL.resize (512); gR.resize (512);
    }

    // --- geometry ---
    Rectangle<float> specArea() const
    {
        auto r = getLocalBounds().toFloat().reduced (4);
        if (ed.proc.analyzerMode.load() == 0) r.removeFromRight (118);   // MultiMeter strip
        return r;
    }
    float xForHz (float hz) const { auto r = specArea(); return r.getX() + r.getWidth() * std::log10 (hz / 20.0f) / 3.0f; }
    float hzForX (float x) const  { auto r = specArea(); return 20.0f * std::pow (1000.0f, jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth())); }
    float plotBottom() const { return specArea().getBottom() - 14.0f; }
    float yForThresh (float db) const { auto r = specArea(); return r.getY() + (plotBottom() - r.getY()) * (-db / 60.0f); }
    float threshForY (float y) const { auto r = specArea(); return jlimit (-60.0f, 0.0f, -60.0f * (y - r.getY()) / (plotBottom() - r.getY())); }
    std::vector<float> edges() const
    {
        std::vector<float> e { 20.0f }; const int n = ed.proc.getNumBands();
        for (int i = 0; i < n - 1; ++i) e.push_back (ed.proc.getCrossoverHz (i));
        e.push_back (20000.0f); return e;
    }

    // --- analysis (called from the editor timer) ---
    void update()
    {
        auto& p = ed.proc;
        for (int b = 0; b < MultiMasterCompProcessor::kMaxBands; ++b)
        {
            const float g = p.bandGrDb[b].load();
            grS[(size_t) b] += (g - grS[(size_t) b]) * (g < grS[(size_t) b] ? 0.5f : 0.12f);
        }
        for (int c = 0; c < 2; ++c)
        {
            const float v = c == 0 ? p.peakL.load() : p.peakR.load();
            lvS[(size_t) c] = v > lvS[(size_t) c] ? v : lvS[(size_t) c] - 1.2f;   // peak meter: instant up, ~36 dB/s fall
        }
        int s1, n1, s2, n2;
        const int avail = p.specFifo.getNumReady();
        p.specFifo.prepareToRead (avail, s1, n1, s2, n2);
        auto pushS = [this] (float v) { fifo[(size_t) fifoPos] = v; fifoPos = (fifoPos + 1) % (int) fifo.size(); };
        for (int k = 0; k < n1; ++k) pushS (p.specBuf[(size_t) (s1 + k)]);
        for (int k = 0; k < n2; ++k) pushS (p.specBuf[(size_t) (s2 + k)]);
        p.specFifo.finishedRead (n1 + n2);

        const int N = (int) fifo.size();
        for (int i = 0; i < N; ++i) fftData[(size_t) i] = fifo[(size_t) ((fifoPos + i) % N)];
        std::fill (fftData.begin() + N, fftData.end(), 0.0f);
        window.multiplyWithWindowingTable (fftData.data(), (size_t) N);
        fft.performFrequencyOnlyForwardTransform (fftData.data());
        const float fs = (float) p.getCurrentSampleRate();
        auto magDb = [&] (float hz)
        {
            const float bin = hz * (float) N / fs;
            const int b0 = jlimit (1, N / 2 - 1, (int) bin);
            const float m = fftData[(size_t) b0] * (1.0f - (bin - b0)) + fftData[(size_t) jmin (N / 2 - 1, b0 + 1)] * (bin - b0);
            return Decibels::gainToDecibels (m * 4.0f / (float) N, -120.0f) + 3.0f * std::log2 (jmax (1.0f, hz / 1000.0f)); // +3 dB/oct tilt
        };
        for (int i = 0; i < kBars; ++i)
        {
            const float lo = 20.0f * std::pow (1000.0f, (float) i / kBars), hi = 20.0f * std::pow (1000.0f, (float) (i + 1) / kBars);
            float mx = -120.0f;
            for (int k = 0; k < 4; ++k) mx = jmax (mx, magDb (lo * std::pow (hi / lo, (k + 0.5f) / 4.0f)));
            const float v = jlimit (0.0f, 1.0f, (mx + 84.0f) / 84.0f);
            bars[(size_t) i] = v > bars[(size_t) i] ? v : bars[(size_t) i] * 0.86f + v * 0.14f;
            peaks[(size_t) i] = jmax (bars[(size_t) i], peaks[(size_t) i] - 0.006f);
        }
        for (size_t i = 0; i < curve.size(); ++i)
        {
            const float hz = 20.0f * std::pow (1000.0f, (float) i / (float) (curve.size() - 1));
            const float v = magDb (hz); curve[i] = v > curve[i] ? v : curve[i] * 0.8f + v * 0.2f;
        }
        // goniometer
        const int ga = p.gonioFifo.getNumReady();
        p.gonioFifo.prepareToRead (ga, s1, n1, s2, n2);
        auto pushG = [this, &p] (int idx) { gL[(size_t) gPos] = p.gonioL[(size_t) idx]; gR[(size_t) gPos] = p.gonioR[(size_t) idx]; gPos = (gPos + 1) % (int) gL.size(); };
        for (int k = 0; k < n1; k += 4) pushG (s1 + k);
        for (int k = 0; k < n2; k += 4) pushG (s2 + k);
        p.gonioFifo.finishedRead (n1 + n2);
        repaint();
    }

    void paint (Graphics& g) override
    {
        auto& p = ed.proc;
        auto full = getLocalBounds().toFloat();
        g.setColour (Colour (0xff050607)); g.fillRoundedRectangle (full, 5.0f);
        g.setColour (Colour (0xff2c2f33)); g.drawRoundedRectangle (full.reduced (0.5f), 5.0f, 1.0f);
        auto r = specArea();
        g.setColour (Theme::display); g.fillRoundedRectangle (r, 3.0f);
        {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (r.toNearestInt());

        // grid
        g.setFont (Theme::mono (9.0f));
        static const std::pair<float, const char*> gridLines[] = { { 50.f, "50" }, { 100.f, "100" }, { 200.f, "200" }, { 500.f, "500" },
                                                                   { 1000.f, "1k" }, { 2000.f, "2k" }, { 5000.f, "5k" }, { 10000.f, "10k" } };
        for (const auto& [hz, lab] : gridLines)
        {
            const float x = xForHz (hz);
            g.setColour (Colour (0xff141a1e)); g.drawVerticalLine ((int) x, r.getY(), plotBottom());
            g.setColour (Colour (0xff6f7a80)); g.drawText (lab, Rectangle<float> (x - 15, plotBottom() + 1, 30, 12), Justification::centred);
        }
        for (float f : { 0.33f, 0.66f }) { g.setColour (Colour (0xff141a1e)); g.drawHorizontalLine ((int) (r.getY() + (plotBottom() - r.getY()) * f), r.getX(), r.getRight()); }

        const float top = r.getY() + 20.0f, bot = plotBottom();
        if (p.analyzerMode.load() == 0)
        {
            // MultiMeter bar spectrum with peak hold
            const float bw = r.getWidth() / kBars;
            ColourGradient gr (Colour (0xffe2694a), 0, top, Colour (0xff2f9e62), 0, bot, false);
            gr.addColour (0.15, Colour (0xffe2c14a)); gr.addColour (0.45, Colour (0xff6ad38e));
            for (int i = 0; i < kBars; ++i)
            {
                const float x = r.getX() + i * bw + 0.5f, h = (bot - top) * bars[(size_t) i];
                g.setGradientFill (gr); g.setOpacity (0.8f); g.fillRect (x, bot - h, bw - 1.0f, h);
                g.setOpacity (1.0f); g.setColour (Theme::text);
                g.fillRect (x, bot - (bot - top) * peaks[(size_t) i] - 1.5f, bw - 1.0f, 1.5f);
            }
        }
        else
        {
            // Rack display: filled cyan curve + amber GR line + level bars
            Path line, fill;
            for (size_t i = 0; i < curve.size(); ++i)
            {
                const float x = r.getX() + r.getWidth() * (float) i / (float) (curve.size() - 1);
                const float y = jlimit (top, bot, bot - (bot - top) * jlimit (0.0f, 1.0f, (curve[i] + 84.0f) / 84.0f));
                if (i == 0) { line.startNewSubPath (x, y); fill.startNewSubPath (x, bot); }
                line.lineTo (x, y); fill.lineTo (x, y);
            }
            fill.lineTo (r.getRight(), bot); fill.closeSubPath();
            g.setColour (Colour (0x521fb6c9)); g.fillPath (fill);
            g.setColour (Colour (0xff5fe3f2)); g.strokePath (line, PathStrokeType (1.5f));
            auto e = edges(); Path grp;
            for (int b = 0; b < p.getNumBands(); ++b)
            {
                const float y = top + 30.0f - grS[(size_t) b] * 2.5f;
                if (b == 0) grp.startNewSubPath (xForHz (e[0]), y); else grp.lineTo (xForHz (e[(size_t) b]), y);
                grp.lineTo (xForHz (e[(size_t) b + 1]), y);
            }
            g.setColour (Colour (0xfff0a64a)); g.strokePath (grp, PathStrokeType (2.0f));
            auto lv = [] (float db) { return jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
            for (int c = 0; c < 2; ++c)
            {
                const float x = c == 0 ? r.getX() + 2 : r.getRight() - 10, v = lv (lvS[(size_t) c]);
                g.setColour (Colour (0xff0f1a1d)); g.fillRect (x, top, 8.0f, bot - top);
                g.setColour (Theme::cyan); g.fillRect (x, bot - (bot - top) * v, 8.0f, (bot - top) * v);
            }
        }

        // bands
        const auto e = edges();
        const int n = p.getNumBands(), sel = p.selectedBand.load();
        const bool mbOn = p.apvts.getRawParameterValue (ids::mbOn)->load() > 0.5f;
        bool anySolo = false;
        for (int b = 0; b < n; ++b) anySolo |= p.apvts.getRawParameterValue (ids::band (b, "solo"))->load() > 0.5f;
        for (int b = 0; b < n; ++b)
        {
            const auto col = Theme::bandColour (b);
            const float x0 = xForHz (e[(size_t) b]), x1 = xForHz (e[(size_t) b + 1]);
            const bool byp = p.apvts.getRawParameterValue (ids::band (b, "bypass"))->load() > 0.5f;
            const bool solo = p.apvts.getRawParameterValue (ids::band (b, "solo"))->load() > 0.5f;
            const bool dim = byp || ! mbOn || (anySolo && ! solo);
            g.setColour (b == sel ? col.withAlpha (0.13f) : (dim ? Colours::black.withAlpha (0.4f) : col.withAlpha (0.05f)));
            g.fillRect (x0, r.getY(), x1 - x0, bot - r.getY());
            g.setColour (col); g.fillRect (x0, r.getY(), x1 - x0, 2.0f);
            const float gr = std::round (grS[(size_t) b] * 2.0f) * 0.5f;   // steady readout (0.5 dB steps)
            g.setFont (Theme::sans (11.0f, true)); g.drawText ("B" + String (b + 1), Rectangle<float> (x0 + 5, r.getY() + 3, 24, 12), Justification::left);
            g.setColour (Theme::textDim); g.setFont (Theme::mono (9.0f));
            g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) + String (-gr, 1), Rectangle<float> (x0 + 26, r.getY() + 3, 40, 12), Justification::left);
            g.setColour (col); g.fillRect (x1 - 8, r.getY(), 4.0f, (bot - r.getY()) * jlimit (0.0f, 1.0f, -gr / 20.0f));
            const float ty = yForThresh (p.apvts.getRawParameterValue (ids::band (b, "thresh"))->load());
            Path dash; dash.startNewSubPath (x0, ty); dash.lineTo (x1, ty);
            const float dl[] = { 4, 3 }; Path dashed; PathStrokeType (1.0f).createDashedStroke (dashed, dash, dl, 2);
            g.setColour (col.withAlpha (0.8f)); g.fillPath (dashed);
            const float cx = 0.5f * (x0 + x1);
            for (int k = 3; k >= 1; --k) { g.setColour (col.withAlpha (0.12f)); g.fillEllipse (cx - 6 - k * 2, ty - 6 - k * 2, 12 + k * 4.0f, 12 + k * 4.0f); }
            g.setColour (Colour (0xff07090b)); g.fillEllipse (cx - 7, ty - 7, 14, 14);
            g.setColour (col); g.fillEllipse (cx - 5, ty - 5, 10, 10);
        }
        for (int i = 1; i < n; ++i)
        {
            const float x = xForHz (e[(size_t) i]);
            g.setColour (Theme::text.withAlpha (0.5f)); g.fillRect (x - 1, r.getY(), 2.0f, bot - r.getY());
            const float hz = e[(size_t) i];
            const String lab = hz >= 1000 ? String (hz / 1000.0f, hz >= 10000 ? 0 : 1) + "k Hz" : String (roundToInt (hz)) + " Hz";
            g.setFont (Theme::mono (9.0f));
            const float w = (float) GlyphArrangement::getStringWidthInt (g.getCurrentFont(), lab) + 8.0f;
            g.setColour (Theme::text); g.fillRoundedRectangle (x - w / 2, bot - 16, w, 12, 2.0f);
            g.setColour (Colour (0xff07090b)); g.drawText (lab, Rectangle<float> (x - w / 2, bot - 16, w, 12), Justification::centred);
        }
        if (! mbOn)
        {
            g.setColour (Colour (0x99050607)); g.fillRect (r);
            g.setColour (Theme::amber); g.setFont (Theme::sans (13.0f, true));
            g.drawText (String (juce::CharPointer_UTF8 ("MULTIBAND BYPASSED \xc2\xb7 DYN EQ")), r, Justification::centred);
        }
        }
        if (p.analyzerMode.load() == 0) paintMeterStrip (g);
    }

    void paintMeterStrip (Graphics& g)
    {
        auto& p = ed.proc;
        auto s = getLocalBounds().toFloat().reduced (4).removeFromRight (112);
        auto lv = [] (float db) { return jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
        auto meters = s.removeFromTop (68);
        ColourGradient mg (Colour (0xffe2694a), 0, meters.getY(), Colour (0xff2f9e62), 0, meters.getBottom(), false);
        mg.addColour (0.1, Colour (0xffe2c14a)); mg.addColour (0.3, Colour (0xff6ad38e));
        for (int c = 0; c < 2; ++c)
        {
            auto m = Rectangle<float> (meters.getX() + c * 12.0f, meters.getY(), 7.0f, meters.getHeight());
            g.setColour (Colour (0xff12171a)); g.fillRect (m);
            const float v = lv (lvS[(size_t) c]);
            g.setGradientFill (mg); g.fillRect (m.withTop (m.getBottom() - m.getHeight() * v));
        }
        auto gon = Rectangle<float> (meters.getX() + 26, meters.getY(), 68, 68);
        g.setColour (Colour (0xff0b0f12)); g.fillRect (gon);
        g.setColour (Colour (0xff1c2328));
        g.drawLine (gon.getCentreX(), gon.getY(), gon.getCentreX(), gon.getBottom());
        g.drawLine (gon.getX(), gon.getCentreY(), gon.getRight(), gon.getCentreY());
        g.setColour (Colour (0xbf6ad38e));
        for (size_t i = 0; i < gL.size(); ++i)
        {
            const float m = (gL[i] + gR[i]) * 0.7071f, sd = (gL[i] - gR[i]) * 0.7071f;
            const float x = gon.getCentreX() + jlimit (-1.0f, 1.0f, sd) * 32.0f, y = gon.getCentreY() - jlimit (-1.0f, 1.0f, m) * 32.0f;
            g.fillRect (x, y, 1.2f, 1.2f);
        }
        s.removeFromTop (6);
        auto row = [&] (const char* k, String v, Colour c)
        {
            auto rr = s.removeFromTop (14);
            g.setFont (Theme::mono (9.0f)); g.setColour (Colour (0xff8f8b82)); g.drawText (k, rr, Justification::left);
            g.setFont (Theme::mono (11.0f)); g.setColour (c); g.drawText (v, rr, Justification::right);
        };
        auto lufs = [] (float v) { return v <= -69.9f ? String ("-inf") : String (v, 1); };
        row ("INT", lufs (p.lufsI.load()), Colour (0xffe2c14a));
        row ("MOM", lufs (p.lufsM.load()), Theme::text);
        row ("TP", String (p.truePeakDb.load(), 1) + " dB", Theme::text);
        const float cr = p.correlation.load();
        row ("CORR", (cr >= 0 ? "+" : "") + String (cr, 2), Theme::text);
        auto bar = s.removeFromTop (6);
        g.setColour (Colour (0xff12171a)); g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (Colour (0xff6ad38e)); g.fillRect (bar.getX() + bar.getWidth() * (cr + 1) * 0.5f - 2, bar.getY(), 4.0f, bar.getHeight());
    }

    // --- interaction ---
    enum class Drag { none, thresh, xover };
    void mouseDown (const MouseEvent& e) override
    {
        auto& p = ed.proc;
        auto r = specArea();
        if (! r.contains (e.position)) { if (e.position.x > r.getRight() && e.mods.isAltDown()) p.resetIntegratedLoudness(); return; }
        const auto ed2 = edges(); const int n = p.getNumBands();
        drag = Drag::none;
        for (int i = 1; i < n; ++i)
            if (std::abs (e.position.x - xForHz (ed2[(size_t) i])) < 6.0f) { drag = Drag::xover; dragIndex = i - 1; beginGesture (ids::xover (dragIndex)); return; }
        for (int b = 0; b < n; ++b)
        {
            const float x0 = xForHz (ed2[(size_t) b]), x1 = xForHz (ed2[(size_t) b + 1]);
            if (e.position.x >= x0 && e.position.x < x1)
            {
                ed.selectBand (b);
                const float ty = yForThresh (p.apvts.getRawParameterValue (ids::band (b, "thresh"))->load());
                if (e.position.getDistanceFrom ({ 0.5f * (x0 + x1), ty }) < 12.0f || e.mods.isShiftDown())
                {
                    drag = Drag::thresh; dragIndex = b; dragStartY = e.position.y;
                    dragStartVals.clear();
                    for (int k = 0; k < n; ++k) dragStartVals.push_back (p.apvts.getRawParameterValue (ids::band (k, "thresh"))->load());
                    linked = p.apvts.getRawParameterValue (ids::mLink)->load() > 0.5f;
                    for (int k = 0; k < n; ++k) if (linked || k == b) beginGesture (ids::band (k, "thresh"));
                }
                return;
            }
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        auto& p = ed.proc;
        if (drag == Drag::xover)
        {
            const auto ed2 = edges();
            const float lo = ed2[(size_t) dragIndex] * 1.12f, hi = ed2[(size_t) dragIndex + 2] / 1.12f;
            setValue (ids::xover (dragIndex), jlimit (lo, hi, hzForX (e.position.x)));
        }
        else if (drag == Drag::thresh)
        {
            const float delta = threshForY (e.position.y) - threshForY (dragStartY);
            const int n = p.getNumBands();
            for (int k = 0; k < n; ++k)
                if (linked || k == dragIndex)
                    setValue (ids::band (k, "thresh"), jlimit (-60.0f, 0.0f, dragStartVals[(size_t) k] + delta));
        }
    }
    void mouseUp (const MouseEvent&) override
    {
        for (auto& id : gestures) if (auto* prm = ed.proc.apvts.getParameter (id)) prm->endChangeGesture();
        gestures.clear(); drag = Drag::none;
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (specArea().contains (e.position)) ed.proc.addBandAt (hzForX (e.position.x));
    }

private:
    void beginGesture (const String& id) { if (auto* prm = ed.proc.apvts.getParameter (id)) { prm->beginChangeGesture(); gestures.add (id); } }
    void setValue (const String& id, float v) { if (auto* prm = ed.proc.apvts.getParameter (id)) prm->setValueNotifyingHost (prm->convertTo0to1 (v)); }

    MultiMasterCompEditor& ed;
    static constexpr int kBars = 48;
    dsp::FFT fft; dsp::WindowingFunction<float> window;
    std::vector<float> fifo, fftData, curve, gL, gR; int fifoPos = 0, gPos = 0;
    std::array<float, kBars> bars {}, peaks {};
    std::array<float, MultiMasterCompProcessor::kMaxBands> grS {};
    std::array<float, 2> lvS { -100.0f, -100.0f };
    Drag drag = Drag::none; int dragIndex = 0; float dragStartY = 0; bool linked = false;
    std::vector<float> dragStartVals; StringArray gestures;
};
} // namespace ui

// ============================================================================ editor
static Image loadImg (const char* data, int size) { return ImageCache::getFromMemory (data, size); }

MultiMasterCompEditor::MultiMasterCompEditor (MultiMasterCompProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    // Read the remembered window size FIRST: setting up children and resize limits below
    // triggers resized(), which must not overwrite it (that was what reset the size).
    const auto saved = proc.getSavedEditorSize();
    imgTop    = loadImg (BinaryData::top_master_png, BinaryData::top_master_pngSize);
    imgRailL  = loadImg (BinaryData::railL_tight_png, BinaryData::railL_tight_pngSize);
    imgRailR  = loadImg (BinaryData::railR_tight_png, BinaryData::railR_tight_pngSize);
    imgBottom = loadImg (BinaryData::bottom_tight_png, BinaryData::bottom_tight_pngSize);
    imgKnobC  = loadImg (BinaryData::knob_cyan_clean_png, BinaryData::knob_cyan_clean_pngSize);
    imgKnobA  = loadImg (BinaryData::knob_amber_clean_png, BinaryData::knob_amber_clean_pngSize);
    imgLogo   = loadImg (BinaryData::logo_text_png, BinaryData::logo_text_pngSize);
    imgEmblem = loadImg (BinaryData::logo_emblem_png, BinaryData::logo_emblem_pngSize);

    addAndMakeVisible (canvas);
    canvas.setBounds (0, 0, MultiMasterCompProcessor::kDesignW, MultiMasterCompProcessor::kDesignH);

    // ---------------- plugin bar ----------------
    presetBox.addItemList (MultiMasterCompProcessor::getPresetNames(), 1);
    presetBox.setSelectedItemIndex (proc.currentPreset, dontSendNotification);
    presetBox.onChange = [this] { proc.loadPreset (presetBox.getSelectedItemIndex()); };
    canvas.addAndMakeVisible (presetBox); presetBox.setBounds (850, 7, 200, 26);
    {
        const int zooms[] = { 75, 100, 125, 150, 175, 200 };
        for (int i = 0; i < 6; ++i) zoomBox.addItem (String (zooms[i]) + "%", zooms[i]);
        zoomBox.setTooltip ("Window size");
        zoomBox.onChange = [this]
        {
            const int z = zoomBox.getSelectedId();
            if (z > 0) setSize (roundToInt (MultiMasterCompProcessor::kDesignW * z / 100.0), roundToInt (MultiMasterCompProcessor::kDesignH * z / 100.0));
        };
        canvas.addAndMakeVisible (zoomBox); zoomBox.setBounds (770, 7, 74, 26);
    }
    for (auto* b : { &btnA, &btnB })
    {
        canvas.addAndMakeVisible (*b); b->setClickingTogglesState (false);
        b->setColour (TextButton::buttonColourId, Colour (0xff0b0c0e)); b->setColour (TextButton::buttonOnColourId, ui::Theme::cyan);
        b->setColour (TextButton::textColourOnId, Colour (0xff0b0c0e)); b->setColour (TextButton::textColourOffId, ui::Theme::textDim);
    }
    btnA.setBounds (1058, 7, 30, 26); btnB.setBounds (1092, 7, 30, 26);
    btnA.onClick = [this] { proc.switchAB (0); }; btnB.onClick = [this] { proc.switchAB (1); };
    canvas.addAndMakeVisible (btnPower); btnPower.setBounds (1130, 7, 96, 26); btnPower.setClickingTogglesState (true);
    btnPower.setColour (TextButton::buttonColourId, Colour (0xff0b0c0e)); btnPower.setColour (TextButton::buttonOnColourId, Colour (0xff2a1a08));
    btnPower.setColour (TextButton::textColourOnId, ui::Theme::amber); btnPower.setColour (TextButton::textColourOffId, ui::Theme::textDim);
    buttonAtt.push_back (std::make_unique<BA> (proc.apvts, ids::mPower, btnPower));

    // ---------------- master knobs (pointers only; knobs are in the picture) ----------------
    const float cx[5] = { 190.f, 309.5f, 833.5f, 943.5f, 1054.5f };
    ui::NeonKnob* mk[5] = { &mThresh, &mRatio, &mAttack, &mRelease, &mMakeup };
    const String mid[5] = { ids::mThresh, ids::mRatio, ids::mAttack, ids::mRelease, ids::mMakeup };
    const bool cyanK[5] = { true, true, false, false, true };
    for (int i = 0; i < 5; ++i)
    {
        auto& k = *mk[i];
        canvas.addAndMakeVisible (k);
        k.setBounds (roundToInt (cx[i] - 44), 211 + 40 - 44, 88, 88);
        k.innerR = 14; k.outerR = 31; k.lineW = 4;
        k.core = cyanK[i] ? ui::Theme::cyanCore : ui::Theme::amberCore; k.glow = cyanK[i] ? ui::Theme::cyan : ui::Theme::amber;
        masterAtt.push_back (std::make_unique<SA> (proc.apvts, mid[i], k));
        auto* prm = proc.apvts.getParameter (mid[i]);
        k.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    }
    mRatio.stepAngles = { -60.f, 0.f, 60.f };
    mAttack.stepAngles = { -135.f, -81.f, -27.f, 27.f, 81.f, 135.f };
    mRelease.stepAngles = { -135.f, -67.5f, 0.f, 67.5f, 135.f };
    mThresh.formatter = [] (double v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; };
    mMakeup.formatter = [this] (double v)
    {
        if (proc.apvts.getRawParameterValue (ids::mAutoMk)->load() > 0.5f) return "AUTO +" + String (proc.masterAutoMakeupDb.load(), 1);
        return "+" + String (v, 1) + " dB";
    };
    mRatio.formatter = [] (double v) { const char* s[] = { "2:1", "4:1", "10:1" }; return String (s[jlimit (0, 2, roundToInt (v))]); };
    mAttack.formatter = [this] (double v)
    {
        if (proc.apvts.getRawParameterValue (ids::mFast)->load() > 0.5f) return String ("FAST");
        const char* s[] = { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" }; return String (s[jlimit (0, 5, roundToInt (v))]);
    };
    mRelease.formatter = [] (double v) { const char* s[] = { "0.1 s", "0.3 s", "0.6 s", "1.2 s", "AUTO" }; return String (s[jlimit (0, 4, roundToInt (v))]); };

    // ---------------- buttons that are part of the picture ----------------
    auto mkBtn = [this] (std::unique_ptr<ui::GlowButton>& b, const char* name, int x, int y, int w, int h, Colour c)
    {
        b = std::make_unique<ui::GlowButton> (name, c); canvas.addAndMakeVisible (*b); b->setBounds (x, y + 40, w, h);
    };
    mkBtn (bSelect, "Select next band", 161, 274, 54, 25, ui::Theme::cyan);
    mkBtn (bBypass, "Bypass master compressor", 242, 274, 54, 25, ui::Theme::cyan);
    mkBtn (bLink, "Link band thresholds", 338, 274, 48, 25, ui::Theme::text);
    mkBtn (bMeter, "Meter: master or selected band", 411, 274, 50, 25, ui::Theme::cyan);
    mkBtn (bAutoMk, "Auto makeup", 398, 202, 48, 24, ui::Theme::amber);
    mkBtn (bAutoRel, "Auto release", 776, 274, 48, 25, ui::Theme::amber);
    mkBtn (bFast, "Fast attack", 845, 274, 79, 25, ui::Theme::amber);
    mkBtn (bDyn, "Multiband on/off (DYN EQ)", 944, 274, 52, 25, ui::Theme::amber);
    mkBtn (bSc, "Sidechain high-pass", 1031, 274, 48, 25, ui::Theme::text);
    buttonAtt.push_back (std::make_unique<BA> (proc.apvts, ids::mBypass, *bBypass));
    buttonAtt.push_back (std::make_unique<BA> (proc.apvts, ids::mLink, *bLink));
    buttonAtt.push_back (std::make_unique<BA> (proc.apvts, ids::mAutoMk, *bAutoMk));
    buttonAtt.push_back (std::make_unique<BA> (proc.apvts, ids::mFast, *bFast));
    buttonAtt.push_back (std::make_unique<BA> (proc.apvts, ids::mbOn, *bDyn));
    buttonAtt.push_back (std::make_unique<BA> (proc.apvts, ids::mScOn, *bSc));
    bSelect->setClickingTogglesState (false);
    bSelect->onClick = [this] { selectBand ((proc.selectedBand.load() + 1) % jmax (1, proc.getNumBands())); };
    bMeter->setToggleState (proc.meterSource.load() == 1, dontSendNotification);
    bMeter->onClick = [this] { proc.meterSource = bMeter->getToggleState() ? 1 : 0; };
    bAutoRel->setClickingTogglesState (false);
    bAutoRel->onClick = [this]
    {
        auto* prm = proc.apvts.getParameter (ids::mRelease);
        const int cur = (int) proc.apvts.getRawParameterValue (ids::mRelease)->load();
        const int next = cur == 4 ? prevReleaseChoice : 4;
        if (cur != 4) prevReleaseChoice = cur;
        prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 ((float) next)); prm->endChangeGesture();
    };

    canvas.addAndMakeVisible (vu); vu.setBounds (504, 150 + 40, 232, 110); vu.setInterceptsMouseClicks (false, false);

    // ---------------- band unit ----------------
    const int bandY = 365;
    const char* labels[6] = { "THRESH", "RATIO", "ATTACK", "RELEASE", "MIX", "MAKEUP" };
    for (int i = 0; i < 6; ++i)
    {
        auto& k = bk[i];
        const bool cy = i < 3;
        k.image = cy ? imgKnobC : imgKnobA;
        k.pivot = cy ? Point<float> (0.423f, 0.524f) : Point<float> (0.56f, 0.536f);
        k.innerR = 4; k.outerR = 21; k.lineW = 3.5f;
        k.core = cy ? ui::Theme::cyanCore : ui::Theme::amberCore; k.glow = cy ? ui::Theme::cyan : ui::Theme::amber;
        k.setName (labels[i]);
        canvas.addAndMakeVisible (k);
        const int x = cy ? 58 + i * 84 : 938 + (i - 3) * 84;
        k.setBounds (x, bandY + 13 + 30 + 18, 72, 72);
    }
    bk[0].formatter = [] (double v) { return String (v, 1) + " dB"; };
    bk[1].formatter = [] (double v) { return String (v, 1) + ":1"; };
    bk[2].formatter = [] (double v) { return v < 10 ? String (v, 1) + " ms" : String (roundToInt (v)) + " ms"; };
    bk[3].formatter = [] (double v) { return v >= 1.5 ? String ("AUTO") : (v >= 1.0 ? String (v, 2) + " s" : String (roundToInt (v * 1000)) + " ms"); };
    bk[4].formatter = [] (double v) { return String (roundToInt (v)) + " %"; };
    bk[5].formatter = [] (double v) { return (v >= 0 ? "+" : "") + String (v, 1) + " dB"; };

    bSolo = std::make_unique<ui::GlowButton> ("S", ui::Theme::cyan); bSolo->drawLabel = true; bSolo->setButtonText ("S");
    bBandByp = std::make_unique<ui::GlowButton> ("BYP", ui::Theme::amber); bBandByp->drawLabel = true; bBandByp->setButtonText ("BYP");
    canvas.addAndMakeVisible (*bSolo); canvas.addAndMakeVisible (*bBandByp); canvas.addAndMakeVisible (bRemove);
    bSolo->setBounds (226, bandY + 13, 24, 22); bBandByp->setBounds (254, bandY + 13, 34, 22); bRemove.setBounds (292, bandY + 13, 22, 22);
    bRemove.onClick = [this] { proc.removeBand (proc.selectedBand.load()); };

    for (auto* b : { &bModeMM, &bModeRack, &bAdd, &bRemove })
    {
        b->setColour (TextButton::buttonColourId, Colour (0xff0b0c0e)); b->setColour (TextButton::buttonOnColourId, ui::Theme::cyan);
        b->setColour (TextButton::textColourOffId, ui::Theme::textDim); b->setColour (TextButton::textColourOnId, Colour (0xff07090b));
        b->setColour (ComboBox::outlineColourId, Colour (0xff3a3d42));
    }
    bModeRack.setColour (TextButton::buttonOnColourId, ui::Theme::amber);
    canvas.addAndMakeVisible (bModeMM); canvas.addAndMakeVisible (bModeRack); canvas.addAndMakeVisible (bAdd);
    bModeMM.setBounds (938, bandY + 14, 78, 20); bModeRack.setBounds (1016, bandY + 14, 44, 20); bAdd.setBounds (1112, bandY + 13, 66, 22);
    bModeMM.setConnectedEdges (Button::ConnectedOnRight); bModeRack.setConnectedEdges (Button::ConnectedOnLeft);
    bModeMM.onClick = [this] { proc.analyzerMode = 0; };
    bModeRack.onClick = [this] { proc.analyzerMode = 1; };
    bAdd.onClick = [this] { proc.addBandInWidestGap(); };

    display = std::make_unique<ui::BandDisplay> (*this);
    canvas.addAndMakeVisible (*display);
    display->setBounds (314, bandY + 13, 608, 184);

    rebindBandKnobs();

    // ---------------- resizable, remembers its size ----------------
    sizeReady = false;
    setResizable (true, true);
    setResizeLimits (620, 320, 2480, 1280);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) MultiMasterCompProcessor::kDesignW / MultiMasterCompProcessor::kDesignH);
    setSize (jlimit (620, 2480, saved.x), jlimit (320, 1280, saved.y));
    sizeReady = true;
    proc.setSavedEditorSize (getWidth(), getHeight());
    updateZoomBox();
    startTimerHz (30);
}

MultiMasterCompEditor::~MultiMasterCompEditor() { stopTimer(); }

void MultiMasterCompEditor::resized()
{
    const float s = (float) getWidth() / (float) MultiMasterCompProcessor::kDesignW;
    canvas.setTransform (AffineTransform::scale (s));
    if (sizeReady)
    {
        proc.setSavedEditorSize (getWidth(), getHeight());
        updateZoomBox();
    }
}

void MultiMasterCompEditor::updateZoomBox()
{
    const int pct = roundToInt (100.0 * getWidth() / MultiMasterCompProcessor::kDesignW);
    bool exact = false;
    for (int z : { 75, 100, 125, 150, 175, 200 }) if (std::abs (pct - z) <= 1) { zoomBox.setSelectedId (z, dontSendNotification); exact = true; }
    if (! exact) zoomBox.setText (String (pct) + "%", dontSendNotification);
}

void MultiMasterCompEditor::selectBand (int b)
{
    proc.selectedBand = jlimit (0, proc.getNumBands() - 1, b);
    rebindBandKnobs();
}

void MultiMasterCompEditor::rebindBandKnobs()
{
    const int b = jlimit (0, proc.getNumBands() - 1, proc.selectedBand.load());
    proc.selectedBand = b;
    if (b == boundBand) return;
    bandAtt.clear();
    const char* pn[6] = { "thresh", "ratio", "attack", "release", "mix", "makeup" };
    for (int i = 0; i < 6; ++i)
    {
        bandAtt.push_back (std::make_unique<SA> (proc.apvts, ids::band (b, pn[i]), bk[i]));
        bk[i].setDoubleClickReturnValue (true, proc.apvts.getParameter (ids::band (b, pn[i]))->convertFrom0to1 (proc.apvts.getParameter (ids::band (b, pn[i]))->getDefaultValue()));
    }
    soloAtt = std::make_unique<BA> (proc.apvts, ids::band (b, "solo"), *bSolo);
    bandBypAtt = std::make_unique<BA> (proc.apvts, ids::band (b, "bypass"), *bBandByp);
    boundBand = b;
    canvas.repaint();
}

void MultiMasterCompEditor::timerCallback()
{
    const int n = proc.getNumBands();
    if (n != lastNumBands || proc.selectedBand.load() != boundBand || proc.selectedBand.load() >= n)
    {
        lastNumBands = n; boundBand = -1; rebindBandKnobs();
    }
    bModeMM.setToggleState (proc.analyzerMode.load() == 0, dontSendNotification);
    bModeRack.setToggleState (proc.analyzerMode.load() == 1, dontSendNotification);
    bAutoRel->setToggleState ((int) proc.apvts.getRawParameterValue (ids::mRelease)->load() == 4, dontSendNotification);
    bMeter->setToggleState (proc.meterSource.load() == 1, dontSendNotification);
    btnA.setToggleState (proc.getABSlot() == 0, dontSendNotification);
    btnB.setToggleState (proc.getABSlot() == 1, dontSendNotification);
    bRemove.setEnabled (n > 1); bAdd.setEnabled (n < MultiMasterCompProcessor::kMaxBands);

    const bool bandSrc = proc.meterSource.load() == 1;
    const int sel = proc.selectedBand.load();
    vu.setGr (bandSrc ? proc.bandGrDb[sel].load() : proc.masterGrDb.load(), bandSrc ? "BAND " + String (sel + 1) : "MASTER BUS");
    vu.tick();
    display->update();

    // GR light: on above 1 dB of reduction, off below 0.3 dB, fading between
    const float gr = -proc.masterGrDb.load();
    if (gr > 1.0f) ledTarget = 1.0f; else if (gr < 0.3f) ledTarget = 0.0f;
    const float newLed = ledLevel + (ledTarget - ledLevel) * 0.25f;
    if (std::abs (newLed - ledLevel) > 0.005f) { ledLevel = newLed; canvas.repaint (405, 212, 40, 24); }

    // knob readouts and band header: redraw only when their text changes
    String sig;
    for (auto* k : { &mThresh, &mRatio, &mAttack, &mRelease, &mMakeup }) sig << k->formatValue() << "|";
    for (auto& k : bk) sig << k.formatValue() << "|";
    sig << proc.selectedBand.load() << "|" << n;
    for (int i = 0; i < n - 1; ++i) sig << "|" << roundToInt (proc.getCrossoverHz (i));
    if (sig != lastReadouts) { lastReadouts = sig; canvas.repaint(); }
}

// ============================================================================ canvas painting
void MultiMasterCompEditor::Canvas::paint (Graphics& g)
{
    auto& e = ed;
    const int W = MultiMasterCompProcessor::kDesignW;
    g.fillAll (Colour (0xff0e0f11));
    // plugin bar
    g.setColour (ui::Theme::panel); g.fillRect (0, 0, W, 40);
    g.setColour (Colour (0xff2a2c30)); g.drawHorizontalLine (39, 0, (float) W);
    g.setColour (Colour (0xffd9b45a)); g.setFont (ui::Theme::orbitron (15.0f));
    g.drawText ("MULTI MASTER COMP", 16, 0, 260, 40, Justification::centredLeft);
    g.setColour (ui::Theme::textDim); g.setFont (ui::Theme::sans (11.5f));
    g.drawText ("MULTIBAND + MASTER BUS COMPRESSOR", 262, 0, 300, 40, Justification::centredLeft);

    // top unit (master bus compressor picture)
    g.drawImage (e.imgTop, Rectangle<float> (0, 40, (float) W, 325));
    g.setColour (Colour (0xffe6e4df)); g.setFont (ui::Theme::sans (15.0f));
    g.drawText ("RATIO", Rectangle<float> (270, 145 + 40, 80, 18), Justification::centred);
    g.setFont (ui::Theme::sans (10.0f, true)); g.setColour (Colour (0xffcfcbc2));
    g.drawText ("GR", Rectangle<float> (404, 156 + 40, 40, 12), Justification::centred);
    g.setFont (ui::Theme::mono (10.0f)); g.setColour (Colour (0xffe6e4df));
    g.drawText ("2", Rectangle<float> (249, 179 + 40, 20, 12), Justification::centred);
    g.drawText ("4", Rectangle<float> (299, 160 + 40, 20, 12), Justification::centred);
    g.drawText ("10", Rectangle<float> (350, 179 + 40, 24, 12), Justification::centred);
    const float led = e.ledLevel;   // 0..1, faded in the timer
    g.setColour (Colour (0xff3a2a18).interpolatedWith (Colour (0xffffb347), led)); g.fillRoundedRectangle (417, 180 + 40, 15, 6, 2);
    if (led > 0.02f) { g.setColour (Colour (0xffffb347).withAlpha (0.33f * led)); g.fillRoundedRectangle (413, 176 + 40, 23, 14, 5); }
    g.drawImage (e.imgLogo, Rectangle<float> (530, 273 + 40, 180, 11));
    g.drawImage (e.imgEmblem, Rectangle<float> (60, 191 + 40, 88, 40), RectanglePlacement::centred);   // MC emblem left of Threshold

    // band unit: rails (tiled) + panel
    const float bandY = 365;
    for (float y = bandY; y < bandY + 210; y += 210)
    {
        g.drawImage (e.imgRailL, Rectangle<float> (0, y, 36, 210));
        g.drawImage (e.imgRailR, Rectangle<float> ((float) W - 40, y, 40, 210));
    }
    auto panel = Rectangle<float> (36, bandY, (float) W - 76, 210);
    g.setGradientFill (ColourGradient (Colour (0xff1c1d20), 0, bandY, Colour (0xff101113), 0, bandY + 210, false));
    g.fillRoundedRectangle (panel, 3.0f);
    g.setColour (Colour (0xff34363a)); g.drawHorizontalLine ((int) bandY, panel.getX(), panel.getRight());
    for (auto pt : { Point<float> (panel.getX() + 11, bandY + 11), Point<float> (panel.getRight() - 11, bandY + 11),
                     Point<float> (panel.getX() + 11, bandY + 199), Point<float> (panel.getRight() - 11, bandY + 199) })
    { g.setColour (Colour (0xff2c2e32)); g.fillEllipse (pt.x - 4, pt.y - 4, 8, 8); }

    // selected band header
    const int n = e.proc.getNumBands(), sel = jlimit (0, n - 1, e.proc.selectedBand.load());
    g.setColour (ui::Theme::bandColour (sel)); g.setFont (ui::Theme::sans (13.0f, true));
    g.drawText ("BAND " + String (sel + 1), Rectangle<float> (58, bandY + 13, 64, 22), Justification::centredLeft);
    std::vector<float> ed2 { 20.0f }; for (int i = 0; i < n - 1; ++i) ed2.push_back (e.proc.getCrossoverHz (i)); ed2.push_back (20000.0f);
    auto fmt = [] (float hz) { return hz >= 1000 ? String (hz / 1000.0f, hz >= 10000 ? 0 : 1) + "k" : String (roundToInt (hz)); };
    g.setColour (ui::Theme::textDim); g.setFont (ui::Theme::mono (10.0f));
    g.drawText (fmt (ed2[(size_t) sel]) + " - " + fmt (ed2[(size_t) sel + 1]) + " Hz", Rectangle<float> (118, bandY + 13, 106, 22), Justification::centredLeft);

    // bottom of the rack
    g.drawImage (e.imgBottom, Rectangle<float> (0, 575, (float) W, 65));
}

void MultiMasterCompEditor::Canvas::paintOverChildren (Graphics& g)
{
    // knob labels and value readouts
    auto& e = ed;
    ui::NeonKnob* mk[5] = { &e.mThresh, &e.mRatio, &e.mAttack, &e.mRelease, &e.mMakeup };
    g.setFont (ui::Theme::mono (11.0f));
    for (auto* k : mk)
    {
        const String v = k->formatValue();
        const float w = (float) GlyphArrangement::getStringWidthInt (g.getCurrentFont(), v) + 12.0f;
        auto r = Rectangle<float> ((float) k->getBounds().getCentreX() - w / 2, 252 + 40, w, 15);
        g.setColour (Colour (0xbf07090b)); g.fillRoundedRectangle (r, 2.0f);
        g.setColour (k->glow); g.drawText (v, r, Justification::centred);
    }
    for (auto& k : e.bk)
    {
        auto b = k.getBounds().toFloat();
        g.setColour (ui::Theme::text); g.setFont (ui::Theme::sans (12.0f, true));
        g.drawText (k.getName(), Rectangle<float> (b.getX() - 10, b.getY() - 18, b.getWidth() + 20, 15), Justification::centred);
        g.setFont (ui::Theme::mono (10.0f));
        const String v = k.formatValue();
        const float w = (float) GlyphArrangement::getStringWidthInt (g.getCurrentFont(), v) + 10.0f;
        auto r = Rectangle<float> (b.getCentreX() - w / 2, b.getBottom() + 3, w, 14);
        g.setColour (Colour (0xff07090b)); g.fillRoundedRectangle (r, 2.0f);
        g.setColour (Colour (0xff2c2f33)); g.drawRoundedRectangle (r, 2.0f, 1.0f);
        g.setColour (k.glow); g.drawText (v, r, Justification::centred);
    }
}
