#pragma once

#include "../Utils/TrackConstants.h"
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
    compareNote
};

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
    if (id == openNotes) return {'L', cmd, 0};
    if (id == importVocal) return {'I', cmd | juce::ModifierKeys::shiftModifier, 0};
    if (id == playPause) return {'P', cmd, 0};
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
