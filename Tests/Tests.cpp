// Pruebas de comportamiento del procesador. Se ejecutan en CI antes de publicar el .vst3.
#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cstdio>
#include <cstdlib>
#include <new>

// --- contador de asignaciones para verificar el hilo de audio --------------------
static thread_local bool countAllocations = false;
static std::atomic<int> allocations { 0 };

void* operator new (std::size_t size)
{
    if (countAllocations) ++allocations;
    if (void* p = std::malloc (size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t size) { return operator new (size); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

namespace
{
constexpr double rate = 48000.0;
int failures = 0;

void check (bool ok, const char* name, double value = 0.0)
{
    std::printf ("%s  %-62s %.6f\n", ok ? "PASS" : "FAIL", name, value);
    if (! ok) ++failures;
}

void set (DynamicChainProcessor& p, const char* id, float value)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

struct Signal { float amplitude = 0.0f; double frequency = 100.0; };

struct Result
{
    std::vector<float> in, out;
    float maxAbsGain = 0.0f, minGain = 0.0f, maxGain = 0.0f;
    bool finite = true;
};

/** Procesa 'seconds' con senos en Main y Sidechain, en bloques de tamaño variable. */
Result run (DynamicChainProcessor& p, double seconds, Signal main, Signal side,
            std::function<void (int)> beforeBlock = {})
{
    Result result;
    const int total = (int) (seconds * rate);
    juce::AudioBuffer<float> storage (p.getTotalNumInputChannels(), 1024);
    juce::MidiBuffer midi;
    juce::Random random (7);

    for (int position = 0, block = 0; position < total; ++block)
    {
        const int n = juce::jmin (total - position, 1 + random.nextInt (1024));
        juce::AudioBuffer<float> buffer (storage.getArrayOfWritePointers(), storage.getNumChannels(), n);

        for (int i = 0; i < n; ++i)
        {
            const double t = (position + i) / rate;
            const float m = main.amplitude * (float) std::sin (2.0 * dc::pi * main.frequency * t);
            const float s = side.amplitude * (float) std::sin (2.0 * dc::pi * side.frequency * t);

            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, ch < 2 ? m : s);

            result.in.push_back (m);
        }

        if (beforeBlock) beforeBlock (block);

        countAllocations = true;
        p.processBlock (buffer, midi);
        countAllocations = false;

        for (int i = 0; i < n; ++i)
        {
            const float v = buffer.getSample (0, i);
            result.finite = result.finite && std::isfinite (v);
            result.out.push_back (v);
        }

        const float gain = p.gainReductionDb.load();
        result.minGain = juce::jmin (result.minGain, gain);
        result.maxGain = juce::jmax (result.maxGain, gain);
        result.maxAbsGain = juce::jmax (result.maxAbsGain, std::abs (gain));
        position += n;
    }

    return result;
}

float maxError (const Result& r, int delay, int from = 0)
{
    float error = 0.0f;
    for (size_t i = (size_t) juce::jmax (from, delay); i < r.out.size(); ++i)
        error = juce::jmax (error, std::abs (r.out[i] - r.in[i - (size_t) delay]));
    return error;
}

/** Mayor segunda diferencia: un clic la dispara muy por encima de la de un seno. */
float roughness (const std::vector<float>& x, int from)
{
    float worst = 0.0f;
    for (size_t i = (size_t) from + 2; i < x.size(); ++i)
        worst = juce::jmax (worst, std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
    return worst;
}

std::unique_ptr<DynamicChainProcessor> make()
{
    auto p = std::make_unique<DynamicChainProcessor>();
    p->setRateAndBufferSizeDetails (rate, 1024);
    p->prepareToPlay (rate, 1024);
    return p;
}
} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const Signal loud { 0.5f, 100.0 }, silent {};

    {
        auto p = make();
        check (p->getBusCount (true) == 2 && p->getBusCount (false) == 1, "buses: Main + Sidechain de entrada, Main de salida");
        check (p->getChannelCountOfBus (true, 1) == 2, "bus Sidechain estereo");
    }
    {
        auto p = make();                               // EXT por defecto
        set (*p, ids::threshold, -60.0f);
        const auto r = run (*p, 1.0, loud, silent);
        check (r.maxAbsGain == 0.0f, "EXT sin sidechain: 0 dB aunque Main este fuerte", r.maxAbsGain);
        check (maxError (r, 0) < 1.0e-5f, "EXT sin sidechain: salida igual a la entrada", maxError (r, 0));
        check (! p->sidechainActive.load(), "indicador No SC Signal activo");
    }
    {
        auto p = make();
        set (*p, ids::mode, 1.0f);
        const auto r = run (*p, 1.0, loud, silent);
        check (r.maxAbsGain == 0.0f, "EXPAND + EXT sin sidechain: 0 dB", r.maxAbsGain);
    }
    {
        auto p = make();
        const auto r = run (*p, 1.0, loud, loud);
        check (r.minGain < -10.0f && r.minGain >= -12.001f, "EXT con sidechain: reduce y respeta RANGE -12 dB", r.minGain);
        check (p->sidechainActive.load(), "sidechain detectado");

        const auto after = run (*p, 3.0, loud, silent);
        check (std::abs (p->gainReductionDb.load()) < 0.001f, "al cortar el sidechain vuelve a 0 dB", p->gainReductionDb.load());
    }
    {
        auto p = make();
        set (*p, ids::scSource, 0.0f);                 // IN
        const auto r = run (*p, 1.0, loud, silent);
        check (r.minGain < -6.0f, "IN: responde a Main", r.minGain);
    }
    {
        auto p = make();
        set (*p, ids::range, 9.0f);
        const auto r = run (*p, 1.0, loud, loud);
        check (r.maxGain > 7.0f && r.maxGain <= 9.001f, "RANGE positivo: realza hasta +9 dB", r.maxGain);
    }
    {
        auto p = make();
        const auto r = run (*p, 1.0, { 0.5f, 5000.0 }, { 0.5f, 5000.0 });
        check (r.maxAbsGain < 0.5f, "LOW/SUB ignora un sidechain de 5 kHz", r.maxAbsGain);
    }

    for (int os = 0; os < 3; ++os)
    {
        auto p = std::make_unique<DynamicChainProcessor>();
        set (*p, ids::lookahead, 5.0f);
        set (*p, ids::oversampling, (float) os);
        p->setRateAndBufferSizeDetails (rate, 1024);
        p->prepareToPlay (rate, 1024);
        const int latency = p->getLatencySamples();
        check (os == 0 ? latency == 240 : latency > 240, "PDC: latencia reportada (lookahead + oversampling)", latency);
        const auto r = run (*p, 0.5, loud, silent);
        const float error = maxError (r, latency, 2000);
        check (error < (os == 0 ? 1.0e-5f : 0.01f), "PDC: la salida coincide con la entrada retrasada", error);
    }

    {
        auto p = make();
        set (*p, ids::bypass, 1.0f);
        p->prepareToPlay (rate, 1024);
        const auto r = run (*p, 0.5, loud, loud);
        check (maxError (r, 0) < 1.0e-6f, "bypass transparente", maxError (r, 0));
    }

    for (int slope = 0; slope < 4; ++slope)
    {
        // Respuesta medida frente a la curva que dibuja la interfaz (IN, ganancia estable).
        auto p = make();
        set (*p, ids::bandMode, 2.0f);
        set (*p, ids::fullLo, 200.0f);
        set (*p, ids::fullHi, 2000.0f);
        set (*p, ids::slope, (float) slope);
        set (*p, ids::scFilter, 1.0f);
        set (*p, ids::threshold, -90.0f);
        set (*p, ids::ratio, 1.0f);
        set (*p, ids::release, 1.0f);
        p->prepareToPlay (rate, 1024);
        double worst = 0.0;

        for (double f : { 60.0, 200.0, 632.0, 2000.0, 9000.0 })
        {
            p->prepareToPlay (rate, 1024);
            const auto r = run (*p, 1.0, { 0.25f, f }, { 0.5f, 1000.0 });
            float peak = 0.0f;
            for (size_t i = r.out.size() - 9600; i < r.out.size(); ++i)
                peak = juce::jmax (peak, std::abs (r.out[i]));
            const double measured = 20.0 * std::log10 (peak / 0.25);
            const double expected = dc::bandResponseDb (f, rate, { slope, false, dc::ChannelMode::stereo },
                                                        200.0, 2000.0, 1.0, -12.0);
            worst = juce::jmax (worst, std::abs (measured - expected));
        }

        check (worst < 0.2, "respuesta medida = curva teorica (error max en dB)", worst);
    }

    {
        auto p = make();
        set (*p, ids::scSource, 0.0f);
        const float smooth = roughness (run (*p, 0.5, loud, silent).out, 4800);
        p->prepareToPlay (rate, 1024);
        const auto r = run (*p, 2.0, loud, silent, [&p] (int block)
        {
            if (block % 9 == 0)  set (*p, ids::bandMode, (float) ((block / 9) % 3));
            if (block % 13 == 0) set (*p, ids::slope, (float) ((block / 13) % 4));
            if (block % 17 == 0) set (*p, ids::scSource, (float) ((block / 17) % 2));
            if (block % 23 == 0) set (*p, ids::mode, (float) ((block / 23) % 2));
            if (block % 29 == 0) set (*p, ids::stereoMode, (float) ((block / 29) % 3));
        });
        const float rough = roughness (r.out, 4800);
        check (r.finite && rough < juce::jmax (0.004f, smooth * 8.0f), "cambios de modo sin clics (2a diferencia max)", rough);
    }

    {
        auto p = make();
        juce::Random random (1234);
        bool finite = true;

        for (int pass = 0; pass < 150; ++pass)
        {
            for (auto* param : p->getParameters())
                param->setValueNotifyingHost (random.nextFloat());

            p->refreshLatency();
            finite = finite && run (*p, 0.05, { 0.9f, 20.0 + random.nextInt (18000) },
                                    { 0.9f, 20.0 + random.nextInt (18000) }).finite;
        }

        check (finite, "150 combinaciones aleatorias: sin NaN ni infinitos");
    }

    check (allocations.load() == 0, "cero asignaciones dentro de processBlock", allocations.load());

    {
        auto a = make();
        set (*a, ids::threshold, -47.0f);
        set (*a, ids::audition, 2.0f);
        juce::MemoryBlock state;
        a->getStateInformation (state);
        auto b = make();
        b->setStateInformation (state.getData(), (int) state.getSize());
        check (std::abs (b->apvts.getRawParameterValue (ids::threshold)->load() + 47.0f) < 0.05f, "estado guardado y restaurado");
        check (b->apvts.getRawParameterValue (ids::audition)->load() == 0.0f, "audition no se restaura activada");
    }

    // Opcional: DymanicChainTests captura.png [expert]
    if (argc > 1)
    {
        auto p = make();
        p->apvts.state.setProperty ("expertOpen", argc > 2, nullptr);
        std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
        auto* view = dynamic_cast<DynamicChainView*> (editor->getChildComponent (0));
        juce::Random noise (5);
        juce::AudioBuffer<float> buffer (4, 512);
        juce::MidiBuffer midi;
        float lp = 0.0f;
        double phase = 0.0;

        for (int frame = 0; frame < 120; ++frame)
        {
            for (int i = 0; i < 512; ++i)
            {
                lp += 0.08f * (noise.nextFloat() - 0.5f - lp);
                phase += 2.0 * dc::pi * 80.0 / rate;
                const float tone = 0.25f * (float) std::sin (phase);
                const float white = 0.05f * (noise.nextFloat() - 0.5f);
                for (int ch = 0; ch < 4; ++ch)
                    buffer.setSample (ch, i, ch < 2 ? lp + white + 0.3f * tone : tone + 0.3f * lp);
            }

            p->processBlock (buffer, midi);

            for (auto* child : view->getChildren())
                if (auto* spectrum = dynamic_cast<SpectrumComponent*> (child))
                    spectrum->tick();
        }

        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }

    std::printf ("\n%d fallo(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
