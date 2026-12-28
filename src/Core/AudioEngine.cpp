#include "AudioEngine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace m35
{
namespace
{

constexpr double pi = 3.14159265358979323846;
constexpr int maxVoices = 64;

float clamp (float value, float low, float high)
{
    return std::max (low, std::min (high, value));
}

double clamp (double value, double low, double high)
{
    return std::max (low, std::min (high, value));
}

int positiveModulo (int value, int modulus)
{
    if (modulus <= 0) return 0;
    const auto result = value % modulus;
    return result < 0 ? result + modulus : result;
}

float readSample (const SampleData& sample, double position, int channel)
{
    if (! sample.valid()) return 0.0f;
    const auto last = static_cast<double> (sample.size() - 1);
    const auto p = clamp (position, 0.0, last);
    const auto index = static_cast<std::size_t> (p);
    const auto next = std::min (index + 1, static_cast<std::size_t> (sample.size() - 1));
    const auto fraction = static_cast<float> (p - std::floor (p));
    const auto& left = sample.left;
    const auto stereo = channel == 1 && sample.channels > 1 && ! sample.right.empty()
                        && next < sample.right.size();
    const auto& right = stereo ? sample.right : left;
    const auto a = stereo ? right[index] : left[index];
    const auto b = stereo ? right[next] : left[next];
    return a + (b - a) * fraction;
}

std::vector<float> computeWaveformPeaksImpl (const SampleData& sample, int numberOfPeaks)
{
    const auto count = std::clamp (numberOfPeaks, 1, 4096);
    std::vector<float> peaks (static_cast<std::size_t> (count), 0.0f);
    if (! sample.valid()) return peaks;

    const auto length = sample.size();
    for (int i = 0; i < count; ++i)
    {
        const auto begin = static_cast<std::size_t> (static_cast<long long> (i) * length / count);
        const auto end = std::max (begin + 1, static_cast<std::size_t> (static_cast<long long> (i + 1) * length / count));
        auto peak = 0.0f;
        for (auto j = begin; j < std::min (end, static_cast<std::size_t> (length)); ++j)
        {
            const auto value = std::abs (sample.left[j]);
            if (std::isfinite (value)) peak = std::max (peak, value);
        }
        peaks[static_cast<std::size_t> (i)] = peak;
    }
    return peaks;
}

class Biquad final
{
public:
    void reset() { z1_ = z2_ = 0.0f; }

    void setIdentity()
    {
        // Keep the delay/state intact when automation crosses a bypass point.
        b0_ = 1.0f; b1_ = b2_ = a1_ = a2_ = 0.0f;
    }

    void setLowPass (double cutoff, double sampleRate)
    {
        setLowPassHighPass (cutoff, sampleRate, true);
    }

    void setHighPass (double cutoff, double sampleRate)
    {
        setLowPassHighPass (cutoff, sampleRate, false);
    }

    void setLowShelf (double gainDb, double sampleRate)
    {
        if (std::abs (gainDb) < 0.001f) { setIdentity(); return; }
        const auto a = std::pow (10.0, gainDb / 40.0);
        const auto frequency = clamp (200.0, 10.0, sampleRate * 0.45);
        const auto omega = 2.0 * pi * frequency / sampleRate;
        const auto cosine = std::cos (omega);
        const auto alpha = std::sin (omega) * 0.5;
        const auto sqrtA = std::sqrt (a);
        set (a * ((a + 1.0) - (a - 1.0) * cosine + 2.0 * sqrtA * alpha),
             2.0 * a * ((a - 1.0) - (a + 1.0) * cosine),
             a * ((a + 1.0) - (a - 1.0) * cosine - 2.0 * sqrtA * alpha),
             (a + 1.0) + (a - 1.0) * cosine + 2.0 * sqrtA * alpha,
             -2.0 * ((a - 1.0) + (a + 1.0) * cosine),
             (a + 1.0) + (a - 1.0) * cosine - 2.0 * sqrtA * alpha);
    }

    void setHighShelf (double gainDb, double sampleRate)
    {
        if (std::abs (gainDb) < 0.001f) { setIdentity(); return; }
        const auto a = std::pow (10.0, gainDb / 40.0);
        const auto frequency = clamp (8000.0, 10.0, sampleRate * 0.45);
        const auto omega = 2.0 * pi * frequency / sampleRate;
        const auto cosine = std::cos (omega);
        const auto alpha = std::sin (omega) * 0.5;
        const auto sqrtA = std::sqrt (a);
        set (a * ((a + 1.0) + (a - 1.0) * cosine + 2.0 * sqrtA * alpha),
             -2.0 * a * ((a - 1.0) + (a + 1.0) * cosine),
             a * ((a + 1.0) + (a - 1.0) * cosine - 2.0 * sqrtA * alpha),
             (a + 1.0) - (a - 1.0) * cosine + 2.0 * sqrtA * alpha,
             2.0 * ((a - 1.0) - (a + 1.0) * cosine),
             (a + 1.0) - (a - 1.0) * cosine - 2.0 * sqrtA * alpha);
    }

    void setPeaking (double gainDb, double sampleRate)
    {
        if (std::abs (gainDb) < 0.001f) { setIdentity(); return; }
        const auto a = std::pow (10.0, gainDb / 40.0);
        const auto frequency = clamp (1000.0, 10.0, sampleRate * 0.45);
        const auto omega = 2.0 * pi * frequency / sampleRate;
        const auto cosine = std::cos (omega);
        const auto alpha = std::sin (omega) * 0.5;
        set (1.0 + alpha * a, -2.0 * cosine, 1.0 - alpha * a,
             1.0 + alpha / a, -2.0 * cosine, 1.0 - alpha / a);
    }

    float process (float input)
    {
        const auto output = b0_ * input + z1_;
        z1_ = b1_ * input - a1_ * output + z2_;
        z2_ = b2_ * input - a2_ * output;
        if (std::abs (output) < 1.0e-20f) return 0.0f;
        return output;
    }

private:
    float b0_ = 1.0f, b1_ = 0.0f, b2_ = 0.0f, a1_ = 0.0f, a2_ = 0.0f;
    float z1_ = 0.0f, z2_ = 0.0f;

    void set (double b0, double b1, double b2, double a0, double a1, double a2)
    {
        b0_ = static_cast<float> (b0 / a0);
        b1_ = static_cast<float> (b1 / a0);
        b2_ = static_cast<float> (b2 / a0);
        a1_ = static_cast<float> (a1 / a0);
        a2_ = static_cast<float> (a2 / a0);
        // Coefficient updates are block-rate and must not clear filter history.
    }

    void setLowPassHighPass (double cutoff, double sampleRate, bool lowPass)
    {
        cutoff = clamp (cutoff, 10.0, sampleRate * 0.45);
        const auto omega = 2.0 * pi * cutoff / sampleRate;
        const auto cosine = std::cos (omega);
        const auto alpha = std::sin (omega) / (2.0 * 0.70710678118);
        if (lowPass)
            set ((1.0 - cosine) * 0.5, 1.0 - cosine, (1.0 - cosine) * 0.5,
                 1.0 + alpha, -2.0 * cosine, 1.0 - alpha);
        else
            set ((1.0 + cosine) * 0.5, -(1.0 + cosine), (1.0 + cosine) * 0.5,
                 1.0 + alpha, -2.0 * cosine, 1.0 - alpha);
    }
};

class DelayLine final
{
public:
    void setSize (int size)
    {
        data_.assign (static_cast<std::size_t> (std::max (2, size)), 0.0f);
        index_ = 0;
    }

    void clear() { std::fill (data_.begin(), data_.end(), 0.0f); index_ = 0; }

    float read (double delayFrames) const
    {
        if (data_.empty()) return 0.0f;
        const auto size = static_cast<double> (data_.size());
        auto position = static_cast<double> (index_) - clamp (delayFrames, 1.0, size - 2.0);
        while (position < 0.0) position += size;
        while (position >= size) position -= size;
        const auto first = static_cast<std::size_t> (position);
        const auto second = (first + 1) % data_.size();
        const auto fraction = static_cast<float> (position - std::floor (position));
        return data_[first] + (data_[second] - data_[first]) * fraction;
    }

    void write (float value)
    {
        if (data_.empty()) return;
        data_[index_] = value;
        index_ = (index_ + 1) % data_.size();
    }

private:
    std::vector<float> data_;
    std::size_t index_ = 0;
};

class Comb final
{
public:
    void setSize (int size) { line_.setSize (size); }
    void clear() { line_.clear(); damp_ = 0.0f; }
    float process (float input, double delay, float feedback, float damp)
    {
        const auto output = line_.read (delay);
        damp_ = output * (1.0f - damp) + damp_ * damp;
        line_.write (input + damp_ * feedback);
        return output;
    }
private:
    DelayLine line_;
    float damp_ = 0.0f;
};

class AllPass final
{
public:
    void setSize (int size) { line_.setSize (size); }
    void clear() { line_.clear(); }
    void setCoefficient (float value) { coefficient_ = clamp (value, -0.95f, 0.95f); }
    float process (float input)
    {
        const auto delayed = line_.read (delayFrames_);
        line_.write (input + delayed * coefficient_);
        return delayed - coefficient_ * input;
    }
    void setDelay (double frames) { delayFrames_ = frames; }
private:
    DelayLine line_;
    float coefficient_ = 0.0f;
    double delayFrames_ = 1.0;
};

struct ChannelState final
{
    Biquad lowShelf, mid, highShelf, lowPass, highPass;
    DelayLine chorus, flanger, delay;
    AllPass phaserA, phaserB;
    std::array<Comb, 4> combs;
    std::array<AllPass, 2> reverbAllPass;
    float compressorEnvelope = 0.0f;
    float compressorGain = 1.0f;

    void prepare (double sampleRate)
    {
        const auto sr = static_cast<int> (sampleRate);
        chorus.setSize (static_cast<int> (sampleRate * 0.06) + 1024);
        flanger.setSize (static_cast<int> (sampleRate * 0.025) + 512);
        delay.setSize (static_cast<int> (sampleRate * 2.0) + 1024);
        phaserA.setSize (static_cast<int> (sampleRate * 0.02) + 512);
        phaserB.setSize (static_cast<int> (sampleRate * 0.02) + 512);
        phaserA.setDelay (sampleRate * 0.004);
        phaserB.setDelay (sampleRate * 0.007);
        const std::array<int, 4> combDelays { 1557, 1617, 1491, 1422 };
        for (std::size_t i = 0; i < combs.size(); ++i)
            combs[i].setSize (static_cast<int> (combDelays[i] * sampleRate / 44100.0) + 1024);
        reverbAllPass[0].setSize (static_cast<int> (225 * sampleRate / 44100.0) + 512);
        reverbAllPass[1].setSize (static_cast<int> (556 * sampleRate / 44100.0) + 512);
        reverbAllPass[0].setDelay (225 * sampleRate / 44100.0);
        reverbAllPass[1].setDelay (556 * sampleRate / 44100.0);
        (void) sr;
        clear();
    }

    void clear()
    {
        lowShelf.setIdentity(); mid.setIdentity(); highShelf.setIdentity();
        lowPass.setIdentity(); highPass.setIdentity();
        lowShelf.reset(); mid.reset(); highShelf.reset(); lowPass.reset(); highPass.reset();
        chorus.clear(); flanger.clear(); delay.clear();
        phaserA.clear(); phaserB.clear();
        for (auto& comb : combs) comb.clear();
        for (auto& allPass : reverbAllPass) allPass.clear();
        compressorEnvelope = 0.0f;
        compressorGain = 1.0f;
    }

    float process (float input, const EngineParameters& parameters, double sampleRate,
                   double delayFrames, double chorusModulation, double flangerModulation,
                   double phaserModulation)
    {
        const auto& fx = parameters.effects;
        auto x = input;
        if (fx.distortion > 0.0001f)
        {
            const auto drive = 1.0f + fx.distortion * 24.0f;
            const auto shaped = std::tanh (drive * x) / std::tanh (drive);
            x = input + (shaped - input) * fx.distortion;
        }

        x = lowShelf.process (x);
        x = mid.process (x);
        x = highShelf.process (x);
        if (fx.low_pass > 0.0001f) x = lowPass.process (x);
        if (fx.high_pass > 0.0001f) x = highPass.process (x);

        const auto dryChorus = x;
        const auto chorusDelay = 0.018 * sampleRate + chorusModulation * 0.003 * sampleRate;
        const auto chorusWet = chorus.read (chorusDelay);
        chorus.write (dryChorus);
        x = dryChorus + chorusWet * fx.chorus * 0.55f;

        const auto dryFlanger = x;
        const auto flangerDelay = 0.004 * sampleRate + (flangerModulation + 1.0) * 0.0015 * sampleRate;
        const auto flangerWet = flanger.read (flangerDelay);
        flanger.write (dryFlanger + flangerWet * fx.flanger * 0.45f);
        x = dryFlanger + flangerWet * fx.flanger * 0.65f;

        phaserA.setCoefficient (0.72f * phaserModulation);
        phaserB.setCoefficient (-0.72f * phaserModulation);
        const auto phased = phaserB.process (phaserA.process (x));
        x = x + (phased - x) * fx.phaser * 0.7f;

        const auto dryDelay = x;
        const auto delayed = delay.read (delayFrames);
        delay.write (dryDelay + delayed * fx.delay * 0.65f);
        x = dryDelay + delayed * fx.delay;

        if (fx.reverb > 0.0001f)
        {
            const auto dryReverb = x;
            const auto feedback = 0.68f + fx.reverb * 0.22f;
            auto wet = combs[0].process (dryReverb, 1557 * sampleRate / 44100.0, feedback, 0.18f);
            wet += combs[1].process (dryReverb, 1617 * sampleRate / 44100.0, feedback, 0.22f);
            wet += combs[2].process (dryReverb, 1491 * sampleRate / 44100.0, feedback, 0.16f);
            wet += combs[3].process (dryReverb, 1422 * sampleRate / 44100.0, feedback, 0.20f);
            wet *= 0.25f;
            wet = reverbAllPass[1].process (reverbAllPass[0].process (wet));
            x = dryReverb + wet * fx.reverb * 0.8f;
        }

        if (fx.compressor > 0.0001f)
        {
            const auto detector = std::max (std::abs (x), compressorEnvelope * 0.9995f);
            compressorEnvelope = detector;
            const auto threshold = std::max (0.05f, 0.9f - fx.compressor * 0.75f);
            const auto ratio = 1.0f + fx.compressor * 11.0f;
            auto target = 1.0f;
            if (detector > threshold) target = std::pow (detector / threshold, 1.0f / ratio - 1.0f);
            const auto coefficient = target < compressorGain ? 0.002f : 0.0005f;
            compressorGain += (target - compressorGain) * coefficient;
            x *= compressorGain * (1.0f + fx.compressor * 0.25f);
        }
        else
        {
            compressorEnvelope *= 0.9995f;
            compressorGain += (1.0f - compressorGain) * 0.001f;
        }
        return x;
    }
};

struct EffectsState final
{
    std::array<ChannelState, 2> channels;
    double sampleRate = 44100.0;
    double delayFrames = 22050.0;
    double chorusPhase = 0.0;
    double flangerPhase = 0.0;
    double phaserPhase = 0.0;

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        for (auto& channel : channels) channel.prepare (sampleRate);
        chorusPhase = flangerPhase = phaserPhase = 0.0;
    }

    void beginBlock (const EngineParameters& parameters, double tempo)
    {
        const auto& fx = parameters.effects;
        for (auto& channel : channels)
        {
            channel.lowShelf.setLowShelf (fx.eq_low * 12.0, sampleRate);
            channel.mid.setPeaking (fx.eq_mid * 12.0, sampleRate);
            channel.highShelf.setHighShelf (fx.eq_high * 12.0, sampleRate);
            if (fx.low_pass > 0.0001f)
                channel.lowPass.setLowPass (20000.0 * std::pow (0.005, fx.low_pass), sampleRate);
            else channel.lowPass.setIdentity();
            if (fx.high_pass > 0.0001f)
                channel.highPass.setHighPass (20.0 * std::pow (1000.0, fx.high_pass), sampleRate);
            else channel.highPass.setIdentity();
        }
        delayFrames = clamp (60.0 / std::max (20.0, tempo) * 0.375, 0.01, 1.5) * sampleRate;
    }

    void processSample (float& left, float& right, const EngineParameters& parameters, double tempo)
    {
        chorusPhase += 2.0 * pi * 0.32 / sampleRate;
        flangerPhase += 2.0 * pi * 0.17 / sampleRate;
        phaserPhase += 2.0 * pi * 0.23 / sampleRate;
        if (chorusPhase > 2.0 * pi) chorusPhase -= 2.0 * pi;
        if (flangerPhase > 2.0 * pi) flangerPhase -= 2.0 * pi;
        if (phaserPhase > 2.0 * pi) phaserPhase -= 2.0 * pi;
        const auto chorusMod = std::sin (chorusPhase);
        const auto flangerMod = std::sin (flangerPhase);
        const auto phaserMod = std::sin (phaserPhase);
        left = channels[0].process (left, parameters, sampleRate, delayFrames,
                                    chorusMod, flangerMod, phaserMod);
        right = channels[1].process (right, parameters, sampleRate, delayFrames,
                                     chorusMod, flangerMod, phaserMod);
        (void) tempo;
    }
};

enum class EnvelopeStage { Attack, Decay, Sustain, Release, Done };

struct Voice final
{
    struct Grain
    {
        double source = 0.0;
        int age = 0;
        bool active = false;
    };

    const SampleData* sample = nullptr;
    int sampleIndex = 0;
    std::uint64_t creationOrder = 0;
    int note = 60;
    float velocity = 1.0f;
    float volume = 1.0f;
    float pan = 0.0f;
    double position = 0.0;
    double startFrame = 0.0;
    double endFrame = 1.0;
    double rate = 1.0;
    double direction = 1.0;
    double timeStretch = 1.0;
    double outputSampleRate = 44100.0;
    bool reverse = false;
    bool loop = false;
    bool gated = false;
    bool active = false;
    bool holding = false;
    bool granular = false;
    bool sourceExhausted = false;
    EnvelopeStage stage = EnvelopeStage::Attack;
    float envelopeValue = 0.0f;
    float releaseStart = 0.0f;
    float rightValue = 0.0f;
    std::array<Grain, 2> grains {};
    double nextGrainSource = 0.0;
    int nextGrain = 0;
    int grainCountdown = 0;
    int grainLength = 2048;
    int grainHop = 1024;
};

void beginRelease (Voice& voice, const EngineParameters& parameters)
{
    if (! voice.active || voice.stage == EnvelopeStage::Release || voice.stage == EnvelopeStage::Done) return;
    voice.releaseStart = voice.envelopeValue;
    voice.stage = EnvelopeStage::Release;
    if (parameters.envelope.release <= 0.0f || voice.releaseStart <= 0.0001f)
    {
        voice.active = false;
        voice.stage = EnvelopeStage::Done;
        voice.envelopeValue = 0.0f;
    }
}

void updateEnvelope (Voice& voice, const EngineParameters& parameters, double sampleRate)
{
    const auto& adsr = parameters.envelope;
    switch (voice.stage)
    {
        case EnvelopeStage::Attack:
            if (adsr.attack <= 0.0001f)
            {
                voice.envelopeValue = 1.0f;
                voice.stage = adsr.decay <= 0.0001f ? EnvelopeStage::Sustain : EnvelopeStage::Decay;
                if (voice.stage == EnvelopeStage::Sustain) voice.envelopeValue = adsr.sustain;
            }
            else
            {
                voice.envelopeValue += 1.0f / static_cast<float> (adsr.attack * sampleRate);
                if (voice.envelopeValue >= 1.0f)
                {
                    voice.envelopeValue = 1.0f;
                    voice.stage = adsr.decay <= 0.0001f ? EnvelopeStage::Sustain : EnvelopeStage::Decay;
                    if (voice.stage == EnvelopeStage::Sustain) voice.envelopeValue = adsr.sustain;
                }
            }
            break;
        case EnvelopeStage::Decay:
            if (adsr.decay <= 0.0001f) voice.envelopeValue = adsr.sustain;
            else voice.envelopeValue -= (1.0f - adsr.sustain) / static_cast<float> (adsr.decay * sampleRate);
            if (voice.envelopeValue <= adsr.sustain)
            {
                voice.envelopeValue = adsr.sustain;
                voice.stage = EnvelopeStage::Sustain;
            }
            break;
        case EnvelopeStage::Sustain:
            voice.envelopeValue = adsr.sustain;
            break;
        case EnvelopeStage::Release:
            if (adsr.release <= 0.0001f || voice.releaseStart <= 0.0001f)
            {
                voice.active = false;
                voice.stage = EnvelopeStage::Done;
                voice.envelopeValue = 0.0f;
            }
            else
            {
                voice.envelopeValue -= voice.releaseStart / static_cast<float> (adsr.release * sampleRate);
                if (voice.envelopeValue <= 0.0f)
                {
                    voice.active = false;
                    voice.stage = EnvelopeStage::Done;
                    voice.envelopeValue = 0.0f;
                }
            }
            break;
        case EnvelopeStage::Done:
            voice.active = false;
            break;
    }
}

double grainSourceRate (const Voice& voice)
{
    const auto stretch = std::max (0.05, voice.timeStretch);
    // In a BPM-synchronised loop, the inter-grain advance must remain
    // voice.rate. Stretch changes the local grain rate, not the loop period.
    return voice.rate * (voice.loop ? stretch : 1.0);
}

void initialiseGrains (Voice& voice)
{
    const auto length = voice.sample != nullptr ? voice.sample->size() : 0;
    const auto sourceRate = std::max (0.01, std::abs (grainSourceRate (voice)));
    voice.grainLength = static_cast<int> (clamp (length / 4.0 / sourceRate, 64.0, 2048.0));
    voice.grainHop = std::max (1, voice.grainLength / 2);
    voice.grains = {};
    voice.nextGrain = 0;
    voice.grainCountdown = 0;
    voice.nextGrainSource = voice.position;
    voice.sourceExhausted = false;
    voice.granular = true;
}

double wrapFrame (double position, double start, double end)
{
    const auto length = std::max (1.0, end - start);
    if (position >= end)
    {
        position = start + std::fmod (position - start, length);
        if (position >= end) position = start;
    }
    else if (position < start)
    {
        position = end - std::fmod (start - position, length);
        if (position >= end) position = start;
        if (position < start) position = end - 1.0;
    }
    return position;
}

float renderDirect (Voice& voice, const EngineParameters& parameters)
{
    auto value = 0.0f;
    auto right = 0.0f;
    if (! voice.holding)
    {
        value = readSample (*voice.sample, voice.position, 0);
        right = readSample (*voice.sample, voice.position, 1);
        voice.position += voice.direction * voice.rate;
        if (voice.loop && (voice.position >= voice.endFrame || voice.position < voice.startFrame))
            voice.position = wrapFrame (voice.position, voice.startFrame, voice.endFrame);
        else if (voice.direction > 0.0 && voice.position >= voice.endFrame)
        {
            voice.position = voice.endFrame - 1.0;
            voice.holding = true;
            if (voice.gated)
            {
                voice.stage = EnvelopeStage::Sustain;
                voice.envelopeValue = parameters.envelope.sustain;
            }
            else beginRelease (voice, parameters);
        }
        else if (voice.direction < 0.0 && voice.position < voice.startFrame)
        {
            voice.position = voice.startFrame;
            voice.holding = true;
            if (voice.gated)
            {
                voice.stage = EnvelopeStage::Sustain;
                voice.envelopeValue = parameters.envelope.sustain;
            }
            else beginRelease (voice, parameters);
        }
    }
    else
    {
        value = readSample (*voice.sample, voice.position, 0);
        right = readSample (*voice.sample, voice.position, 1);
    }
    updateEnvelope (voice, parameters, voice.outputSampleRate);
    const auto gain = voice.active ? voice.envelopeValue : 0.0f;
    voice.rightValue = right * gain;
    return value * gain;
}

float renderGrains (Voice& voice, const EngineParameters& parameters)
{
    const auto sourceRate = grainSourceRate (voice);
    if (voice.grainCountdown <= 0 && ! voice.sourceExhausted)
    {
        const auto slot = voice.nextGrain++ % 2;
        voice.grains[static_cast<std::size_t> (slot)] = { voice.nextGrainSource, 0, true };
        const auto advance = voice.direction * sourceRate * (voice.grainHop / std::max (0.05, voice.timeStretch));
        const auto next = voice.nextGrainSource + advance;
        if (voice.loop) voice.nextGrainSource = wrapFrame (next, voice.startFrame, voice.endFrame);
        else if (next >= voice.endFrame || next < voice.startFrame) voice.sourceExhausted = true;
        else voice.nextGrainSource = next;
        voice.grainCountdown = voice.grainHop;
    }
    if (voice.grainCountdown > 0) --voice.grainCountdown;

    auto value = 0.0f;
    auto right = 0.0f;
    auto currentPosition = voice.position;
    auto currentAge = -1;
    for (auto& grain : voice.grains)
    {
        if (! grain.active) continue;
        const auto position = grain.source + voice.direction * grain.age * sourceRate;
        if (position < voice.startFrame || position >= voice.endFrame)
        {
            grain.active = false;
            continue;
        }
        if (grain.age > currentAge)
        {
            currentPosition = position;
            currentAge = grain.age;
        }
        const auto phase = static_cast<double> (grain.age + 0.5) / voice.grainLength;
        const auto window = static_cast<float> (std::sin (pi * phase) * std::sin (pi * phase));
        value += readSample (*voice.sample, position, 0) * window;
        right += readSample (*voice.sample, position, 1) * window;
        if (++grain.age >= voice.grainLength) grain.active = false;
    }
    if (currentAge >= 0) voice.position = currentPosition;

    const auto anyGrain = voice.grains[0].active || voice.grains[1].active;
    if (! anyGrain && voice.sourceExhausted)
    {
        // Continue the release with the final frame instead of cutting a
        // granular tail abruptly. renderVoice will use the direct holder.
        voice.granular = false;
        voice.holding = true;
        voice.position = voice.direction > 0.0 ? voice.endFrame - 1.0 : voice.startFrame;
        if (voice.gated)
        {
            voice.stage = EnvelopeStage::Sustain;
            voice.envelopeValue = parameters.envelope.sustain;
        }
        else beginRelease (voice, parameters);
    }
    updateEnvelope (voice, parameters, voice.outputSampleRate);
    const auto gain = voice.active ? voice.envelopeValue : 0.0f;
    voice.rightValue = right * gain;
    return value * gain;
}

float renderVoice (Voice& voice, const EngineParameters& parameters)
{
    if (! voice.active || voice.sample == nullptr)
    {
        voice.rightValue = 0.0f;
        return 0.0f;
    }
    if (voice.holding && voice.sourceExhausted)
    {
        voice.granular = false;
        return renderDirect (voice, parameters);
    }
    voice.timeStretch = parameters.timeStretch;
    const auto wantsGrains = std::abs (parameters.timeStretch - 1.0f) > 0.001f;
    if (wantsGrains != voice.granular)
    {
        if (wantsGrains && ! voice.holding) initialiseGrains (voice);
        else
        {
            voice.granular = false;
            voice.grains = {};
        }
    }
    return voice.granular ? renderGrains (voice, parameters) : renderDirect (voice, parameters);
}

} // namespace

