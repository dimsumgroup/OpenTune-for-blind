// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace OpenTune {

// Freehand points store absolute pitch in cents above A4. The baseline is the
// existing corrected curve. A tail edit adds a ramp to that baseline instead.
class NoteCurveDraft {
public:
    NoteCurveDraft(int first, std::vector<float> existing, float notePitch, bool tail)
        : firstFrame(first), lastFrame(first + static_cast<int>(existing.size()) - 1),
          tailOnly(tail), cursor(tail ? first + (lastFrame - first) * 3 / 4 : first),
          baseline(std::move(existing)), fallbackPitch(notePitch) {}

    float pitchAt(int frame) const {
        if (tailOnly) {
            if (frame < cursor) return original(frame);
            const float fraction = cursor == lastFrame ? 1.0f : float(frame - cursor) / (lastFrame - cursor);
            return original(frame) * std::exp2(fraction * tailCents / 1200.0f);
        }
        const auto right = points.lower_bound(frame);
        if (right == points.end()) return original(frame);
        if (right->first == frame) return hz(right->second);
        if (right == points.begin()) return original(frame);
        const auto left = std::prev(right);
        const float fraction = float(frame - left->first) / (right->first - left->first);
        return hz(left->second + fraction * (right->second - left->second));
    }

    // A zero value tells the manual-correction planner to preserve that frame.
    float changedPitch(int frame) const {
        const float value = pitchAt(frame);
        return std::abs(value - original(frame)) > 0.0001f ? value : 0.0f;
    }

    int value() const {
        return tailOnly ? tailCents : int(std::lround(cents(reference(pitchAt(cursor))) - cents(reference(original(cursor)))));
    }
    void move(int frames) {
        endStroke();
        if (tailOnly) beginEdit();
        moveCursor(frames);
        endStroke();
    }

    void adjust(int delta) {
        endStroke();
        beginEdit();
        if (tailOnly) tailCents = std::clamp(tailCents + delta, -1200, 1200);
        else writePoint(cursor, bounded(cursorCents() + delta));
        endStroke();
    }

    void draw(int frames, int verticalCents) {
        beginEdit();
        if (tailOnly) {
            moveCursor(frames);
            tailCents = std::clamp(tailCents + verticalCents, -1200, 1200);
            return;
        }
        const int from = cursor;
        const float pitch = cursorCents();
        moveCursor(frames);
        if (cursor != from) {
            auto middle = points.upper_bound(std::min(from, cursor));
            const int end = std::max(from, cursor);
            while (middle != points.end() && middle->first < end) {
                active->previous.try_emplace(middle->first, middle->second);
                middle = points.erase(middle);
            }
            writePoint(from, pitch);
        }
        writePoint(cursor, bounded(pitch + verticalCents));
    }

    bool jumpToPoint(bool forward) {
        endStroke();
        if (tailOnly) return false;
        if (forward) {
            const auto next = points.upper_bound(cursor);
            if (next == points.end()) return false;
            cursor = next->first;
        } else {
            const auto next = points.lower_bound(cursor);
            if (next == points.begin()) return false;
            cursor = std::prev(next)->first;
        }
        return true;
    }

    bool deletePoint() {
        endStroke();
        const auto point = points.find(cursor);
        if (point == points.end()) return false;
        beginEdit();
        active->previous.emplace(cursor, point->second);
        points.erase(point);
        endStroke();
        return true;
    }

    void endStroke() {
        if (!active) return;
        active->endCursor = cursor;
        active->endTail = tailCents;
        // A gesture that returns to its original shape preserves the redo stack.
        for (auto it = active->previous.begin(); it != active->previous.end();) {
            if (it->second == pointAt(it->first)) it = active->previous.erase(it);
            else ++it;
        }
        if (!active->previous.empty() || (tailOnly && (cursor != active->startCursor || tailCents != active->startTail))) {
            history.erase(history.begin() + applied, history.end());
            history.push_back(std::move(*active));
            applied = history.size();
        }
        active.reset();
    }

    bool canUndo() const { return applied > 0 || active.has_value(); }
    bool canRedo() const { return applied < history.size() && !active; }

    bool stepHistory(bool undo) {
        endStroke();
        if (undo ? !canUndo() : !canRedo()) return false;
        auto& edit = undo ? history[--applied] : history[applied++];
        for (auto& [frame, previous] : edit.previous) {
            const auto current = pointAt(frame);
            if (previous) points[frame] = *previous;
            else points.erase(frame);
            previous = current;
        }
        cursor = undo ? edit.startCursor : edit.endCursor;
        tailCents = undo ? edit.startTail : edit.endTail;
        return true;
    }

    int firstFrame, lastFrame;
    bool tailOnly;
    int cursor;
private:
    struct Edit {
        int startCursor, startTail, endCursor, endTail;
        std::map<int, std::optional<float>> previous;
    };

    std::optional<Edit> active;
    std::vector<Edit> history;
    std::size_t applied = 0;

    void beginEdit() {
        if (!active) active = Edit{cursor, tailCents, cursor, tailCents, {}};
    }
    void moveCursor(int frames) { cursor = std::clamp(cursor + frames, firstFrame, lastFrame); }
    std::optional<float> pointAt(int frame) const {
        const auto it = points.find(frame);
        if (it == points.end()) return std::nullopt;
        return it->second;
    }
    float cursorCents() const {
        if (const auto stored = pointAt(cursor)) return *stored;
        return cents(reference(pitchAt(cursor)));
    }
    void writePoint(int frame, float value) {
        const auto before = pointAt(frame);
        if (before == value) return;
        active->previous.try_emplace(frame, before);
        points[frame] = value;
    }

    float original(int frame) const { return baseline[frame - firstFrame]; }
    float reference(float pitch) const { return pitch > 0.0f ? pitch : fallbackPitch; }
    static float cents(float pitch) { return 1200.0f * std::log2(pitch / 440.0f); }
    static float hz(float value) { return 440.0f * std::exp2(value / 1200.0f); }
    static float bounded(float value) { return std::clamp(value, cents(20.0f), cents(2000.0f)); }

    std::vector<float> baseline;
    float fallbackPitch;
    int tailCents = 0;
    std::map<int, float> points;
};
} // namespace OpenTune
