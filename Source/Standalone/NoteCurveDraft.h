// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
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
    void move(int frames) { cursor = std::clamp(cursor + frames, firstFrame, lastFrame); }

    void adjust(int delta) {
        if (tailOnly) tailCents = std::clamp(tailCents + delta, -1200, 1200);
        else points[cursor] = bounded(cents(reference(pitchAt(cursor))) + delta);
    }

    void draw(int frames, int verticalCents) {
        if (tailOnly) {
            move(frames);
            adjust(verticalCents);
            return;
        }
        const int from = cursor;
        const float pitch = cents(reference(pitchAt(from)));
        move(frames);
        if (cursor != from) {
            points.erase(points.upper_bound(std::min(from, cursor)), points.lower_bound(std::max(from, cursor)));
            points[from] = pitch;
        }
        points[cursor] = bounded(pitch + verticalCents);
    }

    int firstFrame, lastFrame;
    bool tailOnly;
    int cursor;
private:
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
