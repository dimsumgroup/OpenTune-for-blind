#include "NoteAudition.h"

namespace OpenTune {

void NoteAudition::play(const juce::AudioBuffer<float>& source, double sourceSampleRate,
                        int startSample, int numSamples, ContentKey replaceContent, bool loop, float initialRatio)
{
    playClip(source, sourceSampleRate, startSample, numSamples, replaceContent, loop, initialRatio, nullptr);
}

void NoteAudition::playComparison(const juce::AudioBuffer<float>& original, int originalStart,
                                  const juce::AudioBuffer<float>& tunedNote, double sampleRate, ContentKey content)
{
    if (tunedNote.getNumChannels() > 0)
        playClip(original, sampleRate, originalStart, tunedNote.getNumSamples(), content, false, 1.0f, &tunedNote);
}

void NoteAudition::playClip(const juce::AudioBuffer<float>& source, double sourceSampleRate,
                            int startSample, int numSamples, ContentKey replaceContent, bool loop,
                            float initialRatio, const juce::AudioBuffer<float>* tunedNote)
{
    const int sourceLength = source.getNumSamples();
    const int sourceChannels = source.getNumChannels();
    if (sourceSampleRate <= 0.0 || sourceChannels <= 0 || sourceLength <= 0)
        return;

    startSample = juce::jlimit(0, sourceLength, startSample);
    numSamples = juce::jlimit(0, sourceLength - startSample, numSamples);
    numSamples = juce::jmin(numSamples, static_cast<int>(kMaxDurationSeconds * sourceSampleRate));
    if (numSamples <= 0)
        return;

    const uint64_t generation = controlGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1;
    const int slotIndex = claimBuildSlot();
    jassert(slotIndex >= 0);
    if (slotIndex < 0)
        return;
    auto& slot = slots_[static_cast<size_t>(slotIndex)];
    auto& clip = slot.clip;

    // Prepare the clip up front: mono with 5 ms fades to avoid clicks.
    clip.sampleRate = sourceSampleRate;
    clip.replaceContent = replaceContent;
    clip.loop = loop;
    if (loop)
        setLoopPitchRatio(initialRatio);
    clip.initialRatio = loop ? loopPitchRatio_.load(std::memory_order_relaxed) : 1.0f;
    const int secondStart = numSamples + juce::roundToInt(0.25 * sourceSampleRate);
    clip.mono.setSize(1, tunedNote ? secondStart + numSamples : numSamples);
    clip.mono.clear();
    const int fade = juce::jmin(numSamples / 2, static_cast<int>(0.005 * sourceSampleRate));
    const auto copyNote = [&](const juce::AudioBuffer<float>& input, int from, int to) {
        const float gain = 1.0f / static_cast<float>(input.getNumChannels());
        for (int ch = 0; ch < input.getNumChannels(); ++ch)
            clip.mono.addFrom(0, to, input, ch, from, numSamples, gain);
        if (fade > 0) {
            clip.mono.applyGainRamp(0, to, fade, 0.0f, 1.0f);
            clip.mono.applyGainRamp(0, to + numSamples - fade, fade, 1.0f, 0.0f);
        }
    };
    copyNote(source, startSample, 0);
    if (tunedNote != nullptr)
        copyNote(*tunedNote, 0, secondStart);

    slot.generation = generation;

    for (auto& candidate : slots_) {
        uint8_t expected = static_cast<uint8_t>(SlotState::Pending);
        if (!candidate.state.compare_exchange_strong(
                expected, static_cast<uint8_t>(SlotState::Building),
                std::memory_order_acq_rel, std::memory_order_acquire))
            continue;
        candidate.clip = Clip{};
        candidate.state.store(static_cast<uint8_t>(SlotState::Free),
                              std::memory_order_release);
    }
    reclaimReturnedSlots();
    slot.state.store(static_cast<uint8_t>(SlotState::Pending), std::memory_order_release);
}

void NoteAudition::setLoopPitchRatio(float ratio) noexcept
{
    if (std::isfinite(ratio) && ratio > 0.0f)
        loopPitchRatio_.store(juce::jlimit(0.0625f, 16.0f, ratio), std::memory_order_relaxed);
}

void NoteAudition::stop()
{
    const uint64_t generation = controlGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1;
    stopGeneration_.store(generation, std::memory_order_release);

    for (auto& candidate : slots_) {
        uint8_t expected = static_cast<uint8_t>(SlotState::Pending);
        if (!candidate.state.compare_exchange_strong(
                expected, static_cast<uint8_t>(SlotState::Building),
                std::memory_order_acq_rel, std::memory_order_acquire))
            continue;
        candidate.clip = Clip{};
        candidate.state.store(static_cast<uint8_t>(SlotState::Free),
                              std::memory_order_release);
    }
    reclaimReturnedSlots();
}

int NoteAudition::claimBuildSlot() noexcept
{
    for (int i = 0; i < kSlotCount; ++i) {
        auto& state = slots_[static_cast<size_t>(i)].state;
        uint8_t expected = static_cast<uint8_t>(SlotState::Free);
        if (state.compare_exchange_strong(
                expected, static_cast<uint8_t>(SlotState::Building),
                std::memory_order_acq_rel, std::memory_order_acquire))
            return i;

        expected = static_cast<uint8_t>(SlotState::Returned);
        if (state.compare_exchange_strong(
                expected, static_cast<uint8_t>(SlotState::Building),
                std::memory_order_acq_rel, std::memory_order_acquire))
            return i;
    }

    for (int i = 0; i < kSlotCount; ++i) {
        auto& state = slots_[static_cast<size_t>(i)].state;
        uint8_t expected = static_cast<uint8_t>(SlotState::Pending);
        if (state.compare_exchange_strong(
                expected, static_cast<uint8_t>(SlotState::Building),
                std::memory_order_acq_rel, std::memory_order_acquire))
            return i;
    }

    return -1;
}

void NoteAudition::returnSlot(int slotIndex) noexcept
{
    slots_[static_cast<size_t>(slotIndex)].state.store(
        static_cast<uint8_t>(SlotState::Returned), std::memory_order_release);
}

void NoteAudition::reclaimReturnedSlots() noexcept
{
    for (auto& slot : slots_) {
        uint8_t expected = static_cast<uint8_t>(SlotState::Returned);
        if (!slot.state.compare_exchange_strong(
                expected, static_cast<uint8_t>(SlotState::Building),
                std::memory_order_acq_rel, std::memory_order_acquire))
            continue;
        slot.clip = Clip{};
        slot.state.store(static_cast<uint8_t>(SlotState::Free),
                         std::memory_order_release);
    }
}

void NoteAudition::mixIntoBuffer(juce::AudioBuffer<float>& output, int numSamples, double outputSampleRate)
{
    beginAudioBlock();
    mixPreparedBlock(output, numSamples, outputSampleRate);
}

void NoteAudition::beginAudioBlock() noexcept
{
    const uint64_t generation = controlGeneration_.load(std::memory_order_acquire);
    const uint64_t stopGeneration = stopGeneration_.load(std::memory_order_acquire);

    if (stopGeneration > appliedStopGeneration_ && stopGeneration == generation) {
        if (playingSlot_ >= 0) {
            if (slots_[static_cast<size_t>(playingSlot_)].clip.loop) {
                fadingLoop_ = true;
            } else {
                returnSlot(playingSlot_);
                playingSlot_ = -1;
                position_ = 0.0;
            }
        }
        appliedStopGeneration_ = stopGeneration;
    }

    int incomingSlot = -1;
    for (int i = 0; i < kSlotCount; ++i) {
        auto& slot = slots_[static_cast<size_t>(i)];
        uint8_t expected = static_cast<uint8_t>(SlotState::Pending);
        if (!slot.state.compare_exchange_strong(
                expected, static_cast<uint8_t>(SlotState::Playing),
                std::memory_order_acq_rel, std::memory_order_acquire))
            continue;

        if (slot.generation < generation) {
            returnSlot(i);
            continue;
        }
        if (slot.generation > generation) {
            slot.state.store(static_cast<uint8_t>(SlotState::Pending), std::memory_order_release);
            continue;
        }

        if (stopGeneration == generation && stopGeneration > appliedStopGeneration_) {
            returnSlot(i);
            continue;
        }
        if (incomingSlot < 0) {
            incomingSlot = i;
        } else {
            returnSlot(i);
        }
    }

    if (incomingSlot >= 0) {
        if (playingSlot_ >= 0)
            returnSlot(playingSlot_);
        playingSlot_ = incomingSlot;
        fadingLoop_ = false;
        releaseGain_ = 1.0f;
        backingGain_ = 1.0f;
        currentRatio_ = slots_[static_cast<size_t>(playingSlot_)].clip.initialRatio;
        position_ = 0.0;
    }
}

ContentKey NoteAudition::previewContentForBlock() const noexcept
{
    return playingSlot_ < 0 ? ContentKey{} : slots_[static_cast<size_t>(playingSlot_)].clip.replaceContent;
}

void NoteAudition::mixPreparedBlock(juce::AudioBuffer<float>& output, int numSamples, double outputSampleRate, float gain)
{
    if (playingSlot_ < 0 || outputSampleRate <= 0.0)
        return;

    const auto& clip = slots_[static_cast<size_t>(playingSlot_)].clip;
    const int clipLength = clip.mono.getNumSamples();
    if (position_ >= static_cast<double>(clipLength - 1)) {
        returnSlot(playingSlot_);
        playingSlot_ = -1;
        position_ = 0.0;
        return;
    }

    const float* src = clip.mono.getReadPointer(0);
    const double step = clip.sampleRate / outputSampleRate;
    const bool looping = clip.loop;
    const double targetRatio = looping ? loopPitchRatio_.load(std::memory_order_relaxed) : 1.0;
    const double slew = std::min(1.0, 1.0 / (0.004 * outputSampleRate));
    const float releaseStep = static_cast<float>(1.0 / (0.005 * outputSampleRate));
    const int outChannels = output.getNumChannels();
    numSamples = juce::jmin(numSamples, output.getNumSamples());

    for (int i = 0; i < numSamples; ++i) {
        const int index = static_cast<int>(position_);
        if (index >= clipLength - 1)
            break;
        // Linear interpolation is good enough for audition when the sample rates differ.
        const float frac = static_cast<float>(position_ - static_cast<double>(index));
        const float sample = src[index] + (src[index + 1] - src[index]) * frac;
        if (looping)
            backingGain_ = juce::jlimit(0.0f, 1.0f, backingGain_ + (fadingLoop_ ? releaseStep : -releaseStep));
        for (int ch = 0; ch < outChannels; ++ch) {
            auto& mixed = output.getWritePointer(ch)[i];
            if (looping)
                mixed *= backingGain_;
            mixed += sample * gain * releaseGain_;
        }
        if (fadingLoop_) {
            releaseGain_ = std::max(0.0f, releaseGain_ - releaseStep);
            if (releaseGain_ == 0.0f)
                break;
        }
        if (looping)
            currentRatio_ += (targetRatio - currentRatio_) * slew;
        position_ += step * currentRatio_;
        if (looping && position_ >= clipLength - 1)
            position_ = std::fmod(position_, static_cast<double>(clipLength - 1));
    }

    if (releaseGain_ == 0.0f || position_ >= static_cast<double>(clipLength - 1)) {
        returnSlot(playingSlot_);
        playingSlot_ = -1;
        position_ = 0.0;
    }
}

} // namespace OpenTune
