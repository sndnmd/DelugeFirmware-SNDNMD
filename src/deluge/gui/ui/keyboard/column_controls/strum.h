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

#include "gui/ui/keyboard/column_controls/control_column.h"
#include <array>
#include <cstdint>

namespace deluge::gui::ui::keyboard::controls {

/// Which of the two strum columns is in charge of the strum speed.
enum class StrumMode : uint8_t {
	OFF,
	FREE, ///< gap between notes in milliseconds
	SYNC, ///< gap between notes as a note value, converted with the tempo at the moment of the press
};

enum class StrumDirection : uint8_t {
	UP,        ///< lowest note first
	DOWN,      ///< highest note first
	ALTERNATE, ///< flips with every strummed chord
};

/// Number of speed pads per strum column (pads 2-5; pad 1 is "off", pads 6-8 are the direction)
constexpr int32_t kNumStrumSpeeds = 4;

/// Values a speed pad of the "strum free" column can be set to: gap between two notes in milliseconds.
/// (Note starts follow the audio engine's block clock, so finer steps would not be heard.)
constexpr std::array<uint16_t, 18> kStrumFreeMsOptions = {5,  10,  15,  20,  25,  30,  40,  50,  60,
                                                          75, 100, 125, 150, 200, 250, 300, 400, 500};
/// Default of the four free pads, as indexes into kStrumFreeMsOptions: 10, 25, 50, 100 ms
constexpr std::array<uint8_t, kNumStrumSpeeds> kStrumFreeDefault = {1, 4, 7, 10};
/// Default of the four sync pads, as steps slower than the fastest value: 64th, 32nd, 16th, 8th
constexpr std::array<uint8_t, kNumStrumSpeeds> kStrumSyncDefault = {0, 1, 2, 3};

/// Strum state shared by the two strum columns. Lives in the clip's keyboard state, so it is per clip.
/// The values of the speed pads are saved with the song; which pad is selected and the direction are not.
struct StrumSettings {
	// What is in effect right now (may be a momentary hold)
	StrumMode mode = StrumMode::OFF;
	uint8_t step = 0;
	StrumDirection direction = StrumDirection::UP;

	// What is latched; restored when a held pad is let go or the column is switched away
	StrumMode storedMode = StrumMode::OFF;
	uint8_t storedStep = 0;
	StrumDirection storedDirection = StrumDirection::UP;

	/// Value of each free speed pad, as an index into kStrumFreeMsOptions. Hold the pad + turn the vertical encoder.
	std::array<uint8_t, kNumStrumSpeeds> freeOption = kStrumFreeDefault;
	/// Value of each sync speed pad, as the number of sync levels slower than the fastest one (see
	/// getFastestSyncLevel()). Hold the pad + turn the vertical encoder.
	std::array<uint8_t, kNumStrumSpeeds> syncOffset = kStrumSyncDefault;
	/// Even / triplet setting of each sync speed pad
	std::array<bool, kNumStrumSpeeds> triplet = {false, false, false, false};

	/// Velocity ramp across a strummed chord, in percent, -100 to +100. No note gets louder than the played
	/// velocity. Negative: the first note is at the played velocity and each further note is softer, the last one
	/// by this much. Positive: a swell - the last note is at the played velocity and the first one is softer by
	/// this much. Hold a direction pad + turn the vertical encoder.
	int8_t velocityRamp = 0;

	/// For StrumDirection::ALTERNATE: direction of the next strummed chord
	bool nextAlternateIsDown = false;

	void latch();
	void revertToStored();

	/// Gap between two notes of a strum in audio samples. 0 means strum is off.
	[[nodiscard]] uint32_t getGapSamples() const;

	/// Whether the chord starting now is strummed downwards. Advances the "alternate" state, so call it once per
	/// strummed chord.
	bool takeNextDirectionIsDown();

	/// Gap of a free speed pad in milliseconds
	[[nodiscard]] uint32_t getFreeMs(uint8_t step) const;

	/// The fastest sync level (see model/sync.h) a pad can have: a 64th at the current song resolution, or the
	/// finest level there is if the resolution has no 64th.
	[[nodiscard]] static int32_t getFastestSyncLevel();
	/// The slowest sync level a pad can have: a whole note (one bar)
	[[nodiscard]] static int32_t getSlowestSyncLevel();
	/// Sync level of a sync speed pad
	[[nodiscard]] int32_t getSyncLevel(uint8_t step) const;
	/// Length of a sync speed pad in internal ticks, taking its even / triplet setting into account
	[[nodiscard]] uint32_t getSyncTicks(uint8_t step) const;

	/// Moves the value of a speed pad along its list. offset > 0 means a longer gap.
	void adjustFreePad(uint8_t step, int32_t offset);
	void adjustSyncPad(uint8_t step, int32_t offset);
	/// Changes the velocity ramp in steps of 10 percent
	void adjustVelocityRamp(int32_t offset);

	/// Velocity of the note at the given position (0 = first) of a strummed chord of numNotes notes
	[[nodiscard]] uint8_t getRampedVelocity(uint8_t velocity, int32_t position, int32_t numNotes) const;

	// Song file: the pad values packed into one number per column
	[[nodiscard]] uint32_t packFreePads() const;
	void unpackFreePads(uint32_t packed);
	[[nodiscard]] uint32_t packSyncPads() const;
	void unpackSyncPads(uint32_t packed);
	[[nodiscard]] bool freePadsAreDefault() const { return freeOption == kStrumFreeDefault; }
	[[nodiscard]] bool syncPadsAreDefault() const {
		return syncOffset == kStrumSyncDefault && triplet == std::array<bool, kNumStrumSpeeds>{};
	}
};

/// Sidebar column that sets the strum speed and direction. Exists twice: "strum free" (milliseconds) and
/// "strum sync" (note values). Both edit the same StrumSettings.
class StrumColumn : public ControlColumn {
public:
	explicit StrumColumn(bool sync) : sync_(sync) {};

	void renderColumn(RGB image[][kDisplayWidth + kSideBarWidth], int32_t column, KeyboardLayout* layout) override;
	bool handleVerticalEncoder(int8_t pad, int32_t offset) override;
	void handleLeavingColumn(ModelStackWithTimelineCounter* modelStackWithTimelineCounter,
	                         KeyboardLayout* layout) override;
	void handlePad(ModelStackWithTimelineCounter* modelStackWithTimelineCounter, PressedPad pad,
	               KeyboardLayout* layout) override;

private:
	void showSpeedPopup(const StrumSettings& settings, uint8_t step);
	void showVelocityRampPopup(const StrumSettings& settings);

	bool sync_;

	// handlePad() is called again for a held pad on every pad event, so remember which press was dealt with
	int8_t lastPressPad_ = -1;
	uint32_t lastPressTime_ = 0;
	/// A value was changed with the vertical encoder while the pad was held: keep the pad selected on release
	bool adjustedDuringPress_ = false;
	/// The pressed sync pad was already the latched one: a short tap flips it between even and triplet
	bool flipTripletOnRelease_ = false;
};

} // namespace deluge::gui::ui::keyboard::controls
