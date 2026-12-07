/*
 * Copyright © 2016-2024 Synthstrom Audible Limited
 *
 * This file is part of The Synthstrom Audible Deluge Firmware.
 *
 * The Synthstrom Audible Deluge Firmware is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

// The sums behind the strum's speed curve and hold. Free of any other firmware header, so they can be compiled and
// tested on a desktop machine (tests/unit/strum_tests.cpp).

#include <algorithm>
#include <array>
#include <cstdint>

namespace deluge::gui::ui::keyboard::controls {

/// The times the hold setting steps through, in milliseconds
constexpr std::array<uint16_t, 11> kStrumHoldMsOptions = {50, 100, 150, 200, 300, 400, 500, 750, 1000, 1500, 2000};
/// The hold setting runs from -kStrumHoldSteps to +kStrumHoldSteps
constexpr int32_t kStrumHoldSteps = kStrumHoldMsOptions.size();

/// The time a hold setting stands for, in milliseconds.
/// Above 0 the notes of a strummed chord ring on that long after the chord is let go: +1 is the shortest time.
/// Below 0 each note lasts that long from its start, however long the chord is held: -1 is the longest time, so
/// turning further down makes the notes shorter. 0 gives 0: the notes end when the chord is let go.
constexpr uint32_t strumHoldMs(int32_t hold) {
	if (hold > 0) {
		return kStrumHoldMsOptions[std::min(hold, kStrumHoldSteps) - 1];
	}
	if (hold < 0) {
		return kStrumHoldMsOptions[kStrumHoldSteps - std::min(-hold, kStrumHoldSteps)];
	}
	return 0;
}

/// How long after the first note of a strummed chord the note at `position` (0 = first) starts, in the unit of `gap`.
/// `curve` is the speed curve in percent, -100 to +100. At 0 the notes are `gap` apart. Above 0 the strum speeds up:
/// the first gaps are longer and the last ones shorter. Below 0 it slows down. The time from the first note to the
/// last stays the same, and no gap ever shrinks to less than a fifth of `gap`.
constexpr uint32_t strumNoteDelay(uint32_t gap, int32_t position, int32_t numNotes, int32_t curve) {
	int32_t numGaps = numNotes - 1;
	position = std::clamp<int32_t>(position, 0, std::max<int32_t>(numGaps, 0));
	uint64_t even = static_cast<uint64_t>(gap) * position;
	if (curve == 0 || numGaps < 2) {
		return even; // one gap can't be longer or shorter than itself
	}
	// Gap number j is gap * (1 + c * (numGaps - 1 - 2j) / (numGaps - 1)), with c running to +-0.8. Summed up to
	// `position` that is the even delay plus gap * c * position * (numGaps - position) / (numGaps - 1).
	int64_t c = std::clamp<int32_t>(curve, -100, 100) * 4 / 5;
	int64_t bend = static_cast<int64_t>(gap) * c * position * (numGaps - position) / (100 * (numGaps - 1));
	return static_cast<int64_t>(even) + bend;
}

} // namespace deluge::gui::ui::keyboard::controls
