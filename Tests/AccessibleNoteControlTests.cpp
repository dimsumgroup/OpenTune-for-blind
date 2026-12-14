#include "Standalone/UI/PianoRoll/PianoRollTimeMap.h"
#include "Standalone/UI/PianoRoll/PianoRollToolHandler.h"
#include "ContentEditCommandsStub.h"
#include "Standalone/KeyboardTuningCommands.h"
#include "Standalone/KeyboardPitchRange.h"
#include "Standalone/UI/PianoRollComponent.h"
#include "Utils/TimeGridEdit.h"
#include <cmath>
#include <cstdio>

using namespace OpenTune;

int main()
{
    using Event = PianoRollToolHandler::KeyboardNoteEvent;
    auto snapshot = std::make_shared<EditableContentSnapshot>();
    snapshot->pitchCurve = std::make_shared<PitchCurveSnapshot>(
        std::vector<float>(300, 440.0f), std::vector<float>(300, 1.0f),
        std::vector<PitchCorrectionSegment>{}, 441, 44100.0);
    snapshot->timeGrid = TimeGridSnapshot::makeIdentity(3.0);
    uint64_t revision = 5;
    int commits = 0, failures = 0;
    bool allowCommit = true;
    Event event = Event::NoNotes;
    float volume = 0;
    InteractionState state;
    TestSupport::ContentEditCommandsStub commands;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) { ++failures; std::fprintf(stderr, "FAIL %s\n", label); }
    };
    const auto close = [](double a, double b) { return std::abs(a - b) < 0.00015; };
    {
        const auto grid = TimeGridSnapshot::makeFromHandles({
            {1, 0.0, 0.0, HandleKind::ClipStart}, {2, 2.0, 3.0, HandleKind::UserAdded},
            {3, 6.0, 6.0, HandleKind::ClipEnd}
        });
        // The clip begins at project time 20 but is trimmed to start at output time 1.
        const PianoRollTimeMap map({20.0, 4.0, 1.0, 4.0}, *grid, {});
        const auto keyboardRange = keyboardPitchSourceRange(map, 20.5, 22.0);
        check(keyboardRange && close(keyboardRange->getStart(), 1.0) && close(keyboardRange->getEnd(), 2.0),
              "keyboard pitch range maps trimmed and warped project time to the source");
        check(!keyboardPitchSourceRange(map, 19.9, 22) && !keyboardPitchSourceRange(map, 22, 22),
              "keyboard pitch range rejects outside and empty ranges");
        check(parseKeyboardPitch("A4") == parseKeyboardPitch("69")
                  && parseKeyboardPitch("C#4") == parseKeyboardPitch("Db4")
                  && parseKeyboardPitch("DB4") == parseKeyboardPitch("Db4")
                  && parseKeyboardPitch("BB3") == parseKeyboardPitch("A#3")
                  && !parseKeyboardPitch("A") && !parseKeyboardPitch("A10") && !parseKeyboardPitch("0"),
              "keyboard pitch accepts note names (including uppercase flats) and MIDI with validated bounds");
        std::vector<Note> notes(4);
        notes[0].startTime = 2.0; notes[0].endTime = 2.5;
        notes[1].startTime = 0.25; notes[1].endTime = 1.5;
        notes[2].startTime = 0.1; notes[2].endTime = 0.2;
        notes[3].startTime = 5.5; notes[3].endTime = 5.8;
        const auto around = map.noteAuditionRange(notes, 0, true);
        check(close(around.getStart(), 20.0) && around.getEnd() == map.audibleNoteRange(notes[0]).getEnd(),
              "context finds an audible predecessor in unsorted, trimmed, time-stretched notes");
        check(map.noteAuditionRange(notes, 2, true).isEmpty(), "a trimmed-out target has no context");
        std::vector<Note> run(5);
        for (int i = 0; i < 5; ++i) {
            run[i].startTime = 1.0 + 0.25 * i;
            run[i].endTime = run[i].startTime + 0.2;
        }
        check(map.noteAuditionRange(run, 2, true)
                  == map.audibleNoteRange(run[1]).getUnionWith(map.audibleNoteRange(run[3])),
              "context includes one neighbour on either side");
        check(map.noteAuditionRange(run, 2, false) == map.audibleNoteRange(run[2]),
              "single-note audition retains its original bounds");
        check(map.selectedPlaybackStart(notes, {0}) == 22.0, "play from focused warped note on project timeline");
        check(map.selectedPlaybackStart(notes, {0, 1}) == 20.0, "play from first audible part of group");
        check(!map.selectedPlaybackStart(notes, {2, 3, -1, 10}), "trimmed or stale notes do not seek to zero");
        check(!map.selectedPlaybackStart(notes, {}), "no selected note keeps current playhead");
        check(map.nearestPlayableNote(notes, 22.1, -1) == 0, "seek lands on warped note in moved clip");
        check(map.nearestPlayableNote(notes, 20.0, -1) == 1, "seek lands on partly trimmed note");
        check(map.nearestPlayableNote(notes, 1.0, -1) == 1, "rest before clip chooses first audible note");
        check(map.nearestPlayableNote(notes, 200.0, -1) == 0, "rest after clip chooses last audible note");
        notes[1].endTime = notes[0].startTime;
        check(map.nearestPlayableNote(notes, 22.0, 1) == 0, "shared boundary selects new syllable");
        notes[1].endTime = 2.4;
        check(map.nearestPlayableNote(notes, 22.1, 0) == 0, "overlap retains already selected note");
        check(map.nearestPlayableNote({}, 22.1, -1) == -1, "empty content clears the note target");
    }
    {
        EditableContentSnapshot source = *snapshot;
        source.notes.resize(2);
        source.audioBuffer = std::make_shared<juce::AudioBuffer<float>>(1, 100);
        const ContentKey key{DomainKind::StandaloneClip, 7, 0};
        PianoRollComponent::PitchPreview saved{};
        saved.index = 1;
        saved.content = key;
        saved.clipIn = 0.25;
        saved.clipDuration = 2.0;
        saved.sourceAudio = source.audioBuffer;
        saved.curve.emplace(10, std::vector<float>(11, 220.0f), 220.0f, false);
        saved.curve->draw(4, 100);
        saved.curve->endStroke();
        check(saved.matchesDraftSource(key, source, 0.25, 2.0, AudioEditingScheme::Scheme::CorrectedF0Primary),
              "draft can resume on the original recording");
        check(saved.curve->cursor == 14 && saved.curve->stepHistory(true) && saved.curve->cursor == 10,
              "retained draft keeps cursor and stroke history");
        check(!saved.matchesDraftSource(key, source, 0.5, 2.0, AudioEditingScheme::Scheme::CorrectedF0Primary),
              "trim changes invalidate a parked draft");
        check(!saved.matchesDraftSource(key, source, 0.25, 2.0, AudioEditingScheme::Scheme::NotesPrimary),
              "editing scheme changes invalidate a parked draft");
        ++source.notesRevision;
        check(!saved.matchesDraftSource(key, source, 0.25, 2.0, AudioEditingScheme::Scheme::CorrectedF0Primary),
              "reanalysed note indices cannot restore stale points");
        --source.notesRevision;
        source.audioBuffer = std::make_shared<juce::AudioBuffer<float>>(1, 100);
        check(!saved.matchesDraftSource(key, source, 0.25, 2.0, AudioEditingScheme::Scheme::CorrectedF0Primary),
              "reused project IDs cannot restore to a different recording");
    }
    PianoRollToolHandler::Context c{};
    c.getState = [&]() -> auto& { return state; };
    c.getCommittedNotes = [&]() -> const auto& { return snapshot->notes; };
    c.getDisplayNotes = c.getCommittedNotes;
    auto scheme = AudioEditingScheme::Scheme::NotesPrimary;
    c.getAudioEditingScheme = [&] { return scheme; };
    c.getEditableContentSnapshot = [&] { return snapshot; };
    c.getActiveContentTimeGrid = [&] { return snapshot->timeGrid; };
    c.getContentProjection = [] { return ContentTimelineProjection{10.0, 2.0, 0.5, 2.0}; };
    c.commitTimeGrid = [&](auto next, auto previous, juce::String) {
        if (snapshot->timeGrid != previous) return false;
        snapshot->timeGrid = std::move(next);
        return true;
    };
    c.getF0Timeline = [] { return F0Timeline(441, 44100, 300); };
    c.getNotesRevision = [&] { return revision; };
    c.getRetuneSpeed = [] { return 0.5f; };
    c.getNoteDraft = [&]() -> auto& { return state.noteDraft; };
    c.beginNoteDraft = [&] { state.noteDraft.expectedNotesRevision = revision; };
    c.clearNoteDraft = [&] { state.noteDraft.clear(); };
    c.setUndoDescription = [](juce::String) {};
    c.notifyNoteOffsetChanged = [](size_t, float, float) {};
    c.notifyKeyboardNote = [&](Event e, const auto&, int) { event = e; };
    c.planNoteValueEdit = [&](const auto& notes, const auto& request) {
        return commands.planNoteValueEdit(notes, request);
    };
    c.commitNoteCorrectionDraft = [&](uint64_t expected, const auto& updated, F0FrameRange range) {
        if (!allowCommit || range.isEmpty() || expected != revision) return false;
        snapshot->notes = updated;
        ++revision;
        ++commits;
        return true;
    };
    c.planNoteCorrection = [](const auto&, F0FrameRange range) {
        ContentNoteCorrectionPlan plan;
        plan.affectedRange = range;
        return std::optional<ContentNoteCorrectionPlan>(std::move(plan));
    };
    c.commitNoteResize = [&](uint64_t expected, int index, NoteResizeEdge edge, double time,
                             double minimum, const auto&, F0FrameRange, juce::String) {
        if (expected != revision) return false;
        snapshot->notes = planNoteResizeEdit(snapshot->notes, index, edge, time, minimum).afterNotes;
        ++revision; ++commits;
        return true;
    };
    c.commitScissorsNotes = [&](const auto& notes, juce::String) {
        snapshot->notes = notes; ++commits; ++revision; return true;
    };
    c.editVolumeEnvelopeRegions = [&](const auto& indices, uint64_t expected, float step, juce::String) {
        VolumeEnvelopeRegionEditResult result;
        check(indices == std::vector<int>{1} && expected == revision, "volume target");
        result.status = VolumeEnvelopeRegionEditStatus::Applied;
        volume += step;
        ++commits;
        return result;
    };
    PianoRollToolHandler handler(std::move(c));
    {
        using Action = TimeHandleControl;
        const auto original = snapshot->timeGrid;
        handler.useTimeHandleControl(Action::Insert, 9.0);
        check(snapshot->timeGrid == original, "time handle insertion rejects a cursor outside the clip");
        handler.useTimeHandleControl(Action::Insert, 10.5);
        const auto id = state.timeTool.selectedHandleId;
        const auto find = [&] {
            const auto& handles = snapshot->timeGrid->handles();
            return std::find_if(handles.begin(), handles.end(), [id](const auto& h) { return h.id == id; });
        };
        const auto inserted = find();
        check(inserted != snapshot->timeGrid->handles().end() && close(inserted->source_seconds, 1.0),
              "time handle insertion respects placement trim");
        handler.useTimeHandleControl(Action::Later, 10.5);
        const auto moved = find();
        check(moved != snapshot->timeGrid->handles().end() && close(moved->output_seconds, 1.01),
              "time handle moves by 10 ms on the project clock");
        state.timeTool.selectedHandleId = 0;
        handler.useTimeHandleControl(Action::Next, 10.5);
        check(state.timeTool.selectedHandleId == id, "time handle navigation skips the endpoints");
        handler.useTimeHandleControl(Action::Remove, 10.5);
        check(find() == snapshot->timeGrid->handles().end() && state.timeTool.selectedHandleId == 0,
              "time handle removal clears the selection");
        handler.useTimeHandleControl(Action::Insert, 10.5);
        handler.useTimeHandleControl(Action::Insert, 11.0);
        handler.useTimeHandleControl(Action::ExtendPrevious, 11.0);
        check(state.timeTool.additionalSelectedIds.size() == 1, "extend keeps the previously selected time handle");
        const auto beforeShift = snapshot->timeGrid;
        handler.useTimeHandleControl(Action::Later, 11.0);
        const auto& shifted = snapshot->timeGrid->handles();
        check(shifted.size() == 4 && close(shifted[1].output_seconds, 1.01)
                                  && close(shifted[2].output_seconds, 1.51),
              "group nudge moves all selected points by the same project-time delta");
        if (shifted.size() == 4) {
            const std::vector<uint64_t> ids{shifted[1].id, shifted[2].id};
            check(!planTimeGridGroupShift(beforeShift, ids, 1.2, 0.5, 2.5)
                  && !planTimeGridGroupShift(beforeShift, ids, 0.0, 0.5, 2.5),
                  "blocked group shifts leave the whole group unchanged");
        }
        // Stale or trimmed-out handle IDs in additionalSelectedIds must be pruned so the remaining handle stays editable.
        state.timeTool.additionalSelectedIds.push_back(999999);
        const auto remainingId = state.timeTool.selectedHandleId;
        const auto prunedGrid = snapshot->timeGrid;
        auto prunedHandles = prunedGrid->handles();
        prunedHandles.erase(std::remove_if(prunedHandles.begin(), prunedHandles.end(), [&](const TimeHandle& h) {
            return !h.isEndpoint() && h.id != remainingId;
        }), prunedHandles.end());
        snapshot->timeGrid = TimeGridSnapshot::makeFromHandles(std::move(prunedHandles));
        handler.useTimeHandleControl(Action::Later, 11.0);
        const auto& afterPruneShift = snapshot->timeGrid->handles();
        check(state.timeTool.additionalSelectedIds.empty() && afterPruneShift.size() == 3
                  && close(afterPruneShift[1].output_seconds, 1.02),
              "stale group handle IDs are pruned before group shift");
        handler.useTimeHandleControl(Action::Remove, 11.0);
        check(snapshot->timeGrid->handles().size() == 2 && state.timeTool.selectedHandleId == 0,
              "remaining single handle can be removed once stale group IDs are pruned");
        state.timeTool.clear();
        snapshot->timeGrid = original;
    }
    const auto use = [&](NoteControl action, NoteParameter param = NoteParameter::PitchCent, int steps = 1) {
        handler.useNoteControl(action, param, steps);
    };
    use(NoteControl::Increase);
    check(event == Event::NoNotes && commits == 0, "empty clip");
    Note earlier;
    earlier.startTime = 0.3; earlier.endTime = 0.7;
    earlier.pitch = earlier.originalPitch = 440.0f;
    earlier.retuneSpeed = 0.5f;
    Note later = earlier;
    later.startTime = 1.2; later.endTime = 1.8;
    snapshot->notes = {later, earlier};
    use(NoteControl::Increase);
    check(event == Event::NoSelection && commits == 0, "no target");
    use(NoteControl::Next);
    check(state.noteSelection.selectedIndices == std::vector<int>{1}, "first in time");
    use(NoteControl::Increase);
    check(commits == 1 && close(snapshot->notes[1].pitchOffset, 0.01), "one cent");
    use(NoteControl::Increase, NoteParameter::PitchTenCents, 3);
    check(commits == 2 && close(snapshot->notes[1].pitchOffset, 0.31), "one drag commits thirty cents once");
    use(NoteControl::Decrease, NoteParameter::PitchSemitone);
    check(close(snapshot->notes[1].pitchOffset, -0.69) && snapshot->notes[0].pitchOffset == 0, "semitone");
    use(NoteControl::Increase, NoteParameter::Modulation, 3);
    check(close(snapshot->notes[1].retuneSpeed, 0.53) && event == Event::ModulationChanged, "modulation");
    use(NoteControl::Decrease, NoteParameter::Drift);
    check(close(snapshot->notes[1].pitchDriftScale, earlier.pitchDriftScale - 0.01), "drift");
    use(NoteControl::Decrease, NoteParameter::Volume, 2);
    check(close(volume, -0.2) && event == Event::VolumeChanged, "volume");
    use(NoteControl::Increase, NoteParameter::StartTime, 2);
    check(close(snapshot->notes[1].startTime, 0.32), "start");
    use(NoteControl::Decrease, NoteParameter::EndTime);
    check(close(snapshot->notes[1].endTime, 0.69), "end");
    use(NoteControl::Audition);
    check(event == Event::AuditionRequested, "audition");
    use(NoteControl::Next);
    check(state.noteSelection.selectedIndices == std::vector<int>{0}, "next in time");
    use(NoteControl::Previous);
    check(state.noteSelection.selectedIndices == std::vector<int>{1}, "previous in time");
    const int before = commits;
    allowCommit = false;
    use(NoteControl::Increase);
    check(commits == before && event == Event::EditFailed && close(snapshot->notes[1].pitchOffset, -0.69), "stale edit");
    state.noteSelection.setFromIndices({0, 1}, 2);
    use(NoteControl::Increase);
    check(event == Event::SingleNoteNeeded && commits == before, "multiple targets");
    handler.selectAccessibleNote(0);
    check(event == Event::Selected && state.noteSelection.selectedIndices == std::vector<int>{0}, "row activation");
    allowCommit = true;
    handler.selectAccessibleNote(1);
    use(NoteControl::OriginalPitch);
    check(close(snapshot->notes[1].pitchOffset, 0.0), "restore sung pitch");
    use(NoteControl::Split);
    check(snapshot->notes.size() == 3 && event == Event::SplitInHalf, "split");
    use(NoteControl::Merge);
    check(snapshot->notes.size() == 2 && event == Event::Merged, "merge");
    scheme = AudioEditingScheme::Scheme::CorrectedF0Primary;
    handler.selectAccessibleNote(0);
    const float offset = snapshot->notes.front().pitchOffset;
    use(NoteControl::Decrease);
    check(close(snapshot->notes.front().pitchOffset, offset - 0.01), "OpenTune lowers by one cent");
    use(NoteControl::Increase);
    check(close(snapshot->notes.front().pitchOffset, offset), "OpenTune raises by one cent");
    // Exercise the exact Notes letter bindings and their corresponding File menu commands.
    namespace keys = KeyboardTuningCommands;
    const auto defaults = KeyShortcutConfig::KeyShortcutSettings::getDefault();
    for (size_t i = 0; i < keys::noteAdjustments.size(); ++i) {
        const auto& edit = keys::noteAdjustments[i];
        const juce::ModifierKeys mods(edit.shift ? juce::ModifierKeys::shiftModifier : 0);
        const juce::KeyPress key(edit.key, mods, 0);
        check(keys::adjustmentForCommand(keys::firstNoteAdjustment + static_cast<int>(i)) == &edit
              && keys::adjustmentForKey(key) == &edit, "menu and Notes key agree");
        for (const auto scope : { KeyShortcutConfig::kPianoRollOpenTuneScope, KeyShortcutConfig::kPianoRollOpenDyneScope })
            check(KeyShortcutConfig::findShortcutForBinding(defaults, { edit.key, mods }, scope)
                  == KeyShortcutConfig::ShortcutId::Count, "local editing key is available");
        check(!keys::adjustmentForKey({edit.key, juce::ModifierKeys::commandModifier, 0}), "command keys pass through");
    }

    const auto press = [&](int key, bool shift) {
        const auto* edit = keys::adjustmentForKey({ key, shift ? juce::ModifierKeys::shiftModifier : 0, 0 });
        if (edit) use(edit->action, edit->parameter);
    };
    for (const auto mode : { AudioEditingScheme::Scheme::CorrectedF0Primary, AudioEditingScheme::Scheme::NotesPrimary }) {
        scheme = mode;
        snapshot->notes = {later, earlier};
        handler.selectAccessibleNote(1);
        press('U', false);
        check(close(snapshot->notes[1].startTime, 0.29) && close(snapshot->notes[1].endTime, 0.7), "U moves start only");
        press('O', false);
        press('U', true);
        check(close(snapshot->notes[1].startTime, 0.3) && close(snapshot->notes[1].endTime, 0.69), "Shift U moves end only");
        press('O', true);
        check(close(snapshot->notes[1].endTime, 0.7) && state.noteSelection.selectedIndices == std::vector<int>{1},
              "Shift O restores end and keeps selection");
    }
    press('K', true);
    check(close(snapshot->notes[1].pitchDriftScale, earlier.pitchDriftScale - 0.01), "Shift K reduces drift");
    press('L', true);
    check(close(snapshot->notes[1].pitchDriftScale, earlier.pitchDriftScale), "Shift L restores drift");
    snapshot->notes[1].startTime = 0;
    const int beforeLimit = commits;
    press('U', false);
    check(event == Event::NoteBoundaryLimit && commits == beforeLimit, "boundary limit leaves undo unchanged");
    snapshot->notes[1].startTime = snapshot->notes[1].endTime - 0.02;
    press('U', true);
    check(event == Event::NoteBoundaryLimit && commits == beforeLimit, "minimum duration is reported without a commit");
    snapshot->notes = { later, earlier };
    snapshot->notes[0].startTime = earlier.endTime;
    press('O', true);
    check(close(snapshot->notes[1].endTime, 0.71) && close(snapshot->notes[0].startTime, 0.71)
          && state.noteSelection.selectedIndices == std::vector<int>{1},
          "neighbour yields at the shared boundary, selected note stays focused");
    if (!failures) std::puts("Accessible note controls passed");
    return failures ? 1 : 0;
}
