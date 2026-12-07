/*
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

#include "definitions_cxx.hpp"
#include "model/fugue/fugue_transform.h"
#include <cstdint>

class InstrumentClip;
class Output;

namespace deluge::fugue {

constexpr int32_t kNumLayers = 3; // layers 2, 3 and 4; the pattern itself is the first

/// What a roll decided for one layer
struct LayerChoice {
	bool on{false}; // false if no role of this layer's kind fits the pattern (its notes would leave the note range)
	Role role{Role::BASS};
	uint8_t value{0}; // which of the role's windows / speeds / distances
	uint32_t seed{1};
};

struct RollChoices {
	bool valid{false};
	LayerChoice layers[kNumLayers];
};

enum class Result : uint8_t {
	DONE,
	NEEDS_CONFIRMATION, // a target already holds notes; nothing has been written
	FAILED,
};

/// Fugue: writes three layers derived from the notes of the current clip, each in a role of its own (see
/// fugue_transform.h), onto three cloned tracks - or, where a track can't be cloned, into the three clips below.
/// A roll picks the roles and whatever they leave open. Nothing in here is saved with the song.
class Fugue {
public:
	/// The Fugue menu has been left: the next overwrite will ask again
	void endVisit() { overwriteConfirmed = false; }

	/// Rolls new layers and writes them. Shows its own popups.
	Result roll() { return run(Request::ROLL); }
	/// Writes the roll before the current one again
	Result previous() { return run(Request::PREVIOUS); }
	/// The user said yes to "Overwrite?": writes what roll() or previous() held back
	void confirmOverwrite() {
		overwriteConfirmed = true;
		run(Request::PENDING);
	}

private:
	enum class Request : uint8_t { ROLL, PREVIOUS, PENDING };
	struct SourceNote;

	// The roll that is in the layers now and the one before it, and the clip they were rolled for
	RollChoices current;
	RollChoices before;
	InstrumentClip* rollSource{nullptr}; // only ever compared, never used

	// What a roll or a step back is waiting to write once the user has confirmed overwriting
	RollChoices pending;
	bool pendingIsPrevious{false};

	bool overwriteConfirmed{false};

	Result run(Request request);
	Result runWithNotes(Request request, InstrumentClip* source, const SourceNote* sourceNotes, int32_t numSourceNotes,
	                    FugueNote* workNotes);
	Output* getLayerOutput(InstrumentClip* source, int32_t layerIndex);
	InstrumentClip* createLayerClip(InstrumentClip* source, int32_t section, InstrumentClip* insertBelow);
	void discardLayerClip(InstrumentClip* clip);
	Output* createLayerInstrument(InstrumentClip* source, InstrumentClip* layerClip);
	bool writeLayer(InstrumentClip* source, InstrumentClip* target, bool targetIsNew, const FugueNote* notes,
	                int32_t numNotes, const SourceNote* sourceNotes, Role role);
};

extern Fugue fugue;

} // namespace deluge::fugue
