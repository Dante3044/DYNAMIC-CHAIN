#pragma once

#include <algorithm>
#include <cmath>

namespace dc
{
enum class DetectorMode { peak = 0, rms, hybrid };

/** Coeficiente de un suavizador de un polo para una constante de tiempo en ms. */
inline float timeCoefficient (float milliseconds, double sampleRate) noexcept
{
    if (milliseconds <= 0.0f)
        return 0.0f;

    return std::exp (-1.0f / (0.001f * milliseconds * (float) sampleRate));
}

/** Convierte la señal llave (ya filtrada) en un nivel lineal. */
class LevelDetector
{
public:
    void prepare (double sampleRate) noexcept
    {
        rmsCoeff = timeCoefficient (10.0f, sampleRate);
        reset();
    }

    void reset() noexcept { meanSquare = 0.0f; }

    float process (float x, DetectorMode mode) noexcept
    {
        const float peak = std::abs (x);
        meanSquare = x * x + rmsCoeff * (meanSquare - x * x);

        if (mode == DetectorMode::peak)
            return peak;

        const float rms = std::sqrt (std::max (meanSquare, 0.0f));
        return mode == DetectorMode::rms ? rms : std::sqrt (peak * rms);
    }

private:
    float rmsCoeff = 0.0f, meanSquare = 0.0f;
};

/** Curva estática. Devuelve la magnitud (>= 0 dB) de modulación antes del límite RANGE.
    ratioAmount: 0 = 1:1, 1 = infinito:1. */
inline float computeDynamicAmount (float levelDb, float thresholdDb, float kneeWidthDb,
                                   float ratioAmount, bool expand) noexcept
{
    const float distance = expand ? thresholdDb - levelDb : levelDb - thresholdDb;
    float over = 0.0f;

    if (kneeWidthDb > 0.001f && std::abs (distance) < 0.5f * kneeWidthDb)
    {
        const float t = distance + 0.5f * kneeWidthDb;
        over = t * t / (2.0f * kneeWidthDb);
    }
    else if (distance > 0.0f)
    {
        over = distance;
    }

    // Compresión: 1 - 1/R. Expansión: R - 1 (limitada para que infinito sea finito).
    const float slope = expand ? std::min (ratioAmount / std::max (1.0f - ratioAmount, 0.01f), 100.0f)
                               : ratioAmount;
    return over * slope;
}

/** Envolvente attack / hold / release aplicada en el dominio de la ganancia (dB). */
class EnvelopeFollower
{
public:
    void reset() noexcept
    {
        value = 0.0f;
        holdLeft = 0;
    }

    float process (float target, float attackCoeff, float releaseCoeff, int holdSamples) noexcept
    {
        if (target >= value)
        {
            value = target + attackCoeff * (value - target);
            holdLeft = holdSamples;
        }
        else if (holdLeft > 0)
        {
            holdLeft = std::min (holdLeft, holdSamples) - 1;
        }
        else
        {
            value = target + releaseCoeff * (value - target);
        }

        if (value < 1.0e-5f)
            value = 0.0f;

        return value;
    }

private:
    float value = 0.0f;
    int holdLeft = 0;
};
} // namespace dc
