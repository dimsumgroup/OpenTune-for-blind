#pragma once

#include "../Utils/TrackConstants.h"
#include "UI/ToolIds.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>

namespace OpenTune::KeyboardTuningCommands {

// IDs are shared by the system menu bar, the in-window menu and the editor key listener.
enum : juce::CommandID {
    openNotes = 0x7400,
    importVocal,
    playPause,
    nextNote,
    previousNote,
    firstTrack,
    backFive = firstTrack + MaxTracks,
    forwardFive,
    backThirty,
    forwardThirty,
    goToTime,
    readPosition,
    readTrackMix,
    toggleMute,
    toggleSolo,
    lowerTrackVolume,
    raiseTrackVolume,
    resetTrackVolume,
    compareNote,
    trackpadPitch,
    firstNoteAdjustment
};

struct NoteAdjustment {
    const char* name;
    int key;
    bool shift;
    NoteParameter parameter;
    NoteControl action;
};

// The letter bindings belong to the focused Notes list. Registering them as
// application-wide shortcuts would take letters away from text fields.
inline constexpr std::array<NoteAdjustment, 6> noteAdjustments {{
    { "Move note start earlier by 10 ms", 'U', false, NoteParameter::StartTime, NoteControl::Decrease },
    { "Move note start later by 10 ms", 'O', false, NoteParameter::StartTime, NoteControl::Increase },
    { "Move note end earlier by 10 ms", 'U', true, NoteParameter::EndTime, NoteControl::Decrease },
    { "Move note end later by 10 ms", 'O', true, NoteParameter::EndTime, NoteControl::Increase },
    { "Reduce pitch drift by 1%", 'K', true, NoteParameter::Drift, NoteControl::Decrease },
    { "Increase pitch drift by 1%", 'L', true, NoteParameter::Drift, NoteControl::Increase }
}};

inline constexpr juce::CommandID exportAlignedTrack = firstNoteAdjustment + static_cast<int>(noteAdjustments.size());

enum : juce::CommandID { drawCurve = exportAlignedTrack + 1, editTail, readClipRange, splitSelectedClip, exportTrack48, returnToDraft, draftMix };
enum : juce::CommandID {
    previousClip = draftMix + 1, nextClip, findClip, renameClip,
    clipStartEarlier, clipStartLater, clipEndEarlier, clipEndLater,
    auditionClipStart, auditionClipEnd,
    noteDetails, noteAudition, noteResetPitch, noteSplit, noteMerge,
    noteLessModulation, noteMoreModulation, noteLessVolume, noteMoreVolume, noteEq, autoCorrect,
    previousTimeHandle, nextTimeHandle, readTimeHandle, addTimeHandle,
    moveTimeHandleEarlier, moveTimeHandleLater, removeTimeHandle, extendPreviousTimeHandle, extendNextTimeHandle,
    readEditingContext, addNoteByTime, addAnchorLineByTime, clearCorrectionByTime, addSingleAnchorByTime
};

inline constexpr std::array<const char*, 9> timeHandleCommandNames {{
    "Previous time handle", "Next time handle", "Read selected time handle",
    "Insert time handle at playhead", "Move time handle earlier by 10 ms",
    "Move time handle later by 10 ms", "Remove selected time handle",
    "Extend selection to previous time handle", "Extend selection to next time handle"
}};

inline const char* keyboardPitchEditName(KeyboardPitchEdit edit)
{
    switch (edit) {
        case KeyboardPitchEdit::AddNote: return "Add missed note by time...";
        case KeyboardPitchEdit::AnchorLine: return "Draw pitch line between two anchors...";
        case KeyboardPitchEdit::ClearCorrection: return "Restore pitch in a time range...";
        case KeyboardPitchEdit::SingleAnchor: return "Set a single pitch anchor by time...";
    }
    return "";
}

inline const char* clipCommandName(juce::CommandID id)
{
    switch (id) {
        case previousClip: return "Previous clip on selected track";
        case nextClip: return "Next clip on selected track";
        case findClip: return "Find clip by name or time...";
        case renameClip: return "Rename selected clip...";
        case clipStartEarlier: return "Move clip start earlier by 10 ms";
        case clipStartLater: return "Move clip start later by 10 ms";
        case clipEndEarlier: return "Move clip end earlier by 10 ms";
        case clipEndLater: return "Move clip end later by 10 ms";
        case auditionClipStart: return "Audition around clip start";
        case auditionClipEnd: return "Audition around clip end";
        default: return nullptr;
    }
}

struct NoteCommand {
    const char* name;
    NoteControl action;
    NoteParameter parameter = NoteParameter::PitchCent;
};

inline constexpr std::array<NoteCommand, 9> noteCommands {{
    { "Read selected note details", NoteControl::Details },
    { "Audition selected note", NoteControl::Audition },
    { "Restore selected note pitch", NoteControl::OriginalPitch },
    { "Split selected note", NoteControl::Split },
    { "Merge selected note with next", NoteControl::Merge },
    { "Reduce note modulation by 1%", NoteControl::Decrease, NoteParameter::Modulation },
    { "Increase note modulation by 1%", NoteControl::Increase, NoteParameter::Modulation },
    { "Lower note volume by 0.1 dB", NoteControl::Decrease, NoteParameter::Volume },
    { "Raise note volume by 0.1 dB", NoteControl::Increase, NoteParameter::Volume }
}};

inline const NoteCommand* noteCommand(juce::CommandID id)
{
    const int index = id - noteDetails;
    return juce::isPositiveAndBelow(index, static_cast<int>(noteCommands.size()))
        ? &noteCommands[static_cast<size_t>(index)] : nullptr;
}
inline const char* detailedEditName(juce::CommandID id)
{
    switch (id) {
        case returnToDraft: return "Return to vocal draft";
        case draftMix: return "Play or stop draft with accompaniment";
        case exportTrack48: return "Export selected track at 48 kHz";
        case drawCurve: return "Draw note pitch curve";
        case editTail: return "Adjust note tail";
        case readClipRange: return "Read selected clip range";
        case splitSelectedClip: return "Split selected clip at playhead";
        default: return nullptr;
    }
}

inline const NoteAdjustment* adjustmentForCommand(juce::CommandID id)
{
    const int index = id - firstNoteAdjustment;
    return juce::isPositiveAndBelow(index, static_cast<int>(noteAdjustments.size()))
        ? &noteAdjustments[static_cast<size_t>(index)] : nullptr;
}

inline const NoteAdjustment* adjustmentForKey(const juce::KeyPress& key)
{
    for (const auto& entry : noteAdjustments) {
        const juce::ModifierKeys mods(entry.shift ? juce::ModifierKeys::shiftModifier : 0);
        if (key.getKeyCode() == entry.key && key.getModifiers().withoutMouseButtons() == mods)
            return &entry;
    }
    return nullptr;
}

inline const char* navigationName(juce::CommandID id)
{
    switch (id) {
        case backFive:     return "Back 5 seconds";
        case forwardFive:  return "Forward 5 seconds";
        case backThirty:   return "Back 30 seconds";
        case forwardThirty: return "Forward 30 seconds";
        case goToTime:     return "Go to time...";
        case readPosition: return "Read playhead position";
        default:           return nullptr;
    }
}

inline const char* trackMixName(juce::CommandID id)
{
    switch (id) {
        case readTrackMix:     return "Read track mix";
        case toggleMute:       return "Track mute";
        case toggleSolo:       return "Track solo";
        case lowerTrackVolume: return "Lower track volume by 1 dB";
        case raiseTrackVolume: return "Raise track volume by 1 dB";
        case resetTrackVolume: return "Reset track volume to 0 dB";
        default:               return nullptr;
    }
}

inline juce::KeyPress shortcut(juce::CommandID id)
{
    const int cmd = juce::ModifierKeys::commandModifier;
    if (id == readEditingContext) return {'T', cmd | juce::ModifierKeys::altModifier, 0};
    if (id == previousClip || id == nextClip) return {id == previousClip ? '[' : ']', cmd, 0};
    if (id == findClip) return {'F', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == renameClip) return {'R', cmd | juce::ModifierKeys::altModifier, 0};
    if (id == auditionClipStart || id == auditionClipEnd)
        return {id == auditionClipStart ? 'U' : 'O', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id >= clipStartEarlier && id <= clipEndLater) {
        const bool end = id >= clipEndEarlier;
        const bool later = id == clipStartLater || id == clipEndLater;
        return {later ? 'O' : 'U', cmd | juce::ModifierKeys::altModifier
                                 | (end ? juce::ModifierKeys::shiftModifier : 0), 0};
    }
    if (id == returnToDraft) return {'D', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == exportTrack48) return {'E', cmd | juce::ModifierKeys::altModifier, 0};
    if (id == drawCurve) return {'C', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == editTail) return {'Y', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == readClipRange) return {'R', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == splitSelectedClip) return {'X', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == openNotes) return {'L', cmd, 0};
    if (id == exportAlignedTrack) return {'E', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == importVocal) return {'I', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == playPause) return {'P', cmd, 0};
    if (id == trackpadPitch) return {'T', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == compareNote) return {'P', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == nextNote) return {'N', cmd, 0};
    if (id == previousNote) return {'N', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == backFive || id == forwardFive)
        return {id == backFive ? 'J' : 'L', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == backThirty || id == forwardThirty)
        return {id == backThirty ? 'J' : 'L', cmd | juce::ModifierKeys::altModifier, 0};
    if (id == goToTime) return {'G', cmd, 0};
    if (id == readPosition) return {'T', cmd, 0};
    if (id == readTrackMix) return {'M', cmd | juce::ModifierKeys::shiftModifier, 0};
    const int track = id - firstTrack;
    if (juce::isPositiveAndBelow(track, juce::jmin(9, MaxTracks)))
        return {'1' + track, cmd, 0};
    return {};
}
}
