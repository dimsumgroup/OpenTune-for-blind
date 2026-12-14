#pragma once

#include "TimelineNavigation.h"
#include "Utils/F0Timeline.h"
#include "Utils/PitchUtils.h"
#include "UI/PianoRoll/PianoRollTimeMap.h"

namespace OpenTune {

// Scientific pitch notation: A4 is MIDI 69. MIDI pitch numbers also work.
inline std::optional<float> parseKeyboardPitch(juce::String input)
{
    input = input.trim();
    if (auto midi = TimelineNavigation::parseTime(input);
        midi && !input.containsChar(':') && *midi > 0.0 && *midi <= 127.0)
        return PitchUtils::midiToFreq(static_cast<float>(*midi));

    const auto letters = juce::String("CDEFGAB");
    const int letter = letters.indexOfChar(input.toUpperCase()[0]);
    if (letter < 0)
        return {};
    constexpr int semitones[] = {0, 2, 4, 5, 7, 9, 11};
    int pitchClass = semitones[letter];
    int octaveStart = 1;
    if (input[1] == '#' || input[1] == 0x266f) {
        ++pitchClass;
        ++octaveStart;
    } else if (input[1] == 'b' || input[1] == 'B' || input[1] == 0x266d) {
        --pitchClass;
        ++octaveStart;
    }
    const auto octave = input.substring(octaveStart);
    if (octave != "-1" && (octave.length() != 1 || !octave.containsOnly("0123456789")))
        return {};
    const int midi = 12 * (octave.getIntValue() + 1) + pitchClass;
    if (midi < 1 || midi > 127)
        return {};
    return PitchUtils::midiToFreq(static_cast<float>(midi));
}

inline std::optional<juce::Range<double>> keyboardPitchSourceRange(const PianoRollTimeMap& map,
                                                                   double start, double end)
{
    if (!map.projection.isValid() || !std::isfinite(start) || !std::isfinite(end)
        || start < map.projection.timelineStartSeconds - 1.0e-6
        || end > map.projection.timelineEndSeconds() + 1.0e-6 || !(start < end))
        return {};
    const double first = map.timelineToSource(std::max(start, map.projection.timelineStartSeconds));
    const double last = map.timelineToSource(std::min(end, map.projection.timelineEndSeconds()));
    if (!(first < last))
        return {};
    return juce::Range<double>{first, last};
}

} // namespace OpenTune
