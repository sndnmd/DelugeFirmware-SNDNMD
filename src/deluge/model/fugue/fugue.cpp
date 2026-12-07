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

#include "model/fugue/fugue.h"
#include "definitions_cxx.hpp"
#include "gui/l10n/l10n.h"
#include "hid/display/display.h"
#include "memory/general_memory_allocator.h"
#include "model/action/action_logger.h"
#include "model/clip/instrument_clip.h"
#include "model/instrument/instrument.h"
#include "model/instrument/midi_instrument.h"
#include "model/model_stack.h"
#include "model/note/note.h"
#include "model/note/note_row.h"
#include "model/song/song.h"
#include "playback/mode/session.h"
#include "storage/storage_manager.h"
#include "util/d_string.h"
#include "util/d_stringbuf.h"
#include "util/functions.h"
#include <algorithm>

namespace deluge::fugue {

Fugue fugue{};

static_assert(sizeof(Song::fugueLayerOutputs) == kNumLayers * sizeof(Output*));

struct Fugue::SourceNote {
	int32_t y;
	int32_t pos;
	int32_t length;
	uint8_t velocity;
	uint8_t probability;
	uint8_t fill;
	Iterance iterance;
};

namespace {

/// What a roll needs to know about a role: its name, and the windows / speeds / distances to pick from
struct RoleInfo {
	l10n::String name;
	bool inSixteenthsOfABar; // the values are lengths of time; otherwise they are plain numbers
	int8_t numValues;
	int8_t defaultValue; // picked twice as often as each of the others
	int8_t values[6];
};

// In the order of the Role enum
constexpr RoleInfo kRoleInfo[kNumRoles] = {
    {l10n::String::STRING_FOR_FUGUE_ROLE_BASS, true, 3, 0, {4, 8, 16}},  // window: beat, half bar, bar
    {l10n::String::STRING_FOR_FUGUE_ROLE_HIGH, false, 3, 0, {2, 3, 4}},  // every Nth note
    {l10n::String::STRING_FOR_FUGUE_ROLE_LONG, true, 3, 1, {8, 16, 32}}, // window: half bar, bar, 2 bars
    {l10n::String::STRING_FOR_FUGUE_ROLE_FAST, false, 3, 0, {2, 3, 4}},  // speed
    // how much later: 8th, dotted 8th, quarter, half bar, bar, 2 bars
    {l10n::String::STRING_FOR_FUGUE_ROLE_ECHO, true, 6, 1, {2, 3, 4, 8, 16, 32}},
    {l10n::String::STRING_FOR_FUGUE_ROLE_CANON, true, 6, 4, {2, 3, 4, 8, 16, 32}},
    {l10n::String::STRING_FOR_FUGUE_ROLE_MIRROR, false, 1, 0, {1}},
};

/// The roles a layer's roll picks from. One layer is low, one sparse, one busy, so they leave each other room.
struct LayerKind {
	int8_t numRoles;
	Role roles[4];
};

constexpr LayerKind kLayerKinds[kNumLayers] = {
    {1, {Role::BASS}},
    {2, {Role::HIGH, Role::LONG}},
    {4, {Role::ECHO, Role::CANON, Role::MIRROR, Role::FAST}},
};

const RoleInfo& getRoleInfo(Role role) {
	return kRoleInfo[util::to_underlying(role)];
}

/// The role's window, speed or distance in the units fugueApplyLayer() wants: ticks, or the plain number
int32_t getAmount(const LayerChoice& choice) {
	const RoleInfo& info = getRoleInfo(choice.role);
	int32_t amount = info.values[std::min<int32_t>(choice.value, info.numValues - 1)];
	if (info.inSixteenthsOfABar) {
		amount = (int32_t)std::max<int64_t>((int64_t)currentSong->getBarLength() * amount / 16, 1);
	}
	return amount;
}

void popup(l10n::String string) {
	display->displayPopup(l10n::get(string));
}

/// Shows which roles a roll gave the layers: "Bass / High / Canon". On the 7-segment display the names scroll.
void showRoll(const RollChoices& roll) {
	DEF_STACK_STRING_BUF(text, 48);
	for (const LayerChoice& choice : roll.layers) {
		if (!choice.on) {
			continue;
		}
		if (!text.empty()) {
			text.append(display->haveOLED() ? " / " : " ");
		}
		text.append(l10n::get(getRoleInfo(choice.role).name));
	}

	if (display->haveOLED()) {
		display->displayPopup(text.c_str());
		return;
	}
	display->cancelPopup();
	bool andAHalf;
	if (display->getEncodedPosFromLeft(99999, text.c_str(), &andAHalf) > kNumericDisplayLength) {
		display->setScrollingText(text.c_str(), 0, kInitialFlashTime + kFlashTime);
	}
	else {
		display->setText(text.c_str());
	}
}

InstrumentClip* findSessionClip(Output* output, int32_t section, Clip* exclude) {
	for (int32_t i = 0; i < currentSong->sessionClips.getNumElements(); i++) {
		Clip* clip = currentSong->sessionClips.getClipAtIndex(i);
		if (clip != exclude && clip->output == output && clip->section == section
		    && clip->type == ClipType::INSTRUMENT) {
			return static_cast<InstrumentClip*>(clip);
		}
	}
	return nullptr;
}

bool isOutputInSong(Output* output) {
	for (Output* thisOutput = currentSong->firstOutput; thisOutput != nullptr; thisOutput = thisOutput->next) {
		if (thisOutput == output) {
			return true;
		}
	}
	return false;
}

void getScale(InstrumentClip* clip, FugueScale* scale) {
	const MusicalKey& key = currentSong->key;
	int32_t size = key.modeNotes.count();
	scale->active = clip->isScaleModeClip() && size >= 1 && size <= 12;
	if (!scale->active) {
		return;
	}
	scale->root = key.rootNote;
	scale->size = size;
	for (int32_t i = 0; i < size; i++) {
		scale->notes[i] = key.modeNotes[i];
	}
}

Error makeFilePath(Instrument* instrument, String* name, String* path) {
	path->set(&instrument->dirPath);
	Error error = path->concatenate("/");
	if (error == Error::NONE) {
		error = path->concatenate(name);
	}
	if (error == Error::NONE) {
		error = path->concatenate(".XML");
	}
	return error;
}

/// Whether the layers can get tracks of their own. If not, they go into the clips below on the same track.
bool canCloneTrack(InstrumentClip* clip) {
	if (clip == nullptr || clip->output == nullptr) {
		return false;
	}
	switch (clip->output->type) {
	case OutputType::SYNTH:
		return true;
	case OutputType::MIDI_OUT:
		// MPE zones and internal destinations have no channel suffixes
		return static_cast<MIDIInstrument*>(clip->output)->getChannel() < 16;
	default:
		// CV: one instrument per CV channel, and the output is monophonic anyway
		return false;
	}
}

} // namespace

/// The track made for this layer last time, if it is still there
Output* Fugue::getLayerOutput(InstrumentClip* source, int32_t layerIndex) {
	if (currentSong->fugueSourceOutput != source->output) {
		return nullptr;
	}
	Output* output = currentSong->fugueLayerOutputs[layerIndex];
	if (output == nullptr || output == source->output || !isOutputInSong(output)
	    || output->type != source->output->type) {
		return nullptr;
	}
	return output;
}

/// Makes an empty copy of the source clip (same sound settings, length, scale mode and colour) and puts it in the
/// song directly below `insertBelow`.
InstrumentClip* Fugue::createLayerClip(InstrumentClip* source, int32_t section, InstrumentClip* insertBelow) {
	if (!currentSong->sessionClips.ensureEnoughSpaceAllocated(1)) {
		display->displayError(Error::INSUFFICIENT_RAM);
		return nullptr;
	}

	char modelStackMemory[MODEL_STACK_MAX_SIZE];
	ModelStackWithTimelineCounter* modelStack =
	    setupModelStackWithSong(modelStackMemory, currentSong)->addTimelineCounter(source);

	Error error = source->clone(modelStack, false);
	if (error != Error::NONE) {
		display->displayError(error);
		return nullptr;
	}

	// clone() has pointed the model stack at the new clip
	auto* newClip = static_cast<InstrumentClip*>(modelStack->getTimelineCounter());
	newClip->section = section;
	newClip->onKeyboardScreen = false;
	newClip->onAutomationClipView = false;

	// Notes, MPE and automation all go: the layer gets its own notes, and automation is not copied
	newClip->clear(nullptr, modelStack, true, true);

	int32_t index = currentSong->sessionClips.getIndexForClip(insertBelow);
	if (index < 0) {
		index = 0;
	}
	// Can't fail - we ensured enough space in advance
	currentSong->sessionClips.insertClipAtIndex(newClip, index);
	return newClip;
}

/// Takes a clip made by createLayerClip() back out of the song
void Fugue::discardLayerClip(InstrumentClip* clip) {
	int32_t index = currentSong->sessionClips.getIndexForClip(clip);
	if (index >= 0) {
		currentSong->sessionClips.deleteAtIndex(index);
	}
	clip->~InstrumentClip();
	delugeDealloc(clip);
}

/// Gives the layer's clip an instrument of its own: a clone of the source's. Returns it, or nullptr (after showing
/// why).
Output* Fugue::createLayerInstrument(InstrumentClip* source, InstrumentClip* layerClip) {
	char modelStackMemory[MODEL_STACK_MAX_SIZE];
	ModelStackWithTimelineCounter* modelStack =
	    setupModelStackWithSong(modelStackMemory, currentSong)->addTimelineCounter(layerClip);

	Instrument* newInstrument = nullptr;

	// MIDI: same channel, next free suffix
	if (source->output->type == OutputType::MIDI_OUT) {
		auto* sourceInstrument = static_cast<MIDIInstrument*>(source->output);
		int32_t channel = sourceInstrument->getChannel();
		int32_t suffix = sourceInstrument->channelSuffix + 1;
		for (; suffix < 26; suffix++) {
			if (currentSong->getInstrumentFromPresetSlot(OutputType::MIDI_OUT, channel, suffix, nullptr, nullptr, false)
			    == nullptr) {
				break;
			}
		}
		if (suffix < 0 || suffix >= 26) {
			popup(l10n::String::STRING_FOR_NO_UNUSED_CHANNELS_AVAILABLE);
			return nullptr;
		}

		bool instrumentAlreadyInSong = false;
		newInstrument = currentSong->getNonAudioInstrumentToSwitchTo(
		    OutputType::MIDI_OUT, Availability::INSTRUMENT_UNUSED, channel, suffix, &instrumentAlreadyInSong);
		if (newInstrument == nullptr) {
			return nullptr; // It has shown its own popup
		}

		// Same steps as stock grid view when it copies a MIDI clip to a new track
		layerClip->output = newInstrument;
		Error error = layerClip->setNonAudioInstrument(newInstrument, currentSong);
		if (error != Error::NONE) {
			layerClip->output = source->output;
			display->displayError(error);
			return nullptr;
		}
		if (!instrumentAlreadyInSong) {
			currentSong->addOutput(newInstrument);
		}
	}

	// Synth: read the preset from the card again, like "Clone" in the preset browser does
	else {
		auto* sourceInstrument = static_cast<Instrument*>(source->output);

		String filePath;
		FilePointer filePointer;
		Error error = makeFilePath(sourceInstrument, &sourceInstrument->name, &filePath);
		if (error != Error::NONE) {
			display->displayError(error);
			return nullptr;
		}
		if (!StorageManager::fileExists(filePath.get(), &filePointer)) {
			// Only presets that have a file on the card can be cloned
			display->displayError(Error::FILE_NOT_SAVED);
			return nullptr;
		}

		// A name nobody uses yet, neither in the song nor on the card: "name 2", "name 3" ...
		String newName;
		bool foundName = false;
		for (int32_t number = 2; number < 100 && !foundName; number++) {
			newName.set(&sourceInstrument->name);
			error = newName.concatenate(" ");
			if (error == Error::NONE) {
				error = newName.concatenateInt(number);
			}
			if (error != Error::NONE) {
				display->displayError(error);
				return nullptr;
			}
			if (currentSong->getInstrumentFromPresetSlot(OutputType::SYNTH, 0, -1, newName.get(),
			                                             sourceInstrument->dirPath.get(), true, true)
			    != nullptr) {
				continue;
			}
			String newPath;
			if (makeFilePath(sourceInstrument, &newName, &newPath) == Error::NONE
			    && StorageManager::fileExists(newPath.get())) {
				continue;
			}
			foundName = true;
		}
		if (!foundName) {
			display->displayError(Error::UNSPECIFIED);
			return nullptr;
		}

		error =
		    StorageManager::loadInstrumentFromFile(currentSong, nullptr, OutputType::SYNTH, false, &newInstrument,
		                                           &filePointer, &sourceInstrument->name, &sourceInstrument->dirPath);
		if (error != Error::NONE || newInstrument == nullptr) {
			display->displayError(error != Error::NONE ? error : Error::UNSPECIFIED);
			return nullptr;
		}
		newInstrument->name.set(&newName);
		newInstrument->editedByUser = true; // So the song saves it in full - there is no file of that name

		display->displayLoadingAnimationText("Loading", false, true);
		error = newInstrument->loadAllAudioFiles(true);
		display->removeLoadingAnimation();
		if (error != Error::NONE) {
			currentSong->deleteOutput(newInstrument);
			display->displayError(error);
			return nullptr;
		}

		// The layer's clip takes the source clip's current knob values (without its automation)
		error = layerClip->changeInstrument(modelStack, newInstrument, nullptr, InstrumentRemoval::NONE, source);
		if (error != Error::NONE) {
			currentSong->deleteOutput(newInstrument);
			display->displayError(error);
			return nullptr;
		}
		currentSong->addOutput(newInstrument);
	}

	if (newInstrument->getActiveClip() == nullptr) {
		newInstrument->setActiveClip(modelStack);
	}
	return newInstrument;
}

/// Replaces the target's notes with this layer's. Sound settings and automation of the target are left alone.
bool Fugue::writeLayer(InstrumentClip* source, InstrumentClip* target, bool targetIsNew, const FugueNote* notes,
                       int32_t numNotes, const SourceNote* sourceNotes, Role role) {
	char modelStackMemory[MODEL_STACK_MAX_SIZE];
	ModelStackWithTimelineCounter* modelStack =
	    setupModelStackWithSong(modelStackMemory, currentSong)->addTimelineCounter(target);

	if (!targetIsNew) {
		target->stopAllNotesPlaying(modelStack);
		target->clear(nullptr, modelStack, false, true); // notes and MPE, not automation

		// Don't let chromatic notes rewrite the song's scale through a scale-mode target
		if (target->inScaleMode && !source->inScaleMode) {
			target->inScaleMode = false;
		}
	}

	// Every row of a layer follows the layer's clip length and direction
	for (int32_t i = 0; i < target->noteRows.getNumElements(); i++) {
		NoteRow* noteRow = target->noteRows.getElement(i);
		noteRow->loopLengthIfIndependent = 0;
		noteRow->sequenceDirectionMode = SequenceDirection::OBEY_PARENT;
	}

	if (target->loopLength != source->loopLength) {
		currentSong->setClipLength(target, source->loopLength, nullptr);
	}

	// The notes come sorted by pitch, so each row is filled in one go, in position order
	int32_t velocityPercent = fugueVelocityPercent(role);
	bool allWritten = true;
	for (int32_t i = 0; i < numNotes; i++) {
		const FugueNote& note = notes[i];
		const SourceNote& sourceNote = sourceNotes[note.tag];

		ModelStackWithNoteRow* modelStackWithNoteRow =
		    target->getOrCreateNoteRowForYNote(note.y, modelStack, nullptr, nullptr);
		NoteRow* noteRow = modelStackWithNoteRow->getNoteRowAllowNull();
		if (noteRow == nullptr) {
			allWritten = false; // Out of RAM
			break;
		}
		int32_t velocity = std::max<int32_t>(sourceNote.velocity * velocityPercent / 100, 1);
		noteRow->attemptNoteAdd(note.pos, note.length, velocity, sourceNote.probability, sourceNote.iterance,
		                        sourceNote.fill, modelStackWithNoteRow, nullptr);
	}

	// Scroll so the lowest note sits on the second row from the bottom
	if (numNotes > 0) {
		target->yScroll = target->getYVisualFromYNote(notes[0].y, currentSong) - 1;
	}

	if (!allWritten) {
		display->displayError(Error::INSUFFICIENT_RAM);
	}
	return allWritten;
}

Result Fugue::run(Request request) {
	using enum l10n::String;

	InstrumentClip* source = getCurrentInstrumentClip();
	if (source == nullptr || source->type != ClipType::INSTRUMENT || source->output == nullptr) {
		popup(STRING_FOR_FUGUE_CANT);
		return Result::FAILED;
	}
	OutputType outputType = source->output->type;
	bool typeOk =
	    (outputType == OutputType::SYNTH || outputType == OutputType::MIDI_OUT || outputType == OutputType::CV);
	if (!typeOk || source->isArrangementOnlyClip()) {
		popup(STRING_FOR_FUGUE_CANT);
		return Result::FAILED;
	}

	// --- Take a snapshot of the source notes ------------------------------------------------------------------------
	int32_t maxNotes = 0;
	for (int32_t i = 0; i < source->noteRows.getNumElements(); i++) {
		maxNotes += source->noteRows.getElement(i)->notes.getNumElements();
	}
	if (maxNotes == 0) {
		popup(STRING_FOR_FUGUE_NO_NOTES);
		return Result::FAILED;
	}

	auto* sourceNotes =
	    static_cast<SourceNote*>(GeneralMemoryAllocator::get().allocLowSpeed(maxNotes * sizeof(SourceNote)));
	// A fast layer writes each note several times
	auto* workNotes = static_cast<FugueNote*>(
	    GeneralMemoryAllocator::get().allocLowSpeed(maxNotes * kFugueMaxSpeed * sizeof(FugueNote)));

	Result result = Result::FAILED;
	if (sourceNotes == nullptr || workNotes == nullptr) {
		display->displayError(Error::INSUFFICIENT_RAM);
	}
	else {
		int32_t numSourceNotes = 0;
		int32_t sourceLength = source->loopLength;
		for (int32_t i = 0; i < source->noteRows.getNumElements(); i++) {
			NoteRow* noteRow = source->noteRows.getElement(i);
			// A row with its own length only contributes what lies inside it and inside the clip
			int32_t rowLength = noteRow->loopLengthIfIndependent ? noteRow->loopLengthIfIndependent : sourceLength;
			rowLength = std::min(rowLength, sourceLength);
			for (int32_t n = 0; n < noteRow->notes.getNumElements() && numSourceNotes < maxNotes; n++) {
				Note* note = noteRow->notes.getElement(n);
				if (note->pos < 0 || note->pos >= rowLength) {
					continue;
				}
				SourceNote& sourceNote = sourceNotes[numSourceNotes++];
				sourceNote.y = noteRow->getNoteCode();
				sourceNote.pos = note->pos;
				sourceNote.length = std::clamp<int32_t>(note->getLength(), 1, sourceLength);
				sourceNote.velocity = note->getVelocity();
				sourceNote.probability = note->getProbability();
				sourceNote.fill = note->getFill();
				sourceNote.iterance = note->getIterance();
			}
		}

		if (numSourceNotes == 0) {
			popup(STRING_FOR_FUGUE_NO_NOTES);
		}
		else {
			result = runWithNotes(request, source, sourceNotes, numSourceNotes, workNotes);
		}
	}

	if (sourceNotes != nullptr) {
		delugeDealloc(sourceNotes);
	}
	if (workNotes != nullptr) {
		delugeDealloc(workNotes);
	}
	return result;
}

Result Fugue::runWithNotes(Request request, InstrumentClip* source, const SourceNote* sourceNotes,
                           int32_t numSourceNotes, FugueNote* workNotes) {
	using enum l10n::String;

	int32_t sourceLength = source->loopLength;
	FugueScale scale;
	getScale(source, &scale);

	// Runs one layer's maths into workNotes
	auto makeNotes = [&](const LayerChoice& choice, FugueError* error) {
		for (int32_t i = 0; i < numSourceNotes; i++) {
			workNotes[i] = {sourceNotes[i].y, sourceNotes[i].pos, sourceNotes[i].length, i};
		}
		FugueLayer layer;
		layer.role = choice.role;
		layer.amount = getAmount(choice);
		layer.seed = choice.seed;
		return fugueApplyLayer(workNotes, numSourceNotes, sourceLength, scale, layer, error);
	};

	// Another clip than last time: the rolls kept for stepping back were not made for this one
	if (request != Request::PENDING && rollSource != source) {
		rollSource = source;
		current.valid = false;
		before.valid = false;
	}

	// --- Which roll to write ----------------------------------------------------------------------------------------
	RollChoices roll;
	bool isPrevious = false;

	if (request == Request::PREVIOUS) {
		if (!before.valid) {
			popup(STRING_FOR_FUGUE_NO_PREVIOUS);
			return Result::FAILED;
		}
		roll = before;
		isPrevious = true;
	}
	else if (request == Request::PENDING) {
		if (!pending.valid) {
			return Result::FAILED;
		}
		roll = pending;
		isPrevious = pendingIsPrevious;
		pending.valid = false;
	}
	else {
		for (int32_t l = 0; l < kNumLayers; l++) {
			const LayerKind& kind = kLayerKinds[l];
			LayerChoice& choice = roll.layers[l];
			// Start with a random role of this layer's kind; if its notes would leave the note range, try the others
			int32_t firstRole = random(kind.numRoles - 1);
			for (int32_t r = 0; r < kind.numRoles && !choice.on; r++) {
				choice.role = kind.roles[(firstRole + r) % kind.numRoles];
				const RoleInfo& info = getRoleInfo(choice.role);

				int32_t value = random(info.numValues); // One more than there are values...
				choice.value = (value < info.numValues) ? value : info.defaultValue; // ...which is the default again

				// Coming a whole clip later is the same as not coming later at all: take the next distance that isn't
				if (choice.role == Role::ECHO || choice.role == Role::CANON) {
					for (int32_t v = 0; v < info.numValues && (getAmount(choice) % sourceLength) == 0; v++) {
						choice.value = (choice.value + 1) % info.numValues;
					}
				}

				choice.seed = (uint32_t)getNoise();
				FugueError error;
				makeNotes(choice, &error);
				choice.on = (error == FugueError::NONE);
			}
			roll.valid = roll.valid || choice.on;
		}
		if (!roll.valid) {
			popup(STRING_FOR_FUGUE_OUT_OF_RANGE);
			return Result::FAILED;
		}
	}

	// --- Check everything before writing anything -------------------------------------------------------------------
	// Layers get tracks of their own in the pattern's row, or (CV, MPE) the three clips below on the pattern's track
	bool toTracks = canCloneTrack(source);
	Output* layerOutput[kNumLayers]{};
	InstrumentClip* existing[kNumLayers]{};
	bool needsConfirmation = false;

	for (int32_t l = 0; l < kNumLayers; l++) {
		if (!roll.layers[l].on) {
			continue;
		}
		// An earlier roll may no longer fit if the pattern has been edited since
		FugueError error;
		makeNotes(roll.layers[l], &error);
		if (error != FugueError::NONE) {
			popup(STRING_FOR_FUGUE_OUT_OF_RANGE);
			return Result::FAILED;
		}

		int32_t section = source->section + (toTracks ? 0 : (l + 1));
		if (section >= kMaxNumSections) {
			popup(STRING_FOR_FUGUE_NO_ROOM);
			return Result::FAILED;
		}

		Output* output = source->output;
		if (toTracks) {
			layerOutput[l] = getLayerOutput(source, l);
			output = layerOutput[l];
		}
		if (output != nullptr) {
			existing[l] = findSessionClip(output, section, source);
		}
		if (existing[l] != nullptr && existing[l]->containsAnyNotes()) {
			needsConfirmation = true;
		}
	}

	if (needsConfirmation && !overwriteConfirmed) {
		pending = roll;
		pendingIsPrevious = isPrevious;
		return Result::NEEDS_CONFIRMATION;
	}

	// --- Write the clips --------------------------------------------------------------------------------------------
	if (toTracks && currentSong->fugueSourceOutput != source->output) {
		currentSong->fugueSourceOutput = source->output;
		for (Output*& output : currentSong->fugueLayerOutputs) {
			output = nullptr;
		}
	}

	Result result = Result::DONE;
	// Where a new clip is put in the song's clip list (this is what row view shows): below the one before it
	InstrumentClip* insertBelow = source;

	for (int32_t l = 0; l < kNumLayers; l++) {
		if (!roll.layers[l].on) {
			continue;
		}
		InstrumentClip* target = existing[l];
		bool targetIsNew = false;

		if (target == nullptr) {
			target = createLayerClip(source, source->section + (toTracks ? 0 : (l + 1)), insertBelow);
			if (target == nullptr) {
				result = Result::FAILED;
				break;
			}
			targetIsNew = true;

			// The layer's track exists already: move the new clip onto it
			if (layerOutput[l] != nullptr) {
				char modelStackMemory[MODEL_STACK_MAX_SIZE];
				ModelStackWithTimelineCounter* modelStack =
				    setupModelStackWithSong(modelStackMemory, currentSong)->addTimelineCounter(target);
				Error error = target->changeInstrument(modelStack, static_cast<Instrument*>(layerOutput[l]), nullptr,
				                                       InstrumentRemoval::NONE, source);
				if (error != Error::NONE) {
					discardLayerClip(target);
					display->displayError(error);
					result = Result::FAILED;
					break;
				}
			}
			// Or it is the first clip of a new track
			else if (toTracks) {
				Output* newOutput = createLayerInstrument(source, target);
				if (newOutput == nullptr) {
					discardLayerClip(target);
					result = Result::FAILED;
					break;
				}
				layerOutput[l] = newOutput;
				currentSong->fugueLayerOutputs[l] = newOutput;
			}
		}
		insertBelow = target;

		// workNotes was last filled by the checks above, for some other layer
		FugueError error;
		int32_t numNotes = makeNotes(roll.layers[l], &error);
		if (error != FugueError::NONE
		    || !writeLayer(source, target, targetIsNew, workNotes, numNotes, sourceNotes, roll.layers[l].role)) {
			result = Result::FAILED;
			break;
		}

		// A new layer on a track of its own joins the pattern at once, in time with it, if the pattern is playing
		// (or will play, if the Deluge is stopped). Later rolls leave it to the user whether a layer plays.
		if (targetIsNew && toTracks && source->activeIfNoSolo && !target->activeIfNoSolo) {
			session.toggleClipStatus(target, nullptr, true, kInternalButtonPressLatency);
		}
	}

	// Like cloning a clip in song view, this can't be undone, and older undo steps may no longer fit
	actionLogger.deleteAllLogs();

	if (result == Result::DONE) {
		if (isPrevious) {
			std::swap(current, before);
		}
		else {
			before = current;
			current = roll;
		}
		showRoll(roll);
	}
	return result;
}

} // namespace deluge::fugue
