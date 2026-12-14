// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Standalone/StandaloneMediaOperations.h"
#include "Standalone/KeyboardTuningCommands.h"
#include "Inference/RenderCache.h"
#include "Utils/PlacementActions.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <cstdio>

using namespace OpenTune;
namespace media = OpenTune::StandaloneMediaOperations;

namespace {
constexpr int rate = 44100;
constexpr int trim = 11025;
constexpr int vocalFrames = 22050;
constexpr int entry = 2 * rate;

float tone(int sample, double frequency)
{
    return static_cast<float>(0.25 * std::cos(juce::MathConstants<double>::twoPi * sample * frequency / rate));
}

PlaybackReadSource prepareSource(ContentKey key, const char* name, int frames, double frequency, int channels = 1)
{
    juce::AudioBuffer<float> audio(channels, frames);
    for (int s = 0; s < frames; ++s)
        for (int ch = 0; ch < channels; ++ch)
            audio.setSample(ch, s, tone(s, frequency) * (ch == 0 ? 1.0f : 0.5f));
    OpenTuneAudioProcessor::PreparedImport imported;
    if (!OpenTuneAudioProcessor::prepareImport(std::move(audio), rate, name, {}, imported))
        return {};
    auto snapshot = std::make_shared<EditableContentSnapshot>();
    snapshot->sourceWindow = imported.sourceWindow;
    snapshot->audioSampleRate = rate;
    snapshot->audioBuffer = imported.canonicalAudioBuffer;
    snapshot->timeGrid = TimeGridSnapshot::makeIdentity(static_cast<double>(frames) / rate);
    PlaybackReadSource source;
    source.contentKey = key;
    source.contentSnapshot = snapshot;
    source.nativeSource = imported.nativeSource;
    source.canonicalBuffer = imported.canonicalAudioBuffer;
    source.canonicalSampleRate = rate;
    return source;
}
}

