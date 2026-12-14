#pragma once

#include "Utils/ContentTimelineProjection.h"
#include "Utils/TimeGrid.h"
#include "Utils/Note.h"
#include "Standalone/TimelineNavigation.h"
#include "UI/ViewMapper.h"

namespace OpenTune {

/**
 * PianoRollTimeMap - stateless single-content time conversion chain.
 *
 *   source --tauForward--> output(content) --projection--> timeline --ViewMapper--> screen x
 *
 * Notes / F0 / curves / anchors are stored in SOURCE time; TimeGrid owns
 * source <-> output; Projection owns output <-> timeline; ViewMapper owns
 * timeline <-> screen x.  The formulas are moved verbatim from the existing
 * call sites: absolute time values, sample/frame conversion, llround
 * rounding, clamps and invalid-path semantics are unchanged.
 *
 * timeGrid is bound by reference; the caller guarantees the snapshot
 * outlives the map.
 */
struct PianoRollTimeMap
{
    const ContentTimelineProjection projection;
    const TimeGridSnapshot* const timeGrid;
    const ViewMapper coords;

    PianoRollTimeMap(const ContentTimelineProjection& contentProjection,
                     const TimeGridSnapshot& grid,
                     ViewMapper mapper) noexcept
        : projection(contentProjection), timeGrid(&grid), coords(mapper) {}

    // source -> timeline: tauForward then projectContentTimeToTimeline.
    double sourceToTimeline(double sourceSeconds) const noexcept
    {
        return projection.projectContentTimeToTimeline(timeGrid->tauForward(sourceSeconds));
    }

    juce::Range<double> audibleNoteRange(const Note& note) const
    {
        const double start = std::max({0.0, projection.timelineStartSeconds, sourceToTimeline(note.startTime)});
        const double end = std::min(projection.timelineEndSeconds(), sourceToTimeline(note.endTime));
        return {start, std::max(start, end)};
    }

    juce::Range<double> noteAuditionRange(const std::vector<Note>& notes, int selected, bool withNeighbours) const
    {
        if (!juce::isPositiveAndBelow(selected, static_cast<int>(notes.size()))) return {};
        auto range = audibleNoteRange(notes[selected]);
        if (range.isEmpty() || !withNeighbours) return range;

        const auto key = std::make_pair(notes[selected].startTime, selected);
        std::optional<std::pair<double, int>> previous, next;
        for (int i = 0; i < static_cast<int>(notes.size()); ++i) {
            if (i == selected || audibleNoteRange(notes[i]).isEmpty()) continue;
            const auto candidate = std::make_pair(double(notes[i].startTime), i);
            if (candidate < key && (!previous || candidate > *previous)) previous = candidate;
            if (candidate > key && (!next || candidate < *next)) next = candidate;
        }
        if (previous) range = range.getUnionWith(audibleNoteRange(notes[previous->second]));
        if (next) range = range.getUnionWith(audibleNoteRange(notes[next->second]));
        return range;
    }

    int nearestPlayableNote(const std::vector<Note>& notes, double time, int preferred) const
    {
        int best = -1;
        std::tuple<double, bool, bool, double> bestRank;
        for (size_t i = 0; i < notes.size(); ++i) {
            const auto range = audibleNoteRange(notes[i]);
            if (range.isEmpty())
                continue;
            const int index = static_cast<int>(i);
            const auto rank = TimelineNavigation::intervalRank(time, range.getStart(), range.getEnd(), index == preferred);
            if (best < 0 || rank < bestRank) {
                best = index;
                bestRank = rank;
            }
        }
        return best;
    }

    // Earliest audible part of the selected notes inside this placement's timeline window.
    std::optional<double> selectedPlaybackStart(const std::vector<Note>& notes,
                                                const std::vector<int>& selected) const
    {
        std::optional<double> first;
        for (int index : selected) {
            if (!juce::isPositiveAndBelow(index, static_cast<int>(notes.size())))
                continue;
            const auto range = audibleNoteRange(notes[static_cast<size_t>(index)]);
            if (!range.isEmpty() && (!first || range.getStart() < *first))
                first = range.getStart();
        }
        return first;
    }

    // timeline -> source: projectTimelineTimeToContent then tauInverse.
    double timelineToSource(double timelineSeconds) const noexcept
    {
        return timeGrid->tauInverse(projection.projectTimelineTimeToContent(timelineSeconds));
    }

    // source -> screen x: sourceToTimeline then ViewMapper::timeToX.
    int sourceToX(double sourceSeconds) const noexcept
    {
        return coords.timeToX(sourceToTimeline(sourceSeconds));
    }

    // source -> 连续 screen x: sourceToTimeline then ViewMapper::timeToXExact（不取整）。
    double sourceToXExact(double sourceSeconds) const noexcept
    {
        return coords.timeToXExact(sourceToTimeline(sourceSeconds));
    }

    // screen x -> source: ViewMapper::xToTime then timelineToSource.
    double xToSource(int x) const noexcept
    {
        return timelineToSource(coords.xToTime(x));
    }
};

} // namespace OpenTune
