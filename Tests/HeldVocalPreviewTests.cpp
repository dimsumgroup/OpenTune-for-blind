#include "Utils/NoteAudition.h"
#include <cmath>
#include <cstdio>

int main()
{
    constexpr int rate = 48000;
    constexpr float backing = 0.125f;
    const OpenTune::ContentKey vocal{OpenTune::DomainKind::StandaloneClip, 1, 0};
    juce::AudioBuffer<float> phrase(2, 4801);
    for (int i = 0; i < phrase.getNumSamples(); ++i) {
        const float value = 0.5f * std::sin(juce::MathConstants<double>::twoPi * i / 48.0);
        for (int ch = 0; ch < 2; ++ch)
            phrase.setSample(ch, i, value);
    }
    OpenTune::NoteAudition audition;
    audition.play(phrase, rate, 0, phrase.getNumSamples(), vocal, true);
    juce::AudioBuffer<float> output(2, 240);
    auto measure = [&](float ratio, int expectedCrossings) {
        audition.setLoopPitchRatio(ratio);
        int crossings = 0;
        float previous = 0;
        for (int block = 0; block < 120; ++block) {
            audition.beginAudioBlock();
            if (audition.previewContentForBlock() != vocal)
                return false;
            output.clear();
            // Put backing on one side only. An isolated mono vocal must match on both sides.
            juce::FloatVectorOperations::fill(output.getWritePointer(1), backing, output.getNumSamples());
            audition.mixPreparedBlock(output, output.getNumSamples(), rate);
            for (int i = 0; i < output.getNumSamples(); ++i) {
                const float value = output.getSample(0, i);
                if (block > 0 && output.getSample(1, i) != value)
                    return false;
                if (block >= 20 && previous <= 0.0f && value > 0.0f)
                    ++crossings;
                previous = value;
            }
        }
        return std::abs(crossings - expectedCrossings) <= 2;
    };
    // Count zero crossings over half a second, well beyond the 100-ms source.
    if (!measure(1.0f, 500) || !measure(2.0f, 1000) || !measure(0.5f, 250))
        return 1;
    audition.stop();
    audition.beginAudioBlock();
    output.clear();
    audition.mixPreparedBlock(output, output.getNumSamples(), rate);
    output.clear();
    audition.beginAudioBlock();
    audition.mixPreparedBlock(output, output.getNumSamples(), rate);
    output.clear();
    audition.beginAudioBlock();
    audition.mixPreparedBlock(output, output.getNumSamples(), rate);
    if (audition.previewContentForBlock().isValid() || output.getMagnitude(0, output.getNumSamples()) > 0.0f)
        return 2;
    // A one-shot issued right after a hold must use its native pitch and end.
    audition.play(phrase, rate, 0, 201, vocal);
    audition.beginAudioBlock();
    juce::FloatVectorOperations::fill(output.getWritePointer(1), backing, output.getNumSamples());
    audition.mixPreparedBlock(output, output.getNumSamples(), rate);
    for (int i = 0; i < output.getNumSamples(); ++i)
        if (std::abs(output.getSample(1, i) - output.getSample(0, i) - backing) > 1.0e-6f)
            return 4;
    if (audition.previewContentForBlock().isValid() || output.getMagnitude(0, 201) == 0.0f)
        return 3;
    std::puts("Held vocal preview: pitch, looping, backing isolation, release and one-shot mix passed.");
    return 0;
}
