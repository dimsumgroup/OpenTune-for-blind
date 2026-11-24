#include "../Source/StandaloneArrangement.h"
#include "../Source/Standalone/KeyboardTuningCommands.h"
#include "../Source/Standalone/TimelineNavigation.h"
#include "../Source/Utils/KeyShortcutConfig.h"

#include <iostream>

int main()
{
    using namespace OpenTune::KeyboardTuningCommands;
    const auto command = juce::ModifierKeys::commandModifier;
    const auto withShift = command | juce::ModifierKeys::shiftModifier;
    if (shortcut(openNotes) != juce::KeyPress('L', command, 0)
        || shortcut(importVocal) != juce::KeyPress('I', withShift, 0)
        || shortcut(playPause) != juce::KeyPress('P', command, 0)
        || shortcut(nextNote) != juce::KeyPress('N', command, 0)
        || shortcut(previousNote) != juce::KeyPress('N', withShift, 0))
        return 9;
    for (int track = 0; track < 9; ++track)
        if (shortcut(firstTrack + track) != juce::KeyPress('1' + track, command, 0))
            return 10;
    if (shortcut(firstTrack + 9).isValid())
        return 11;

    const auto withOption = command | juce::ModifierKeys::altModifier;
    if (shortcut(backFive) != juce::KeyPress('J', withShift, 0)
        || shortcut(forwardFive) != juce::KeyPress('L', withShift, 0)
        || shortcut(backThirty) != juce::KeyPress('J', withOption, 0)
        || shortcut(forwardThirty) != juce::KeyPress('L', withOption, 0)
        || shortcut(goToTime) != juce::KeyPress('G', command, 0)
        || shortcut(readPosition) != juce::KeyPress('T', command, 0)
        || shortcut(readTrackMix) != juce::KeyPress('M', withShift, 0))
        return 12;
    namespace keys = OpenTune::KeyShortcutConfig;
    const auto defaults = keys::KeyShortcutSettings::getDefault();
    const auto scopes = keys::kStandaloneArrangementScope | keys::kPianoRollOpenTuneScope
                      | keys::kPianoRollOpenDyneScope | keys::kPluginEditorGeneralScope;
    const auto contextKey = shortcut(readEditingContext);
    if (!contextKey.isValid()
        || keys::findShortcutForBinding(defaults, {contextKey.getKeyCode(), contextKey.getModifiers()}, scopes)
            != keys::ShortcutId::Count)
        return 22;
    for (int id = backFive; id <= readTrackMix; ++id) {
        const auto key = shortcut(id);
        if (keys::findShortcutForBinding(defaults, {key.getKeyCode(), key.getModifiers()}, scopes) != keys::ShortcutId::Count)
            return 16;
    }
    for (int id = previousClip; id <= auditionClipEnd; ++id) {
        const auto key = shortcut(id);
        if (!key.isValid()
            || keys::findShortcutForBinding(defaults, {key.getKeyCode(), key.getModifiers()}, scopes) != keys::ShortcutId::Count)
            return 17;
        for (int other = openNotes; other < id; ++other)
            if (key == shortcut(other))
                return 18;
    }
    using namespace OpenTune::TimelineNavigation;
    if (parseTime(" 1:20.5 ") != 80.5 || parseTime("80.5") != 80.5
        || parseTime("0") != 0.0 || parseTime(formatTime(3599.99)) != 3599.99
        || parseTime("1:60") || parseTime("1::20") || parseTime("2.-5") || parseTime("12x")
        || parseTime("-1") || parseTime("") || parseTime("0:02.0.1"))
        return 13;

    using OpenTune::StandaloneArrangement;
    StandaloneArrangement arrangement;
    if (!arrangement.getClipMenuEntries().empty())
        return 1;

    auto vocal = StandaloneArrangement::Placement{};
    vocal.contentKey = {OpenTune::DomainKind::StandaloneClip, 1, 0};
    vocal.name = "Vocal.wav";
    vocal.durationSeconds = 2.0;
    auto backing = vocal;
    backing.name = "Backing.wav";
    backing.contentKey.objectId = 2;
    auto secondPhrase = vocal;
    secondPhrase.contentKey.objectId = 3;
    secondPhrase.timelineStartSeconds = 2.0;

    // Simulate a track outside the visible rows, with clips inserted in reverse time order.
    const int vocalTrack = arrangement.getNumTracks() - 1;
    arrangement.setVisibleTrackCount(1);
    if (!arrangement.insertPlacement(vocalTrack, secondPhrase)
        || !arrangement.insertPlacement(vocalTrack, vocal)
        || !arrangement.insertPlacement(0, backing)
        || !arrangement.setActiveTrack(vocalTrack)
        || !arrangement.selectPlacement(vocalTrack, vocal.placementId))
        return 2;

    if (arrangement.nearestPlacementForSeek(vocalTrack, 1.99) != vocal.placementId
        || arrangement.nearestPlacementForSeek(vocalTrack, 2.0) != secondPhrase.placementId
        || arrangement.nearestPlacementForSeek(0, 3.0) != backing.placementId
        || arrangement.nearestPlacementForSeek(1, 3.0) != 0 || arrangement.getProjectEndSeconds() != 4.0)
        return 14;
    auto entries = arrangement.getClipMenuEntries();
    if (entries.size() != 3 || entries[0].name != backing.name
        || entries[1].key.placementId != vocal.placementId || !entries[1].isCurrent
        || entries[2].key.placementId != secondPhrase.placementId || entries[2].isCurrent)
        return 3;

    const auto vocalKey = entries[1].key;
    const auto next = arrangement.adjacentClipOnActiveTrack(true);
    if (!next || next->key.placementId != secondPhrase.placementId || arrangement.adjacentClipOnActiveTrack(false)
        || !arrangement.selectPlacement(vocalTrack, secondPhrase.placementId)
        || arrangement.adjacentClipOnActiveTrack(true))
        return 19;
    const auto previous = arrangement.adjacentClipOnActiveTrack(false);
    if (!previous || previous->key.placementId != vocal.placementId
        || !arrangement.setPlacementName(vocalTrack, secondPhrase.placementId, "Chorus")
        || arrangement.getClipMenuEntries()[2].name != "Chorus")
        return 20;
    if (arrangement.findTrackIndexByIdentity(vocalKey.trackIdentity) != vocalTrack
        || !arrangement.retirePlacement(vocalTrack, vocal.placementId))
        return 4;
    if (arrangement.setPlacementName(vocalTrack, vocal.placementId, "Retired")
        || arrangement.adjacentClipOnActiveTrack(false))
        return 21;
    if (arrangement.nearestPlacementForSeek(vocalTrack, 0.0) != secondPhrase.placementId)
        return 15;
    entries = arrangement.getClipMenuEntries();
    if (entries.size() != 2 || entries[1].key.placementId != secondPhrase.placementId)
        return 5;

    if (!arrangement.removeTrackAndShift(0, arrangement.getNumTracks()))
        return 6;
    const int shiftedTrack = arrangement.findTrackIndexByIdentity(vocalKey.trackIdentity);
    if (shiftedTrack != vocalTrack - 1 || !arrangement.revivePlacement(shiftedTrack, vocal.placementId))
        return 7;
    entries = arrangement.getClipMenuEntries();
    if (entries.size() != 2 || entries.front().key.trackId != shiftedTrack
        || entries.front().key.trackIdentity != vocalKey.trackIdentity
        || entries.front().key.placementId != vocalKey.placementId)
        return 8;

    std::cout << "Clip shortcuts, chronological navigation, rename, retirement and track moves passed.\n";
}
