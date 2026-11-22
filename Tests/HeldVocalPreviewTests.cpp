#include "Utils/NoteAudition.h"
#include "Audio/NotePitchAudition.h"
#include "Standalone/NoteCurveDraft.h"
#include "Standalone/TrackpadPitchGesture.h"
#include <cmath>
#include <cstdio>

// Render an unsaved three-point gesture on a five-second note, then check its
// pitch from the PCM at device rate. The note starts inside a larger recording.
static bool checkDraftAudition()
{
    using namespace OpenTune;
    constexpr int rate = 24000, deviceRate = 48000, framesPerSecond = 100;
    juce::AudioBuffer<float> input(2, 6 * rate);
    input.clear();
    for (int i = 0; i < input.getNumSamples(); ++i)
        input.setSample(1, i, 0.4f * std::sin(juce::MathConstants<double>::twoPi * 220 * i / rate));
    std::vector<float> dry(600, 220);
    NoteCurveDraft draft(50, std::vector<float>(500, 220), 220, false);
    draft.draw(140, 0);
    draft.draw(10, 1200);
    draft.draw(180, 0);
    draft.draw(10, -1200);
    AuditionPitchContour contour;
    contour.firstFrame = draft.firstFrame;
    for (int f = draft.firstFrame; f <= draft.lastFrame; ++f)
        contour.hz.push_back(draft.pitchAt(f));
    const auto render = [&](double start, double end, const std::atomic<bool>* cancel) {
        return renderNotePitchPreview(input, rate, start, end, 0, deviceRate, dry.data(),
                                      static_cast<int>(dry.size()), framesPerSecond, cancel, &contour);
    };
    const auto preview = render(0.5, 5.5, nullptr);
    if (preview.sampleRate != deviceRate || preview.mono.size() != 5 * deviceRate) return false;
    const auto crossings = [&](int second) {
        int count = 0;
        for (int i = second * deviceRate + 1; i <= second * deviceRate + deviceRate / 2; ++i)
            if (preview.mono[i - 1] <= 0 && preview.mono[i] > 0) ++count;
        return count;
    };
    contour.compareOriginal = true;
    const auto pair = render(0.5, 5.5, nullptr);
    constexpr int length = 5 * deviceRate, gap = deviceRate / 4;
    if (pair.mono.size() != 2 * length + gap || pair.sampleRate != deviceRate) return false;
    if (!std::all_of(pair.mono.begin() + length, pair.mono.begin() + length + gap,
                     [](float sample) { return sample == 0.0f; })) return false;
    if (!std::equal(preview.mono.begin(), preview.mono.end(), pair.mono.begin() + length + gap)) return false;
    int dryCrossings = 0;
    for (int i = 2 * deviceRate + 1; i <= 2 * deviceRate + deviceRate / 2; ++i)
        if (pair.mono[i - 1] <= 0 && pair.mono[i] > 0) ++dryCrossings;
    if (std::abs(dryCrossings - 110) > 3) return false;
    contour.compareOriginal = false;
    const std::atomic<bool> cancelled{true};
    return std::abs(crossings(0) - 110) <= 3 && std::abs(crossings(2) - 220) <= 3
        && std::abs(crossings(4) - 110) <= 3 && render(0.5, 0.625, nullptr).mono.size() == deviceRate / 8
        && render(0.5, 5.5, &cancelled).mono.empty() && draft.cursor == 390;
}

int main()
{
    if (!checkDraftAudition()) {
        std::fputs("Whole draft pitch or duration failed.\n", stderr);
        return 11;
    }
    std::puts("Whole draft passed: source offset, pitch rise and fall, device rate, short/long notes, original/draft comparison and cancellation.");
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
    OpenTune::TrackpadPitchGesture gesture{600};
    if (gesture.centsAt(600) != 0 || gesture.centsAt(580) != 10 || gesture.centsAt(630) != -15
        || gesture.centsAt(9000) != -1200 || gesture.centsAt(-9000) != 1200)
        return 8;
    gesture.nudgeAt(580, -1);
    if (gesture.centsAt(580) != 9 || gesture.centsAt(598) != 0)
        return 9;
    // A 200-point upward move adds a semitone. Feed the actual gesture into the
    // audition mixer and count cycles at the resulting pitch on isolated vocals.
    const float ratio = std::exp2(gesture.centsAt(398) / 1200.0f);
    if (!measure(ratio, 530))
        return 10;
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
    // Compare from inside a stereo source. Each half has the same four-second cap
    // and its own fades. The original outside the selected range is silent.
    constexpr int compareRate = 1000;
    constexpr int length = 4000;
    constexpr int gap = 250;
    juce::AudioBuffer<float> original(2, 5100), corrected(1, 5000);
    original.clear();
    juce::FloatVectorOperations::fill(original.getWritePointer(0, 100), 0.5f, 5000);
    juce::FloatVectorOperations::fill(corrected.getWritePointer(0), -0.5f, 5000);
    audition.playComparison(original, 100, corrected, compareRate, vocal);
    juce::AudioBuffer<float> pair(1, 2 * length + gap + 40);
    pair.clear();
    audition.beginAudioBlock();
    if (audition.previewContentForBlock() != vocal)
        return 5;
    audition.mixPreparedBlock(pair, pair.getNumSamples(), compareRate);
    if (pair.getSample(0, 10) != 0.25f || pair.getSample(0, length - 10) != 0.25f
        || pair.getMagnitude(0, length, gap) != 0.0f
        || pair.getSample(0, length + gap + 10) != -0.5f
        || pair.getSample(0, 2 * length + gap - 10) != -0.5f
        || pair.getMagnitude(0, 2 * length + gap, 40) != 0.0f || audition.previewContentForBlock().isValid())
        return 6;
    // Space can stop a comparison in the gap, before the tuned version starts.
    audition.playComparison(original, 5090, corrected, compareRate, vocal);
    audition.beginAudioBlock();
    pair.clear();
    audition.mixPreparedBlock(pair, 20, compareRate);
    audition.stop();
    audition.beginAudioBlock();
    pair.clear();
    audition.mixPreparedBlock(pair, pair.getNumSamples(), compareRate);
    if (pair.getMagnitude(0, pair.getNumSamples()) != 0.0f || audition.previewContentForBlock().isValid())
        return 7;
    std::puts("Original/tuned comparison: source offset, order, silence, duration cap and cancellation passed.");
    std::puts("Held vocal preview: pitch, looping, backing isolation, release and one-shot mix passed.");
    return 0;
}