int main()
{
    using namespace KeyboardTuningCommands;
    if (shortcut(exportAlignedTrack) != juce::KeyPress('E', juce::ModifierKeys::commandModifier
                                                           | juce::ModifierKeys::shiftModifier, 0))
        return 1;
    if (shortcut(returnToDraft) != juce::KeyPress('D', juce::ModifierKeys::commandModifier
                                                      | juce::ModifierKeys::shiftModifier, 0))
        return 1;

    const ContentKey vocalKey{DomainKind::StandaloneClip, 1, 0}, pianoKey{DomainKind::StandaloneClip, 2, 0};
    auto vocal = prepareSource(vocalKey, "Vocal.wav", rate, 220);
    auto piano = prepareSource(pianoKey, "Piano.wav", 3 * rate, 660, 2);
    if (!vocal.hasAudio() || !piano.hasAudio())
        return 2;

    // Use a deterministic rendered pitch correction so this can run without an inference backend.
    vocal.renderCache = std::make_shared<RenderCache>();
    std::vector<float> corrected(vocalFrames);
    for (int s = 0; s < vocalFrames; ++s)
        corrected[s] = tone(trim + s, 247);
    vocal.renderCache->reconcileFullPlanAndRequest({{trim, trim + vocalFrames}}, {{trim, trim + vocalFrames}}, 1);
    const auto jobs = vocal.renderCache->getPendingJobs();
    if (jobs.size() != 1 || !vocal.renderCache->claimPendingJob(jobs.front())
        || vocal.renderCache->completeChunkRenderWithAudio(trim, trim + vocalFrames, std::move(corrected),
                jobs.front().targetRevision) != RenderCache::ChunkRenderResult::Published)
        return 3;

    StandaloneArrangement arrangement;
    StandaloneArrangement::Placement voice, accompaniment;
    voice.contentKey = vocalKey;
    voice.timelineStartSeconds = 2.0;
    voice.durationSeconds = 0.5;
    voice.clipInSeconds = 0.25;
    voice.gain = 0.5f;
    accompaniment.contentKey = pianoKey;
    accompaniment.durationSeconds = 3.0;
    if (!arrangement.insertPlacement(0, accompaniment) || !arrangement.insertPlacement(1, voice)
        || !arrangement.setActiveTrack(1) || arrangement.nearestPlacementForSeek(1, 2.2) != voice.placementId)
        return 4;

    media::ExportTarget target{media::ExportKind::Track, 1, 0, arrangement.getTrackIdentity(1)};
    const auto lookup = [&](ContentKey key, PlaybackReadSource& out) {
        if (key != vocalKey && key != pianoKey) return false;
        out = key == vocalKey ? vocal : piano;
        return true;
    };

    const auto closeTime = [](double actual, double expected) { return std::abs(actual - expected) < 1.0e-9; };
    const auto trimStart = planPlacementTrim(voice, *vocal.contentSnapshot, 1, true, 2.01);
    const auto trimEnd = planPlacementTrim(voice, *vocal.contentSnapshot, 1, false, 2.49);
    if (!trimStart || !trimEnd || !closeTime(trimStart->after.clipInSeconds, 0.26)
        || !closeTime(trimStart->after.timelineEndSeconds(), 2.5)
        || !closeTime(trimEnd->after.timelineStartSeconds, 2.0)
        || !closeTime(trimEnd->after.durationSeconds, 0.49)
        || planPlacementTrim(voice, *vocal.contentSnapshot, 1, false, 2.76))
        return 29;

    // Listen around the cut on the chosen track. The backing on track 1 must stay out.
    auto leadIn = accompaniment;
    leadIn.placementId = 0;
    leadIn.durationSeconds = 0.25;
    leadIn.timelineStartSeconds = 1.75;
    if (!arrangement.insertPlacement(1, leadIn)) return 26;
    juce::AudioBuffer<float> edge;
    if (!media::renderClipEdgeAudition(arrangement, lookup, 1, voice.placementId, true, edge)
        || edge.getNumSamples() != 3 * rate / 2 || edge.getMagnitude(0, rate / 2) != 0.0f)
        return 27;
    const int boundary = 3 * rate / 4;
    if (std::abs(edge.getSample(0, rate / 2) - tone(0, 660)) > 0.0001f
        || std::abs(edge.getSample(1, rate / 2) - 0.5f * tone(0, 660)) > 0.0001f
        || std::abs(edge.getSample(0, boundary) - 0.5f * tone(trim, 247)) > 0.0001f
        || !media::renderClipEdgeAudition(arrangement, lookup, 1, voice.placementId, false, edge)
        || edge.getMagnitude(boundary, edge.getNumSamples() - boundary) != 0.0f
        || !arrangement.retirePlacement(1, leadIn.placementId))
        return 28;

    // Start inside the trimmed vocal. Substitute the draft exactly once and retain the stereo backing.
    const juce::Range<double> listen{2.125, 2.375};
    const auto checkMix = [&](bool withMusic) {
        AuditionPitchContour contour;
        if (!media::prepareDraftMix(arrangement, lookup, voice.placementId, listen, 0.375, 0.625, contour))
            return false;
        NotePitchPreview preview{std::vector<float>(rate / 4, 0.2f), rate};
        const std::atomic<bool> cancelled{false};
        contour.mixArrangement(preview, cancelled);
        if (preview.mono.size() != rate / 4 || preview.right.size() != preview.mono.size()) return false;
        const int start = PlaybackSampleGeometry::projectToSample(listen.getStart() * rate);
        for (int i = 500; i < rate / 4 - 500; ++i) {
            const float music = withMusic ? 0.7f * tone(start + i, 660) : 0.0f;
            if (std::abs(preview.mono[i] - (0.1f + music)) > 0.0001f
                || std::abs(preview.right[i] - (0.1f + 0.5f * music)) > 0.0001f) return false;
        }
        return true;
    };
    if (!checkMix(true)) return 21;
    arrangement.setTrackSolo(1, true);
    if (!checkMix(false)) return 22;
    arrangement.setTrackSolo(1, false);

    // With a stretched vocal, the draft must keep pitch but finish on the project clock.
    auto warped = std::make_shared<EditableContentSnapshot>(*vocal.contentSnapshot);
    warped->timeGrid = TimeGridSnapshot::makeFromHandles({
        {1, 0, 0, HandleKind::ClipStart}, {2, 0.5, 0.75, HandleKind::UserAdded},
        {3, 1, 1, HandleKind::ClipEnd}});
    const auto unwarped = vocal.contentSnapshot;
    vocal.contentSnapshot = warped;
    arrangement.setTrackSolo(1, true);
    const juce::Range<double> stretchedWindow{2.0, 2.5};
    AuditionPitchContour contour;
    if (!media::prepareDraftMix(arrangement, lookup, voice.placementId, stretchedWindow, 0.25, 0.75, contour))
        return 23;
    NotePitchPreview stretched{std::vector<float>(rate / 2), rate};
    for (int i = 0; i < rate / 2; ++i) stretched.mono[i] = tone(i, 440);
    const std::atomic<bool> cancelled{false};
    contour.mixArrangement(stretched, cancelled);
    if (stretched.mono.size() != static_cast<size_t>(juce::roundToInt(0.5 * rate))) return 24;
    int crossings = 0;
    for (int i = 4001; i <= 12820; ++i)
        if (stretched.mono[i-1] <= 0 && stretched.mono[i] > 0) ++crossings;
    if (std::abs(crossings - 88) > 2) return 25;
    vocal.contentSnapshot = unwarped;
    arrangement.setTrackSolo(1, false);

    // A selection change while the save dialog is open must not change the stem.
    arrangement.setActiveTrack(0);
    auto plan = media::buildExportPlan(arrangement, target, lookup);
    if (plan.clips.size() != 1 || plan.contents != std::vector<ContentKey>{vocalKey})
        return 5;
    juce::TemporaryFile dest(".wav");
    juce::String error;
    if (!media::writeExportWav(plan, dest.getFile(), Language::English, error)) {
        std::fprintf(stderr, "WAV export failed: %s\n", error.toRawUTF8());
        return 6;
    }
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(dest.getFile().createInputStream().release(), true));
    if (!reader || reader->lengthInSamples != entry + vocalFrames || reader->sampleRate != rate
        || reader->numChannels != 1)
        return 7;
    juce::AudioBuffer<float> result(1, entry + vocalFrames);
    if (!reader->read(&result, 0, result.getNumSamples(), 0, true, false) || result.getMagnitude(0, entry) != 0)
        return 8;
    for (int s = 0; s < vocalFrames; ++s) {
        if (std::abs(result.getSample(0, entry + s) - 0.5f * tone(trim + s, 247)) > 1e-6f)
            return 9;
    }
    auto at48 = target;
    at48.sampleRate = 48000;
    juce::TemporaryFile dest48(".wav");
    const auto plan48 = media::buildExportPlan(arrangement, at48, lookup);
    if (!media::writeExportWav(plan48, dest48.getFile(), Language::English, error))
        return 13;
    std::unique_ptr<juce::AudioFormatReader> reader48(wav.createReaderFor(dest48.getFile().createInputStream().release(), true));
    if (!reader48 || reader48->lengthInSamples != 120000 || reader48->sampleRate != 48000)
        return 14;
    juce::AudioBuffer<float> audio48(1, 120000);
    if (!reader48->read(&audio48, 0, 120000, 0, true, false) || audio48.getMagnitude(0, 95000) > 1e-6f)
        return 15;
    for (int s = 1000; s < 23000; ++s) {
        const double seconds = 0.25 + double(s) / 48000.0;
        const float expected = 0.125f * std::cos(juce::MathConstants<double>::twoPi * seconds * 247.0);
        if (std::abs(audio48.getSample(0, 96000 + s) - expected) > 0.001f)
            return 16;
    }
    arrangement.removeTrackAndShift(0, arrangement.getNumTracks());
    plan = media::buildExportPlan(arrangement, target, lookup);
    if (plan.target.trackId != 0 || plan.contents != std::vector<ContentKey>{vocalKey})
        return 10;
    StandaloneArrangement::Placement missing;
    missing.contentKey = {DomainKind::StandaloneClip, 3, 0};
    missing.timelineStartSeconds = 4.0;
    missing.durationSeconds = 1.0;
    juce::TemporaryFile incomplete(".wav");
    if (!arrangement.insertPlacement(0, missing)
        || media::writeExportWav(media::buildExportPlan(arrangement, target, lookup),
                                 incomplete.getFile(), Language::English, error)
        || error.isEmpty() || incomplete.getFile().exists())
        return 12;
    arrangement.removeTrackAndShift(0, arrangement.getNumTracks());
    if (!media::buildExportPlan(arrangement, target, lookup).targetGone)
        return 11;
    std::puts("Clip trim, boundary audition, draft mix and aligned track export passed.");
}
