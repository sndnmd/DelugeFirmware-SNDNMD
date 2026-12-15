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

#include "strum.h"
#include "gui/ui/keyboard/layout/column_controls.h"
#include "hid/display/display.h"
#include "model/clip/instrument_clip.h"
#include "model/song/song.h"
#include "model/sync.h"
#include "playback/playback_handler.h"
#include "processing/engines/audio_engine.h"
#include "storage/flash_storage.h"
#include "util/functions.h"
#include <algorithm>

namespace deluge::gui::ui::keyboard::controls {

namespace {
constexpr int32_t kPadOff = 0;
constexpr int32_t kPadFirstSpeed = 1;
constexpr int32_t kPadFirstDirection = kPadFirstSpeed + kNumStrumSpeeds; // 5

StrumSettings& currentStrumSettings() {
	return getCurrentInstrumentClip()->keyboardState.columnControl.strum;
}
} // namespace

// --- StrumSettings ---------------------------------------------------------------------------------------------

void StrumSettings::latch() {
	storedMode = mode;
	storedStep = step;
	storedDirection = direction;
}

void StrumSettings::revertToStored() {
	mode = storedMode;
	step = storedStep;
	direction = storedDirection;
}

uint32_t StrumSettings::getFreeMs(uint8_t step) const {
	return kStrumFreeMsOptions[std::min<size_t>(freeOption[step], kStrumFreeMsOptions.size() - 1)];
}

int32_t StrumSettings::getFastestSyncLevel() {
	// A sync level lasts 3 << (SYNC_LEVEL_256TH - level) internal ticks, and its name follows the song's
	// resolution: the level that reads "64th" is (10 - magnitude). Never go finer than the finest level.
	return std::clamp<int32_t>(10 - currentSong->getInputTickMagnitude(), SYNC_LEVEL_WHOLE, SYNC_LEVEL_256TH);
}

int32_t StrumSettings::getSlowestSyncLevel() {
	// The level that reads "1 bar" is (4 - magnitude)
	return std::clamp<int32_t>(4 - currentSong->getInputTickMagnitude(), SYNC_LEVEL_WHOLE, getFastestSyncLevel());
}

int32_t StrumSettings::getSyncLevel(uint8_t step) const {
	return std::max<int32_t>(getFastestSyncLevel() - syncOffset[step], getSlowestSyncLevel());
}

uint32_t StrumSettings::getSyncTicks(uint8_t step) const {
	uint32_t shift = SYNC_LEVEL_256TH - getSyncLevel(step);
	// a triplet is two thirds of the even value: (3 << shift) * 2 / 3
	return (triplet[step] ? uint32_t{2} : uint32_t{3}) << shift;
}

void StrumSettings::adjustFreePad(uint8_t step, int32_t offset) {
	int32_t option = static_cast<int32_t>(freeOption[step]) + offset;
	freeOption[step] = std::clamp<int32_t>(option, 0, kStrumFreeMsOptions.size() - 1);
}

void StrumSettings::adjustSyncPad(uint8_t step, int32_t offset) {
	int32_t maxOffset = getFastestSyncLevel() - getSlowestSyncLevel();
	// start from what the pad plays right now, in case its stored value is out of range at this resolution
	int32_t current = std::min<int32_t>(syncOffset[step], maxOffset);
	syncOffset[step] = std::clamp<int32_t>(current + offset, 0, maxOffset);
}

void StrumSettings::adjustVelocityRamp(int32_t offset) {
	velocityRamp = std::clamp<int32_t>(velocityRamp + offset * 10, -100, 100);
}

void StrumSettings::adjustSpeedCurve(int32_t offset) {
	speedCurve = std::clamp<int32_t>(speedCurve + offset * 10, -100, 100);
}

void StrumSettings::adjustHold(int32_t offset) {
	hold = std::clamp<int32_t>(hold + offset, -kStrumHoldSteps, kStrumHoldSteps);
}

uint32_t StrumSettings::getRingOnSamples() const {
	return (hold > 0) ? (strumHoldMs(hold) * kSampleRate) / 1000 : 0;
}

uint32_t StrumSettings::getFixedLengthSamples() const {
	return (hold < 0) ? (strumHoldMs(hold) * kSampleRate) / 1000 : 0;
}

uint8_t StrumSettings::getRampedVelocity(uint8_t velocity, int32_t position, int32_t numNotes) const {
	if (velocityRamp == 0 || numNotes < 2) {
		return velocity;
	}
	// No note ever gets louder than the played velocity.
	// Negative ramp: the first note is at the played velocity and the notes fall away, the last one is the softest.
	// Positive ramp: a swell - the first note is the softest and the last note is at the played velocity.
	position = std::clamp<int32_t>(position, 0, numNotes - 1);
	int32_t stepsBelow = (velocityRamp < 0) ? position : (numNotes - 1 - position);
	int32_t amount = (velocityRamp < 0) ? -velocityRamp : velocityRamp;
	int32_t reduction = (static_cast<int32_t>(velocity) * amount * stepsBelow) / (100 * (numNotes - 1));
	return std::clamp<int32_t>(velocity - reduction, 1, std::max<int32_t>(velocity, 1));
}

uint32_t StrumSettings::packFreePads() const {
	uint32_t packed = 0;
	for (int32_t i = 0; i < kNumStrumSpeeds; i++) {
		packed |= static_cast<uint32_t>(freeOption[i] & 0x1F) << (i * 5);
	}
	return packed;
}

void StrumSettings::unpackFreePads(uint32_t packed) {
	for (int32_t i = 0; i < kNumStrumSpeeds; i++) {
		uint32_t option = (packed >> (i * 5)) & 0x1F;
		freeOption[i] = std::min<uint32_t>(option, kStrumFreeMsOptions.size() - 1);
	}
}

uint32_t StrumSettings::packSyncPads() const {
	uint32_t packed = 0;
	for (int32_t i = 0; i < kNumStrumSpeeds; i++) {
		packed |= static_cast<uint32_t>(syncOffset[i] & 0x0F) << (i * 4);
		packed |= static_cast<uint32_t>(triplet[i] ? 1 : 0) << (16 + i);
	}
	return packed;
}

void StrumSettings::unpackSyncPads(uint32_t packed) {
	for (int32_t i = 0; i < kNumStrumSpeeds; i++) {
		// at most 8 steps between the finest and the coarsest sync level
		syncOffset[i] = std::min<uint32_t>((packed >> (i * 4)) & 0x0F, SYNC_LEVEL_256TH - SYNC_LEVEL_WHOLE);
		triplet[i] = ((packed >> (16 + i)) & 1) != 0;
	}
}

uint32_t StrumSettings::getGapSamples() const {
	switch (mode) {
	case StrumMode::FREE:
		return (getFreeMs(step) * kSampleRate) / 1000;

	case StrumMode::SYNC: {
		// Tempo at this moment; not tied to the playhead, so it works the same with the transport stopped
		uint32_t samples = getSyncTicks(step) * playbackHandler.getTimePerInternalTick();
		return std::max<uint32_t>(samples, 1);
	}

	case StrumMode::OFF:
	default:
		return 0;
	}
}

bool StrumSettings::takeNextDirectionIsDown() {
	switch (direction) {
	case StrumDirection::DOWN:
		return true;

	case StrumDirection::ALTERNATE: {
		bool down = nextAlternateIsDown;
		nextAlternateIsDown = !nextAlternateIsDown;
		return down;
	}

	case StrumDirection::UP:
	default:
		return false;
	}
}

// --- StrumColumn -----------------------------------------------------------------------------------------------

void StrumColumn::renderColumn(RGB image[][kDisplayWidth + kSideBarWidth], int32_t column, KeyboardLayout* layout) {
	StrumSettings& settings = currentStrumSettings();
	bool inCharge = (settings.mode == (sync_ ? StrumMode::SYNC : StrumMode::FREE));

	// Pad 1: off. Lit whenever this column is not the one setting the speed.
	image[kPadOff][column] = inCharge ? RGB{0x10, 0x10, 0x10} : RGB{0x90, 0x90, 0x90};

	// Pads 2-5: speed. Free = orange, sync even = turquoise, sync triplet = pink.
	for (int32_t i = 0; i < kNumStrumSpeeds; i++) {
		bool selected = inCharge && settings.step == i;
		uint8_t dim = 0x18 + i * 0x0C; // slower pads a little brighter, like the velocity column
		RGB colour;
		if (!sync_) {
			colour = selected ? RGB{0xFF, 0x80, 0x10} : RGB{dim, static_cast<uint8_t>(dim / 3), 0};
		}
		else if (settings.triplet[i]) {
			colour = selected ? RGB{0xFF, 0x30, 0x90} : RGB{dim, 0, static_cast<uint8_t>(dim / 2)};
		}
		else {
			colour = selected ? RGB{0x20, 0xFF, 0xB0} : RGB{0, dim, static_cast<uint8_t>(dim / 2)};
		}
		image[kPadFirstSpeed + i][column] = colour;
	}

	// Pads 6-8: direction up / down / alternate
	for (int32_t i = 0; i < 3; i++) {
		bool selected = (static_cast<int32_t>(settings.direction) == i);
		image[kPadFirstDirection + i][column] = selected ? RGB{0xFF, 0xFF, 0xFF} : RGB{0x14, 0x14, 0x20};
	}
}

bool StrumColumn::handleVerticalEncoder(int8_t pad, int32_t offset) {
	if (pad < kPadFirstSpeed) {
		return false;
	}
	StrumSettings& settings = currentStrumSettings();

	// Hold a direction pad + turn: the velocity ramp across the strum, its speed curve or the hold - whichever the
	// last press of the encoder moved to
	if (pad >= kPadFirstDirection) {
		switch (settings.adjust) {
		case StrumAdjust::SPEED_CURVE:
			settings.adjustSpeedCurve(offset);
			showSpeedCurvePopup(settings);
			break;
		case StrumAdjust::HOLD:
			settings.adjustHold(offset);
			showHoldPopup(settings);
			break;
		case StrumAdjust::VELOCITY_RAMP:
		default:
			settings.adjustVelocityRamp(offset);
			showVelocityRampPopup(settings);
			break;
		}
		adjustedDuringPress_ = true;
		return true;
	}

	// Hold a speed pad + turn: change the value of that pad
	uint8_t step = pad - kPadFirstSpeed;
	if (sync_) {
		settings.adjustSyncPad(step, offset);
	}
	else {
		settings.adjustFreePad(step, offset);
	}
	adjustedDuringPress_ = true;
	showSpeedPopup(settings, step);
	return true;
};

bool StrumColumn::handleVerticalEncoderPress(int8_t pad) {
	if (pad < kPadFirstDirection) {
		return false;
	}
	// Hold a direction pad + press: move on to the next of the three things turning adjusts
	StrumSettings& settings = currentStrumSettings();
	char const* name7SEG;
	switch (settings.adjust) {
	case StrumAdjust::VELOCITY_RAMP:
		settings.adjust = StrumAdjust::SPEED_CURVE;
		name7SEG = "CURV";
		break;
	case StrumAdjust::SPEED_CURVE:
		settings.adjust = StrumAdjust::HOLD;
		name7SEG = "HOLD";
		break;
	case StrumAdjust::HOLD:
	default:
		settings.adjust = StrumAdjust::VELOCITY_RAMP;
		name7SEG = "RAMP";
		break;
	}

	// The OLED has room for the name and the value; the 7-segment display shows the name now and the value on turning
	if (display->have7SEG()) {
		display->displayPopup(name7SEG);
	}
	else if (settings.adjust == StrumAdjust::SPEED_CURVE) {
		showSpeedCurvePopup(settings);
	}
	else if (settings.adjust == StrumAdjust::HOLD) {
		showHoldPopup(settings);
	}
	else {
		showVelocityRampPopup(settings);
	}
	adjustedDuringPress_ = true; // The pad stays selected when let go, as after turning
	return true;
}

void StrumColumn::handleLeavingColumn(ModelStackWithTimelineCounter* modelStackWithTimelineCounter,
                                      KeyboardLayout* layout) {
	// The top pad doubles as the "hold + turn to change column type" pad, so undo whatever the held pad did
	currentStrumSettings().revertToStored();
	lastPressPad_ = -1;
	adjustedDuringPress_ = false;
	flipTripletOnRelease_ = false;
};

void StrumColumn::handlePad(ModelStackWithTimelineCounter* modelStackWithTimelineCounter, PressedPad pad,
                            KeyboardLayout* layout) {
	StrumSettings& settings = currentStrumSettings();
	bool isSpeedPad = (pad.y >= kPadFirstSpeed && pad.y < kPadFirstDirection);

	if (pad.active) {
		// Only act once per press
		if (pad.y == lastPressPad_ && pad.timeLastPadPress == lastPressTime_) {
			return;
		}
		lastPressPad_ = pad.y;
		lastPressTime_ = pad.timeLastPadPress;
		adjustedDuringPress_ = false;
		flipTripletOnRelease_ = false;

		if (pad.y == kPadOff) {
			settings.mode = StrumMode::OFF;
			display->displayPopup(l10n::get(l10n::String::STRING_FOR_COLUMN_STRUM_OFF));
		}
		else if (isSpeedPad) {
			uint8_t step = pad.y - kPadFirstSpeed;
			// A short tap on the sync pad that is already latched flips it between even and triplet. Decided on
			// release, because holding that pad and turning the encoder changes its value instead.
			flipTripletOnRelease_ = (sync_ && settings.storedMode == StrumMode::SYNC && settings.storedStep == step);
			settings.mode = sync_ ? StrumMode::SYNC : StrumMode::FREE;
			settings.step = step;
			if (!flipTripletOnRelease_) {
				showSpeedPopup(settings, step);
			}
		}
		else {
			settings.direction = static_cast<StrumDirection>(pad.y - kPadFirstDirection);
			if (settings.direction == StrumDirection::ALTERNATE) {
				settings.nextAlternateIsDown = false; // always begin with an upstroke
			}
			static char const* const namesOLED[] = {"Strum up", "Strum down", "Strum alternate"};
			static char const* const names7SEG[] = {"UP", "DOWN", "ALT"};
			auto idx = static_cast<int32_t>(settings.direction);
			display->displayPopup(display->haveOLED() ? namesOLED[idx] : names7SEG[idx]);
		}
	}
	else {
		bool wasThisPress = (pad.y == lastPressPad_);
		if (wasThisPress) {
			lastPressPad_ = -1;
		}
		// The held flag of the pad is already cleared when the release gets here, so measure the press ourselves
		bool held =
		    (AudioEngine::audioSampleTimer - pad.timeLastPadPress) > static_cast<uint32_t>(FlashStorage::holdTime);

		if (wasThisPress && adjustedDuringPress_) {
			// a value was just changed with this pad held: the pad stays selected, however long it was held
			settings.latch();
		}
		else if (!held) {
			// short press: latch
			if (wasThisPress && isSpeedPad && flipTripletOnRelease_) {
				uint8_t step = pad.y - kPadFirstSpeed;
				settings.triplet[step] = !settings.triplet[step];
				showSpeedPopup(settings, step);
			}
			settings.latch();
		}
		else {
			// long press was momentary: fall back
			settings.revertToStored();
		}
		adjustedDuringPress_ = false;
		flipTripletOnRelease_ = false;
	}
};

void StrumColumn::showVelocityRampPopup(const StrumSettings& settings) {
	DEF_STACK_STRING_BUF(buffer, 30);
	if (display->haveOLED()) {
		buffer.append("Strum velocity ");
		if (settings.velocityRamp > 0) {
			buffer.append("+");
		}
		buffer.appendInt(settings.velocityRamp);
		buffer.append("%");
	}
	else {
		buffer.appendInt(settings.velocityRamp);
	}
	display->displayPopup(buffer.c_str());
}

void StrumColumn::showSpeedCurvePopup(const StrumSettings& settings) {
	DEF_STACK_STRING_BUF(buffer, 30);
	if (display->haveOLED()) {
		buffer.append("Strum curve ");
		if (settings.speedCurve > 0) {
			buffer.append("+");
		}
		buffer.appendInt(settings.speedCurve);
		buffer.append("%");
	}
	else {
		buffer.appendInt(settings.speedCurve);
	}
	display->displayPopup(buffer.c_str());
}

void StrumColumn::showHoldPopup(const StrumSettings& settings) {
	DEF_STACK_STRING_BUF(buffer, 30);
	int32_t ms = strumHoldMs(settings.hold);
	if (display->haveOLED()) {
		if (settings.hold == 0) {
			buffer.append("Strum hold off");
		}
		else {
			// Above 0 the notes ring on after the chord is let go; below 0 they are shorter than it is held
			buffer.append((settings.hold > 0) ? "Strum hold " : "Strum short ");
			buffer.appendInt(ms);
			buffer.append(" ms");
		}
	}
	else if (settings.hold == 0) {
		buffer.append("OFF");
	}
	else {
		// In seconds, to fit four digits with the sign: "0.50", "-0.50", "-2.00"
		if (settings.hold < 0) {
			buffer.append("-");
		}
		buffer.appendInt(ms / 1000);
		buffer.append(".");
		buffer.appendInt((ms % 1000) / 10, 2);
	}
	display->displayPopup(buffer.c_str());
}

void StrumColumn::showSpeedPopup(const StrumSettings& settings, uint8_t step) {
	DEF_STACK_STRING_BUF(buffer, 30);

	if (!sync_) {
		if (display->haveOLED()) {
			buffer.append("Strum ");
			buffer.appendInt(settings.getFreeMs(step));
			buffer.append(" ms");
		}
		else {
			buffer.appendInt(settings.getFreeMs(step));
		}
	}
	else {
		int32_t level = settings.getSyncLevel(step);
		bool triplet = settings.triplet[step];
		int32_t tickMagnitude = currentSong->getInputTickMagnitude();

		if (display->haveOLED()) {
			// same naming as delay / arp sync, e.g. "16th-notes" or "16th-tplts"
			syncValueToString(triplet ? (SYNC_TYPE_TRIPLET + level - 1) : level, buffer, tickMagnitude);
		}
		else {
			// 4 characters: "16TH" for even, "T16" for triplet
			int32_t noteMagnitude =
			    getNoteMagnitudeFfromNoteLength(uint32_t{3} << (SYNC_LEVEL_256TH - level), tickMagnitude);
			if (triplet) {
				buffer.append("T");
				if (noteMagnitude < 0) {
					buffer.appendInt(1 << (0 - noteMagnitude));
				}
				else {
					buffer.append("BAR");
				}
			}
			else {
				getNoteLengthNameFromMagnitude(buffer, noteMagnitude, nullptr, false);
			}
		}
	}

	display->displayPopup(buffer.c_str());
}

} // namespace deluge::gui::ui::keyboard::controls