std::vector<float> computeWaveformPeaks (const SampleData& sample, int numberOfPeaks)
{
    return computeWaveformPeaksImpl (sample, numberOfPeaks);
}

struct AudioEngine::Impl final
{
    double sampleRate = 44100.0;
    int maxBlockSize = 512;
    double tempo = 120.0;
    EngineParameters parameters;
    // Audio-thread code never touches shared_ptr reference counts.
    std::atomic<const Runtime*> publishedRuntime { nullptr };
    std::atomic<const Runtime*> audioRuntimeHazard { nullptr };
    const Runtime* activeRuntime = nullptr; // audio-thread only
    std::atomic<int> selectedSample { -1 };
    std::atomic<int> activeVoiceCount { 0 };
    std::uint64_t nextCreationOrder = 1;
    std::array<Voice, maxVoices> voices {};
    EffectsState effects;

    void publishRuntime (const Runtime* next) noexcept
    {
        publishedRuntime.store (next, std::memory_order_seq_cst);
    }

    void synchronizeRuntime() noexcept
    {
        const Runtime* next = nullptr;
        do
        {
            next = publishedRuntime.load (std::memory_order_seq_cst);
            audioRuntimeHazard.store (next, std::memory_order_seq_cst);
        }
        while (next != publishedRuntime.load (std::memory_order_seq_cst));

        if (next == activeRuntime) return;

        // Clear every voice before acknowledging the new runtime. A voice's
        // raw sample pointer always belongs to the currently active runtime.
        for (auto& voice : voices)
        {
            voice.active = false;
            voice.sample = nullptr;
            voice.grains = {};
            voice.rightValue = 0.0f;
        }
        activeVoiceCount.store (0, std::memory_order_relaxed);
        activeRuntime = next;
    }

