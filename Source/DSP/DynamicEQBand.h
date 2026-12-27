#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace dc
{
constexpr double pi = 3.14159265358979323846;
constexpr int maxSections = 4;

enum class ChannelMode { stereo = 0, mid, side };

struct Topology
{
    int slope = 1;          // 0 = 6, 1 = 12, 2 = 24, 3 = 48 dB/oct
    bool bell = false;
    ChannelMode channels = ChannelMode::stereo;

    bool operator== (const Topology& o) const noexcept { return slope == o.slope && bell == o.bell && channels == o.channels; }
    bool operator!= (const Topology& o) const noexcept { return ! (*this == o); }
};

inline int sectionsForSlope (int slope) noexcept { return slope >= 3 ? 4 : (slope == 2 ? 2 : 1); }

/** Q de cada sección de 2º orden de un Butterworth de orden 2N. */
inline double butterworthQ (int section, int numSections) noexcept
{
    return 1.0 / (2.0 * std::sin ((2.0 * section + 1.0) * pi / (4.0 * numSections)));
}

inline double prewarp (double frequency, double sampleRate) noexcept
{
    return std::tan (pi * std::min (std::max (frequency, 5.0), 0.49 * sampleRate) / sampleRate);
}

/** Coeficientes SVF TPT (Zavalishin / Simper): estables bajo modulación por muestra. */
struct SvfCoeffs
{
    double g = 0.0, k = 1.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;

    static SvfCoeffs highShelf (double t, double q, double A) noexcept
    {
        const double k = 1.0 / q;
        return { t * std::sqrt (A), k, A * A, k * (1.0 - A) * A, 1.0 - A * A };
    }

    static SvfCoeffs bell (double t, double q, double A) noexcept
    {
        const double k = 1.0 / (q * A);
        return { t, k, 1.0, k * (A * A - 1.0), 0.0 };
    }

    static SvfCoeffs highPass (double t, double q) noexcept { return { t, 1.0 / q, 1.0, -1.0 / q, -1.0 }; }
    static SvfCoeffs lowPass  (double t, double q) noexcept { return { t, 1.0 / q, 0.0, 0.0, 1.0 }; }

    /** Respuesta exacta del filtro discreto; tanW = tan(pi * f / fs). */
    std::complex<double> response (double tanW) const noexcept
    {
        const std::complex<double> s (0.0, tanW / g);
        return m0 + (m1 * s + m2) / (s * s + k * s + 1.0);
    }
};

struct SvfState
{
    double ic1 = 0.0, ic2 = 0.0;

    double process (double v0, const SvfCoeffs& c) noexcept
    {
        const double a1 = 1.0 / (1.0 + c.g * (c.g + c.k));
        const double a2 = c.g * a1;
        const double a3 = c.g * a2;
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return c.m0 * v0 + c.m1 * v1 + c.m2 * v2;
    }
};

/** Filtro TPT de un polo, usado en las pendientes de 6 dB/oct. */
struct OnePoleState
{
    double s = 0.0;

    double lowPass (double x, double g) noexcept
    {
        const double v = (x - s) * g / (1.0 + g);
        const double lp = v + s;
        s = lp + v;
        return lp;
    }
};

//==============================================================================
/** Una realización concreta de la banda.
    Forma BAND = shelf agudo (+G) en el borde inferior en serie con shelf agudo (-G)
    en el borde superior: ganancia G entre bordes, 0 dB fuera, fase mínima. */
class EqChain
{
public:
    Topology topology;

    void reset() noexcept
    {
        for (auto& channel : svf)   channel.fill ({});
        for (auto& channel : poles) channel.fill ({});
    }

    double processChannel (int ch, double x, double gainDb, double tLo, double tHi,
                           double tCentre, double q) noexcept
    {
        if (topology.bell)
            return svf[(size_t) ch][0].process (x, SvfCoeffs::bell (tCentre, q, std::pow (10.0, gainDb / 40.0)));

        if (topology.slope == 0)
        {
            const double v = std::pow (10.0, gainDb / 20.0);
            const double root = std::sqrt (v);
            const double lp1 = poles[(size_t) ch][0].lowPass (x, tLo * root);
            const double y = lp1 + v * (x - lp1);
            const double lp2 = poles[(size_t) ch][1].lowPass (y, tHi / root);
            return lp2 + (y - lp2) / v;
        }

        const int n = sectionsForSlope (topology.slope);
        const double A = std::pow (10.0, gainDb / (40.0 * n));
        const double invA = 1.0 / A;

        for (int i = 0; i < n; ++i)
        {
            const double sq = butterworthQ (i, n);
            x = svf[(size_t) ch][(size_t) i].process (x, SvfCoeffs::highShelf (tLo, sq, A));
            x = svf[(size_t) ch][(size_t) (i + maxSections)].process (x, SvfCoeffs::highShelf (tHi, sq, invA));
        }

        return x;
    }

private:
    std::array<std::array<SvfState, 2 * maxSections>, 2> svf {};
    std::array<std::array<OnePoleState, 2>, 2> poles {};
};

/** Magnitud en dB de la banda para una ganancia dada (la usa la interfaz). */
inline double bandResponseDb (double frequency, double sampleRate, const Topology& topology,
                              double lo, double hi, double q, double gainDb) noexcept
{
    const double w = prewarp (frequency, sampleRate);
    const double tLo = prewarp (lo, sampleRate), tHi = prewarp (hi, sampleRate);
    std::complex<double> h (1.0, 0.0);

    if (topology.bell)
    {
        h = SvfCoeffs::bell (prewarp (std::sqrt (lo * hi), sampleRate), q, std::pow (10.0, gainDb / 40.0)).response (w);
    }
    else if (topology.slope == 0)
    {
        const double v = std::pow (10.0, gainDb / 20.0);
        const std::complex<double> s1 (0.0, w / (tLo * std::sqrt (v)));
        const std::complex<double> s2 (0.0, w / (tHi / std::sqrt (v)));
        h = ((1.0 + v * s1) / (1.0 + s1)) * ((1.0 + s2 / v) / (1.0 + s2));
    }
    else
    {
        const int n = sectionsForSlope (topology.slope);
        const double A = std::pow (10.0, gainDb / (40.0 * n));

        for (int i = 0; i < n; ++i)
        {
            const double sq = butterworthQ (i, n);
            h *= SvfCoeffs::highShelf (tLo, sq, A).response (w);
            h *= SvfCoeffs::highShelf (tHi, sq, 1.0 / A).response (w);
        }
    }

    return 20.0 * std::log10 (std::max (std::abs (h), 1.0e-9));
}

//==============================================================================
/** Banda dinámica estéreo. Los cambios de pendiente, forma o M/S se hacen con un
    crossfade entre dos cadenas; frecuencias y ganancia se modulan directamente. */
class DynamicEQBand
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        fadeStep = (float) (1.0 / (0.02 * sampleRate));
        lastLo = lastHi = -1.0f;
        reset();
    }

    void reset() noexcept
    {
        chains[0].reset();
        chains[1].reset();
        fade = 1.0f;
    }

    void setTopology (const Topology& wanted, bool immediately) noexcept
    {
        auto& current = chains[(size_t) active];

        if (immediately)
        {
            current.topology = wanted;
            fade = 1.0f;
            return;
        }

        if (wanted != current.topology && fade >= 1.0f)
        {
            active = 1 - active;
            chains[(size_t) active].reset();
            chains[(size_t) active].topology = wanted;
            fade = 0.0f;
        }
    }

    void setShape (float lo, float hi, float newQ) noexcept
    {
        q = newQ;

        if (std::abs (lo - lastLo) > 0.0f || std::abs (hi - lastHi) > 0.0f)
        {
            lastLo = lo;
            lastHi = hi;
            tLo = prewarp (lo, sampleRate);
            tHi = prewarp (hi, sampleRate);
            tCentre = prewarp (std::sqrt ((double) lo * hi), sampleRate);
        }
    }

    void process (float& left, float& right, float gainLeftDb, float gainRightDb) noexcept
    {
        float l = left, r = right;
        render (chains[(size_t) active], l, r, gainLeftDb, gainRightDb);

        if (fade < 1.0f)
        {
            float oldL = left, oldR = right;
            render (chains[(size_t) (1 - active)], oldL, oldR, gainLeftDb, gainRightDb);
            l = oldL + fade * (l - oldL);
            r = oldR + fade * (r - oldR);
            fade = std::min (1.0f, fade + fadeStep);
        }

        left = l;
        right = r;
    }

