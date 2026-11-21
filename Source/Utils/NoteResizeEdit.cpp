#include "NoteResizeEdit.h"

#include <algorithm>
#include <utility>

namespace OpenTune {

NoteResizeEditPlan planNoteResizeEdit(const std::vector<Note>& notes,
                                      int noteIndex,
                                      NoteResizeEdge edge,
                                      double clampedTime,
                                      double minDuration)
{
    NoteResizeEditPlan plan;
    plan.afterNotes = notes;
    if (noteIndex < 0 || noteIndex >= static_cast<int>(plan.afterNotes.size())
        || edge == NoteResizeEdge::None)
        return plan;

    const auto index = static_cast<std::size_t>(noteIndex);
    const Note& originalTarget = notes[index];
    auto& target = plan.afterNotes[index];
    plan.dirtyStartTime = originalTarget.startTime;
    plan.dirtyEndTime = originalTarget.endTime;

    // Hosts can supply valid notes in storage order instead of time order.
    // Keep the edit attached to its original index and locate its musical neighbour.
    const bool left = edge == NoteResizeEdge::Left;
    const auto targetPosition = std::make_pair(originalTarget.startTime, index);
    std::size_t neighbour = notes.size();
    for (std::size_t i = 0; i < notes.size(); ++i) {
        const auto candidate = std::make_pair(notes[i].startTime, i);
        if (left ? candidate >= targetPosition : candidate <= targetPosition)
            continue;
        if (neighbour == notes.size()) {
            neighbour = i;
            continue;
        }
        const auto best = std::make_pair(notes[neighbour].startTime, neighbour);
        if (left ? candidate > best : candidate < best)
            neighbour = i;
    }

    if (left) {
        double newStart = std::min(clampedTime, target.endTime - minDuration);
        newStart = std::max(0.0, newStart);
        if (neighbour < notes.size()) {
            const auto& prev = plan.afterNotes[neighbour];
            if (newStart < prev.endTime) {
                const double oldPrevEnd = prev.endTime;
                newStart = std::max(newStart, std::min(prev.endTime, prev.startTime + minDuration));
                if (newStart < prev.endTime) {
                    auto& yielded = plan.afterNotes[neighbour];
                    yielded.endTime = newStart;
                    yielded.dirty = true;
                    plan.dirtyStartTime = std::min(plan.dirtyStartTime, yielded.startTime);
                    plan.dirtyEndTime = std::max(plan.dirtyEndTime, oldPrevEnd);
                }
            }
        }
        target.startTime = newStart;
        plan.dirtyStartTime = std::min(plan.dirtyStartTime, target.startTime);
    } else if (edge == NoteResizeEdge::Right) {
        double newEnd = std::max(clampedTime, target.startTime + minDuration);
        if (neighbour < notes.size()) {
            const auto& next = plan.afterNotes[neighbour];
            if (newEnd > next.startTime) {
                const double oldNextStart = next.startTime;
                newEnd = std::min(newEnd, std::max(next.startTime, next.endTime - minDuration));
                if (newEnd > next.startTime) {
                    auto& yielded = plan.afterNotes[neighbour];
                    yielded.startTime = newEnd;
                    yielded.dirty = true;
                    plan.dirtyStartTime = std::min(plan.dirtyStartTime, oldNextStart);
                    plan.dirtyEndTime = std::max(plan.dirtyEndTime, yielded.endTime);
                }
            }
        }
        target.endTime = newEnd;
        plan.dirtyEndTime = std::max(plan.dirtyEndTime, target.endTime);
    }

    target.dirty = true;
    return plan;
}

} // namespace OpenTune
