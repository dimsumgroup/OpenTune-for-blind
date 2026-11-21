#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include "../Content/ContentKey.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

namespace OpenTune {

/**
 * Note audition: when moving between notes with the arrows, plays that note's vocal
 * fragment. One-shot auditions mix with the output. Standalone held-note
 * previews fade out the backing so the singer can be heard in isolation.
 *
 * play/stop are called on the message thread, mixIntoBuffer on the audio thread.
 * PCM moves through three fixed slots; only the message thread constructs or
 * destroys it, while the audio thread transfers slot ownership atomically.
 */
class NoteAudition {
public:
    NoteAudition() = default;

    /// Play numSamples of source from startSample (replaces whatever is playing).
    void play(const juce::AudioBuffer<float>& source, double sourceSampleRate,
              int startSample, int numSamples, ContentKey replaceContent = {}, bool loop = false, float initialRatio = 1.0f);
    /// One isolated note twice, dry first and rendered second, separated by 250 ms.
    void playComparison(const juce::AudioBuffer<float>& original, int originalStart,
                        const juce::AudioBuffer<float>& tunedNote, double sampleRate, ContentKey content);
    void setLoopPitchRatio(float ratio) noexcept;

    // Standalone snapshots the audition once per block, before mixing tracks.
    void beginAudioBlock() noexcept;
    ContentKey previewContentForBlock() const noexcept;
    void mixPreparedBlock(juce::AudioBuffer<float>&, int numSamples, double outputSampleRate, float gain = 1.0f);
    void stop();

    void mixIntoBuffer(juce::AudioBuffer<float>& output, int numSamples, double outputSampleRate);

    static constexpr double kMaxDurationSeconds = 4.0;

private:
    enum class SlotState : uint8_t { Free, Building, Pending, Playing, Returned };

    struct Clip {
        juce::AudioBuffer<float> mono;
        double sampleRate = 44100.0;
        ContentKey replaceContent;
        bool loop = false;
        float initialRatio = 1.0f;
    };

    struct Slot {
        Clip clip;
        std::atomic<uint8_t> state{static_cast<uint8_t>(SlotState::Free)};
        uint64_t generation = 0;
    };

    void playClip(const juce::AudioBuffer<float>& source, double sampleRate, int startSample, int numSamples,
                  ContentKey content, bool loop, float initialRatio, const juce::AudioBuffer<float>* tunedNote);
    int claimBuildSlot() noexcept;
    void returnSlot(int slotIndex) noexcept;
    void reclaimReturnedSlots() noexcept;

    static constexpr int kSlotCount = 3;
    std::array<Slot, kSlotCount> slots_{};
    std::atomic<uint64_t> controlGeneration_{0};
    std::atomic<uint64_t> stopGeneration_{0};
    uint64_t appliedStopGeneration_ = 0;

    // Audio thread only.
    int playingSlot_ = -1;
    double position_ = 0.0;
    double currentRatio_ = 1.0;
    bool fadingLoop_ = false;
    float releaseGain_ = 1.0f;
    float backingGain_ = 1.0f; // Held vocal previews fade the arrangement out, then back on release.
    std::atomic<float> loopPitchRatio_{1.0f};
    static_assert(std::atomic<float>::is_always_lock_free);

    friend struct AuditionRealtimeTestAccess;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoteAudition)
};

static_assert(std::atomic<uint8_t>::is_always_lock_free,
              "NoteAudition slot state must be lock-free");
static_assert(std::atomic<uint64_t>::is_always_lock_free,
              "NoteAudition generations must be lock-free");

} // namespace OpenTune