private:
    void render (EqChain& chain, float& l, float& r, float gl, float gr) noexcept
    {
        if (chain.topology.channels == ChannelMode::stereo)
        {
            l = (float) chain.processChannel (0, l, gl, tLo, tHi, tCentre, q);
            r = (float) chain.processChannel (1, r, gr, tLo, tHi, tCentre, q);
            return;
        }

        float mid = 0.5f * (l + r), side = 0.5f * (l - r);

        if (chain.topology.channels == ChannelMode::mid)
            mid = (float) chain.processChannel (0, mid, gl, tLo, tHi, tCentre, q);
        else
            side = (float) chain.processChannel (1, side, gr, tLo, tHi, tCentre, q);

        l = mid + side;
        r = mid - side;
    }

    std::array<EqChain, 2> chains;
    int active = 0;
    double sampleRate = 44100.0, tLo = 0.01, tHi = 0.5, tCentre = 0.1;
    float q = 1.0f, fade = 1.0f, fadeStep = 0.001f, lastLo = -1.0f, lastHi = -1.0f;
};

//==============================================================================
/** Pasa-banda Butterworth (HP + LP) para el detector y la audición. */
class BandLimiter
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        reset();
    }

    void reset() noexcept
    {
        svf.fill ({});
        poles.fill ({});
    }

    void setBand (float lo, float hi, int newSlope) noexcept
    {
        slope = newSlope;
        tLo = prewarp (lo, sampleRate);
        tHi = prewarp (hi, sampleRate);
        const int n = sectionsForSlope (slope);

        for (int i = 0; i < n; ++i)
        {
            highPass[(size_t) i] = SvfCoeffs::highPass (tLo, butterworthQ (i, n));
            lowPass[(size_t) i]  = SvfCoeffs::lowPass  (tHi, butterworthQ (i, n));
        }
    }

    float process (float input) noexcept
    {
        double x = input;

        if (slope == 0)
        {
            x -= poles[0].lowPass (x, tLo);
            return (float) poles[1].lowPass (x, tHi);
        }

        for (int i = 0; i < sectionsForSlope (slope); ++i)
        {
            x = svf[(size_t) i].process (x, highPass[(size_t) i]);
            x = svf[(size_t) (i + maxSections)].process (x, lowPass[(size_t) i]);
        }

        return (float) x;
    }

private:
    std::array<SvfState, 2 * maxSections> svf {};
    std::array<OnePoleState, 2> poles {};
    std::array<SvfCoeffs, maxSections> highPass {}, lowPass {};
    double sampleRate = 44100.0, tLo = 0.01, tHi = 0.5;
    int slope = 1;
};
} // namespace dc
