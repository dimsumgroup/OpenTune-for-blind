#pragma once

#include <algorithm>

namespace OpenTune {

// Screen coordinates are logical points. Only movement relative to the position
// where the user began the audition affects the selected note.
struct TrackpadPitchGesture {
    int originY;
    int originCents = 0;

    int centsAt(int screenY) const noexcept
    {
        return std::clamp(originCents + (originY - screenY) / 2, -1200, 1200);
    }

    void nudgeAt(int screenY, int cents) noexcept
    {
        originCents = std::clamp(centsAt(screenY) + cents, -1200, 1200);
        originY = screenY;
    }
};

} // namespace OpenTune