    void prepare (double newSampleRate, int newMaxBlockSize)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        maxBlockSize = std::max (1, newMaxBlockSize);
        for (auto& voice : voices) voice = Voice {};
        activeVoiceCount = 0;
        nextCreationOrder = 1;
        effects.prepare (sampleRate);
    }

    void setParameters (const EngineParameters& newParameters)
    {
        parameters = newParameters;
        parameters.timeStretch = clamp (parameters.timeStretch, 0.05f, 16.0f);
        parameters.masterVolume = clamp (parameters.masterVolume, 0.0f, 4.0f);
        const auto selected = selectedSample.load();
        if (selected >= 0) parameters.selectedSample = selected;
    }

    void noteOn (int note, float velocity)
    {
        note = std::clamp (note, 0, 127);
        velocity = clamp (velocity, 0.0f, 1.0f);
        if (velocity <= 0.0f) { noteOff (note); return; }
        const auto* currentRuntime = activeRuntime;
        if (currentRuntime == nullptr || currentRuntime->samples.empty()) return;
        auto p = parameters;
        const auto selectedOverride = selectedSample.load();
        if (selectedOverride >= 0) p.selectedSample = selectedOverride;

        int sampleIndex = -1;
        bool isSlice = false;
        SliceSpec slice;
        if (p.engine == EngineMode::Slices)
        {
            isSlice = true;
            const auto& mapping = currentRuntime->preset.midi_mapping;
            const auto mapped = mapping.find (note);
            const auto mappedIndex = mapped != mapping.end() ? mapped->second : -1;
            if (! currentRuntime->preset.slices.empty())
            {
                const auto& slices = currentRuntime->preset.slices;
                std::size_t index = 0;
                if (mappedIndex >= 0 && mappedIndex < static_cast<int> (slices.size())) index = static_cast<std::size_t> (mappedIndex);
                else
                {
                    const auto found = std::find_if (slices.begin(), slices.end(), [note] (const SliceSpec& item)
                    {
                        return item.note == note;
                    });
                    if (found != slices.end()) index = static_cast<std::size_t> (found - slices.begin());
                    else index = static_cast<std::size_t> (positiveModulo (note - 60, static_cast<int> (slices.size())));
                }
                slice = slices[index];
                sampleIndex = slice.sample_index;
            }
            else
            {
                const auto count = std::clamp (p.sliceCount, 1, 128);
                const auto index = mappedIndex >= 0 ? mappedIndex : positiveModulo (note - 60, count);
                const auto safeIndex = positiveModulo (index, count);
                sampleIndex = safeIndex % static_cast<int> (currentRuntime->samples.size());
                slice.note = note;
                slice.sample_index = sampleIndex;
                slice.root_note = 60 + safeIndex;
                slice.start = static_cast<float> (safeIndex) / count;
                slice.end = static_cast<float> (safeIndex + 1) / count;
            }
        }
        else if (p.engine == EngineMode::Loops)
        {
            sampleIndex = std::clamp (p.selectedSample, 0, static_cast<int> (currentRuntime->samples.size()) - 1);
        }
        else
        {
            auto bestDistance = std::numeric_limits<int>::max();
            const auto count = std::min (currentRuntime->samples.size(), currentRuntime->preset.samples.size());
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto distance = std::abs (note - currentRuntime->preset.samples[i].root_note);
                if (distance < bestDistance) { bestDistance = distance; sampleIndex = static_cast<int> (i); }
            }
            if (sampleIndex < 0) sampleIndex = 0;
        }

        if (sampleIndex < 0 || sampleIndex >= static_cast<int> (currentRuntime->samples.size())) return;
        const auto* sample = currentRuntime->samples[static_cast<std::size_t> (sampleIndex)].get();
        if (sample == nullptr || ! sample->valid()) return;
        SampleSpec spec;
        if (sampleIndex < static_cast<int> (currentRuntime->preset.samples.size())) spec = currentRuntime->preset.samples[static_cast<std::size_t> (sampleIndex)];
        auto rootNote = isSlice ? slice.root_note : spec.root_note;
        auto start = isSlice ? slice.start : spec.start;
        auto end = isSlice ? slice.end : spec.end;
        auto volume = spec.volume;
        auto pitch = spec.pitch;
        auto pan = spec.pan;
        auto reverse = spec.reverse;
        auto loop = spec.loop;
        if (sampleIndex == p.selectedSample)
        {
            rootNote = isSlice ? rootNote : p.rootNote;
            volume = p.sampleVolume;
            pitch = p.samplePitch;
            pan = p.samplePan;
            if (! isSlice) { start = p.start; end = p.end; }
            reverse = p.reverse;
            loop = p.loop;
        }

        Voice voice;
        voice.active = true;
        voice.sample = sample;
        voice.sampleIndex = sampleIndex;
        voice.note = note;
        voice.velocity = velocity;
        voice.volume = volume;
        voice.pan = clamp (pan, -1.0f, 1.0f);
        voice.startFrame = clamp (static_cast<double> (start) * sample->size(), 0.0, static_cast<double> (sample->size() - 1));
        voice.endFrame = clamp (static_cast<double> (end) * sample->size(), voice.startFrame + 1.0, static_cast<double> (sample->size()));
        voice.reverse = reverse;
        voice.direction = reverse ? -1.0 : 1.0;
        voice.position = reverse ? voice.endFrame - 1.0 : voice.startFrame;
        voice.gated = p.playback == PlaybackMode::Gated;
        voice.loop = loop || p.playback == PlaybackMode::Loop || p.engine == EngineMode::Loops;
        const auto semitones = note - rootNote + pitch + p.pitchShift;
        const auto sourceRateRatio = sample->sampleRate > 0.0 ? sampleRate / sample->sampleRate : 1.0;
        voice.rate = clamp (std::pow (2.0, semitones / 12.0) * sourceRateRatio, 0.01, 16.0);
        if (voice.loop && p.loopBeats > 0.0f)
        {
            const auto desiredFrames = sampleRate * p.loopBeats * 60.0 / std::max (20.0, tempo);
            const auto sourceFrames = std::max (1.0, voice.endFrame - voice.startFrame);
            voice.rate = clamp (sourceFrames / std::max (1.0, desiredFrames)
                                * std::pow (2.0, (pitch + p.pitchShift) / 12.0), 0.001, 32.0);
        }
        voice.timeStretch = p.timeStretch;
        voice.outputSampleRate = sampleRate;
        voice.stage = EnvelopeStage::Attack;
        voice.envelopeValue = 0.0f;
        if (p.envelope.attack <= 0.0001f)
        {
            voice.envelopeValue = 1.0f;
            voice.stage = p.envelope.decay <= 0.0001f ? EnvelopeStage::Sustain : EnvelopeStage::Decay;
            if (voice.stage == EnvelopeStage::Sustain) voice.envelopeValue = p.envelope.sustain;
        }

        voice.creationOrder = nextCreationOrder++;
        auto slot = static_cast<std::size_t> (maxVoices);
        for (std::size_t i = 0; i < voices.size(); ++i)
            if (! voices[i].active) { slot = i; break; }
        if (slot == maxVoices)
        {
            slot = 0;
            for (std::size_t i = 1; i < voices.size(); ++i)
                if (voices[i].creationOrder < voices[slot].creationOrder) slot = i;
        }
        const auto replacingActiveVoice = voices[slot].active;
        voices[slot] = std::move (voice);
        if (! replacingActiveVoice) activeVoiceCount.fetch_add (1);
    }

    void noteOff (int note)
    {
        for (auto& voice : voices)
        {
            if (! voice.active || voice.note != note) continue;
            beginRelease (voice, parameters);
            if (! voice.active) activeVoiceCount.fetch_sub (1);
        }
    }

    void allNotesOff()
    {
        for (auto& voice : voices)
        {
            if (! voice.active) continue;
            beginRelease (voice, parameters);
            if (! voice.active) activeVoiceCount.fetch_sub (1);
        }
    }

    void process (float* const* outputs, int numOutputs, int numSamples)
    {
        effects.beginBlock (parameters, tempo);
        int active = 0;
        for (int sampleIndex = 0; sampleIndex < numSamples; ++sampleIndex)
        {
            auto left = 0.0f;
            auto right = 0.0f;
            for (auto& voice : voices)
            {
                if (! voice.active) continue;
                const auto value = renderVoice (voice, parameters);
                const auto rightValue = voice.rightValue;
                const auto gain = voice.volume * voice.velocity * parameters.masterVolume;
                const auto pan = voice.pan;
                const auto leftGain = std::cos ((pan + 1.0f) * pi * 0.25f);
                const auto rightGain = std::sin ((pan + 1.0f) * pi * 0.25f);
                left += value * gain * leftGain;
                right += rightValue * gain * rightGain;
            }
            effects.processSample (left, right, parameters, tempo);
            if (numOutputs > 0 && outputs[0] != nullptr) outputs[0][sampleIndex] = left;
            if (numOutputs > 1 && outputs[1] != nullptr) outputs[1][sampleIndex] = right;
            if (numOutputs == 1 && outputs[0] != nullptr) outputs[0][sampleIndex] = (left + right) * 0.5f;
        }
        for (const auto& voice : voices) if (voice.active) ++active;
        activeVoiceCount = active;
    }

    std::vector<float> getPeaks (const Runtime* currentRuntime, int numberOfPeaks) const
    {
        if (currentRuntime == nullptr || currentRuntime->samples.empty()) return {};
        const auto selected = selectedSample.load() >= 0 ? selectedSample.load() : 0;
        const auto index = std::clamp (selected, 0, static_cast<int> (currentRuntime->samples.size()) - 1);
        const auto samplePointer = currentRuntime->samples[static_cast<std::size_t> (index)];
        const auto count = std::clamp (numberOfPeaks, 1, 4096);
        if (samplePointer == nullptr || ! samplePointer->valid())
            return std::vector<float> (static_cast<std::size_t> (count), 0.0f);

        const auto& sample = *samplePointer;
        if (sample.peaks.empty()) return computeWaveformPeaks (sample, count);
        if (sample.peaks.size() == static_cast<std::size_t> (count)) return sample.peaks;

        // Resample the loader's small cache instead of walking every audio
        // frame whenever the editor repaints or a button is pressed.
        const auto& cached = sample.peaks;
        std::vector<float> result (static_cast<std::size_t> (count), 0.0f);
        for (int i = 0; i < count; ++i)
        {
            const auto begin = static_cast<std::size_t> (static_cast<long long> (i) * static_cast<long long> (cached.size()) / count);
            const auto end = std::max (begin + 1, static_cast<std::size_t> (static_cast<long long> (i + 1) * static_cast<long long> (cached.size()) / count));
            for (auto j = begin; j < std::min (end, cached.size()); ++j)
                result[static_cast<std::size_t> (i)] = std::max (result[static_cast<std::size_t> (i)], cached[j]);
        }
        return result;
    }
};

