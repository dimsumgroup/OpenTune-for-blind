#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <optional>
#include <tuple>

namespace OpenTune::TimelineNavigation {

// At a shared boundary prefer the interval beginning there. In overlapping takes
// keep the current one. In a rest use the nearest edge, then the earlier interval.
inline auto intervalRank(double time, double start, double end, bool preferred)
{
    return std::make_tuple(std::max({0.0, start - time, time - end}),
                           !(start <= time && time < end), !preferred, start);
}

inline std::optional<double> parseTime(juce::String input)
{
    input = input.trim();
    const bool hasMinutes = input.containsChar(':');
    const auto minutes = hasMinutes ? input.upToFirstOccurrenceOf(":", false, false) : juce::String("0");
    const auto seconds = hasMinutes ? input.fromFirstOccurrenceOf(":", false, false) : input;
    const auto whole = seconds.upToFirstOccurrenceOf(".", false, false);
    const auto fraction = seconds.fromFirstOccurrenceOf(".", false, false);
    if (minutes.isEmpty() || !minutes.containsOnly("0123456789")
        || whole.isEmpty() || !whole.containsOnly("0123456789")
        || (seconds.containsChar('.') && (fraction.isEmpty() || !fraction.containsOnly("0123456789"))))
        return std::nullopt;
    const auto part = seconds.getDoubleValue();
    const auto result = minutes.getDoubleValue() * 60.0 + part;
    if (!std::isfinite(result) || (hasMinutes && part >= 60.0))
        return std::nullopt;
    return result;
}

inline juce::String formatTime(double seconds)
{
    const auto hundredths = static_cast<juce::int64>(std::llround(std::max(0.0, seconds) * 100.0));
    return juce::String(hundredths / 6000) + ":"
        + juce::String((hundredths / 100) % 60).paddedLeft('0', 2) + "."
        + juce::String(hundredths % 100).paddedLeft('0', 2);
}

}
