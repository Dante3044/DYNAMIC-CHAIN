#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>

namespace dc
{
/** FIFO SPSC sin locks: el hilo de audio escribe, la interfaz lee.
    Si la interfaz está cerrada y se llena, las muestras nuevas se descartan. */
class SampleFifo
{
public:
    void push (const float* data, int numSamples) noexcept
    {
        const auto scope = fifo.write (juce::jmin (numSamples, fifo.getFreeSpace()));

        for (int i = 0; i < scope.blockSize1; ++i) buffer[(size_t) (scope.startIndex1 + i)] = data[i];
        for (int i = 0; i < scope.blockSize2; ++i) buffer[(size_t) (scope.startIndex2 + i)] = data[scope.blockSize1 + i];
    }

    int pull (float* destination, int maxSamples) noexcept
    {
        const auto scope = fifo.read (juce::jmin (maxSamples, fifo.getNumReady()));

        for (int i = 0; i < scope.blockSize1; ++i) destination[i] = buffer[(size_t) (scope.startIndex1 + i)];
        for (int i = 0; i < scope.blockSize2; ++i) destination[scope.blockSize1 + i] = buffer[(size_t) (scope.startIndex2 + i)];

        return scope.blockSize1 + scope.blockSize2;
    }

private:
    static constexpr int size = 1 << 15;
    juce::AbstractFifo fifo { size };
    std::array<float, size> buffer {};
};

/** FFT con ventana deslizante. Se usa solo desde el hilo de la interfaz. */
class SpectrumAnalyzer
{
public:
    static constexpr int order = 12;
    static constexpr int fftSize = 1 << order;
    static constexpr int numBins = fftSize / 2;

    SpectrumAnalyzer() { levels.fill (-100.0f); }

    void update (SampleFifo& source)
    {
        std::array<float, 1024> incoming {};

        for (int n = source.pull (incoming.data(), (int) incoming.size()); n > 0;
             n = source.pull (incoming.data(), (int) incoming.size()))
        {
            for (int i = 0; i < n; ++i)
            {
                history[(size_t) writePosition] = incoming[(size_t) i];
                writePosition = (writePosition + 1) % fftSize;
            }

            silentFrames = 0;
        }

        // Si el host deja de procesar, el espectro cae en vez de congelarse.
        if (++silentFrames > 12)
            history.fill (0.0f);

        std::array<float, 2 * fftSize> work {};

        for (int i = 0; i < fftSize; ++i)
            work[(size_t) i] = history[(size_t) ((writePosition + i) % fftSize)];

        window.multiplyWithWindowingTable (work.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (work.data());

        for (int i = 0; i < numBins; ++i)
        {
            const float db = juce::Decibels::gainToDecibels (work[(size_t) i] * 4.0f / (float) fftSize, -100.0f);
            auto& level = levels[(size_t) i];
            level += (db - level) * (db > level ? 0.6f : 0.12f);
        }
    }

    /** Nivel en dB de una columna de pantalla que cubre [f0, f1] Hz. */
    float levelBetween (double f0, double f1, double sampleRate) const noexcept
    {
        const double binWidth = sampleRate / fftSize;
        const double b0 = juce::jlimit (0.0, numBins - 2.0, f0 / binWidth);
        const double b1 = juce::jlimit (0.0, numBins - 1.0, f1 / binWidth);

        if (b1 - b0 < 1.0)
        {
            const double centre = 0.5 * (b0 + b1);
            const int i = juce::jlimit (0, numBins - 2, (int) centre);
            const float frac = (float) (centre - i);
            return levels[(size_t) i] + frac * (levels[(size_t) i + 1] - levels[(size_t) i]);
        }

        float peak = -100.0f;

        for (int i = (int) b0; i <= (int) b1; ++i)
            peak = juce::jmax (peak, levels[(size_t) i]);

        return peak;
    }

private:
    juce::dsp::FFT fft { order };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false };
    std::array<float, fftSize> history {};
    std::array<float, numBins> levels {};
    int writePosition = 0, silentFrames = 0;
};
} // namespace dc