AudioEngine::AudioEngine() : impl_ (std::make_unique<Impl>()) {}
AudioEngine::~AudioEngine() = default;

void AudioEngine::prepare (double sampleRate, int maxBlockSize) { impl_->prepare (sampleRate, maxBlockSize); }
void AudioEngine::setRuntime (std::shared_ptr<const Runtime> runtime)
{
    // Keep large buffer destruction outside the ownership mutex. The editor
    // briefly takes this mutex to read waveform peaks, so freeing a preset
    // while holding it could otherwise stall the message thread.
    std::vector<std::shared_ptr<const Runtime>> released;
    {
        std::lock_guard lock (runtimeOwnerMutex_);
        if (currentRuntimeOwner_)
            retiredRuntimeOwners_.push_back (std::move (currentRuntimeOwner_));
        currentRuntimeOwner_ = std::move (runtime);
        impl_->publishRuntime (currentRuntimeOwner_.get());

        // Only reclaim after the audio thread has acknowledged a different
        // Runtime. This setter runs on the loader/control thread.
        const auto* hazard = impl_->audioRuntimeHazard.load (std::memory_order_seq_cst);
        const auto* published = impl_->publishedRuntime.load (std::memory_order_seq_cst);
        auto it = retiredRuntimeOwners_.begin();
        while (it != retiredRuntimeOwners_.end())
        {
            if (it->get() != hazard && it->get() != published)
            {
                released.push_back (std::move (*it));
                it = retiredRuntimeOwners_.erase (it);
            }
            else ++it;
        }
    }
    // The released list is destroyed here, after the mutex is unlocked.
}
void AudioEngine::setParameters (const EngineParameters& parameters) { impl_->setParameters (parameters); }
void AudioEngine::setSelectedSample (int index) { impl_->selectedSample = index; }
void AudioEngine::setTempo (double beatsPerMinute) { impl_->tempo = beatsPerMinute > 0.0 ? beatsPerMinute : 120.0; }
void AudioEngine::noteOn (int note, float velocity)
{
    impl_->synchronizeRuntime();
    impl_->noteOn (note, velocity);
}
void AudioEngine::noteOff (int note) { impl_->noteOff (note); }
void AudioEngine::allNotesOff() { impl_->allNotesOff(); }
void AudioEngine::process (float* const* outputs, int numOutputs, int numSamples)
{
    impl_->synchronizeRuntime();
    impl_->process (outputs, numOutputs, numSamples);
}
int AudioEngine::activeVoices() const { return impl_->activeVoiceCount.load(); }
std::vector<float> AudioEngine::getPeaks (int numberOfPeaks) const
{
    // Peak extraction only copies the small cached waveform. Holding the owner
    // lock avoids making this UI-thread snapshot the last shared owner of a
    // retired runtime (which could otherwise free the whole sample on return).
    std::lock_guard lock (runtimeOwnerMutex_);
    return impl_->getPeaks (currentRuntimeOwner_.get(), numberOfPeaks);
}

} // namespace m35
