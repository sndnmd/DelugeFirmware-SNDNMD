/*
 * Copyright © 2016-2023 Synthstrom Audible Limited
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
#include "gui/ui/keyboard/keyboard_screen.h"
#include "definitions_cxx.hpp"
#include "extern.h"
#include "gui/menu_item/multi_range.h"
#include "gui/ui/audio_recorder.h"
#include "gui/ui/sound_editor.h"
#include "gui/ui_timer_manager.h"
#include "gui/views/arranger_view.h"
#include "gui/views/automation_view.h"
#include "gui/views/instrument_clip_view.h"
#include "gui/views/session_view.h"
#include "gui/views/view.h"
#include "hid/buttons.h"
#include "hid/display/oled.h"
#include "hid/led/indicator_leds.h"
#include "hid/led/pad_leds.h"
#include "model/action/action_logger.h"
#include "model/clip/instrument_clip.h"
#include "model/instrument/kit.h"
#include "model/instrument/melodic_instrument.h"
#include "model/note/note_row.h"
#include "model/settings/runtime_feature_settings.h"
#include "model/song/song.h"
#include "playback/mode/playback_mode.h"
#include "playback/playback_handler.h"
#include "processing/engines/audio_engine.h"
#include "processing/sound/sound_instrument.h"
#include <algorithm>
#include <cstring>

#include "gui/ui/keyboard/layout.h"
#include "gui/ui/keyboard/layout/chord_keyboard.h"
#include "gui/ui/keyboard/layout/chord_library.h"
#include "gui/ui/keyboard/layout/column_control_state.h"
#include "gui/ui/keyboard/layout/in_key.h"
#include "gui/ui/keyboard/layout/isomorphic.h"
#include "gui/ui/keyboard/layout/norns.h"
#include "gui/ui/keyboard/layout/piano.h"
#include "gui/ui/keyboard/layout/velocity_drums.h"

PLACE_SDRAM_BSS deluge::gui::ui::keyboard::KeyboardScreen keyboardScreen{};

namespace deluge::gui::ui::keyboard {

PLACE_SDRAM_DATA layout::KeyboardLayoutIsomorphic keyboard_layout_isomorphic{};
PLACE_SDRAM_DATA layout::KeyboardLayoutVelocityDrums keyboard_layout_velocity_drums{};
PLACE_SDRAM_DATA layout::KeyboardLayoutInKey keyboard_layout_in_key{};
PLACE_SDRAM_DATA layout::KeyboardLayoutPiano keyboard_layout_piano{};
PLACE_SDRAM_DATA layout::KeyboardLayoutChord keyboard_layout_chord{};
PLACE_SDRAM_DATA layout::KeyboardLayoutChordLibrary keyboard_layout_chord_library{};
PLACE_SDRAM_DATA layout::KeyboardLayoutNorns keyboard_layout_norns{};
PLACE_SDRAM_DATA std::array<KeyboardLayout*, KeyboardLayoutType::KeyboardLayoutTypeMaxElement> layout_list = {nullptr};

KeyboardScreen::KeyboardScreen() {
	layout_list[KeyboardLayoutType::KeyboardLayoutTypeIsomorphic] = &keyboard_layout_isomorphic;
	layout_list[KeyboardLayoutType::KeyboardLayoutTypeInKey] = &keyboard_layout_in_key;
	layout_list[KeyboardLayoutType::KeyboardLayoutTypePiano] = &keyboard_layout_piano;
	layout_list[KeyboardLayoutType::KeyboardLayoutTypeChord] = &keyboard_layout_chord;
	layout_list[KeyboardLayoutType::KeyboardLayoutTypeChordLibrary] = &keyboard_layout_chord_library;
	layout_list[KeyboardLayoutType::KeyboardLayoutTypeDrums] = &keyboard_layout_velocity_drums;
	layout_list[KeyboardLayoutType::KeyboardLayoutTypeNorns] = &keyboard_layout_norns;

	memset(&pressedPads, 0, sizeof(pressedPads));
	currentNotesState = {0};
	lastNotesState = {0};
}

static const uint32_t padActionUIModes[] = {UI_MODE_AUDITIONING, UI_MODE_RECORD_COUNT_IN,
                                            0}; // Careful - this is referenced in two places // I'm always careful ;)

void KeyboardScreen::killColumnSwitchKey(int32_t column) {
	if (column != kDisplayWidth && column != kDisplayWidth + 1) {
		return;
	}
	for (auto& pressedPad : pressedPads) {
		// kill the pad so it doesn't get used on release or hold
		if (pressedPad.x == column && pressedPad.y == 7) {
			pressedPad.dead = true;
			return;
		}
	}
}
ActionResult KeyboardScreen::padAction(int32_t x, int32_t y, int32_t velocity) {
	if (sdRoutineLock && !allowSomeUserActionsEvenWhenInCardRoutine) {
		return ActionResult::REMIND_ME_OUTSIDE_CARD_ROUTINE; // Allow some of the time when in card routine.
	}

	// Handle overruling shortcut presses
	ActionResult soundEditorResult = soundEditor.potentialShortcutPadAction(x, y, velocity);
	if (soundEditorResult != ActionResult::NOT_DEALT_WITH) {
		return soundEditorResult;
	}

	int32_t markDead = -1;

	// Pad pressed down, add to list if not full
	if (velocity != 0) {
		// TODO: Logic should be inverted as part of a bigger rewrite
		if (currentUIMode == UI_MODE_IMPLODE_ANIMATION || currentUIMode == UI_MODE_ANIMATION_FADE
		    || currentUIMode == UI_MODE_INSTRUMENT_CLIP_COLLAPSING) {
			return ActionResult::DEALT_WITH;
		}

		int32_t freeSlotIdx = -1;
		for (int32_t idx = 0; idx < kMaxNumKeyboardPadPresses; ++idx) {
			// Free slot found
			if (!pressedPads[idx].active) {
				freeSlotIdx = idx;
				continue;
			}

			// Pad was already active
			if (pressedPads[idx].active && pressedPads[idx].x == x && pressedPads[idx].y == y) {
				freeSlotIdx = -1; // If a free slot was found previously, reset it so we don't write a second entry
				if ((AudioEngine::audioSampleTimer - pressedPads[idx].timeLastPadPress) > FlashStorage::holdTime) {
					pressedPads[idx].padPressHeld = true;
				}
				break;
			}
		}

		// Store active press in the free slot
		if (freeSlotIdx != -1) {
			pressedPads[freeSlotIdx].x = x;
			pressedPads[freeSlotIdx].y = y;
			pressedPads[freeSlotIdx].active = true;
			pressedPads[freeSlotIdx].dead = false;
			pressedPads[freeSlotIdx].padPressHeld = false;
			pressedPads[freeSlotIdx].timeLastPadPress = AudioEngine::audioSampleTimer;
		}
	}

	// Pad released, remove from list
	else {
		for (int32_t idx = 0; idx < kMaxNumKeyboardPadPresses; ++idx) {
			// Pad was already active
			if (pressedPads[idx].active && pressedPads[idx].x == x && pressedPads[idx].y == y) {
				pressedPads[idx].active = false;
				pressedPads[idx].padPressHeld = false;
				markDead = idx;
				break;
			}
		}
	}

	evaluateActiveNotes();

	if (markDead != -1) {
		pressedPads[markDead].dead = true;
	}

	// Handle setting root note
	if (currentUIMode == UI_MODE_SCALE_MODE_BUTTON_PRESSED) {
		if (sdRoutineLock) {
			return ActionResult::REMIND_ME_OUTSIDE_CARD_ROUTINE;
		}

		// We probably couldn't have got this far if it was a Kit, but let's just check
		if (getCurrentOutputType() != OutputType::KIT && lastNotesState.count == 0 && currentNotesState.count == 1) {
			toggleScaleModeOnButtonRelease = false;
			if (getCurrentInstrumentClip()->inScaleMode) {
				instrumentClipView.setupChangingOfRootNote(currentNotesState.notes[0].note);
				requestRendering();
				currentSong->displayCurrentRootNoteAndScaleName();
			}
			else {
				enterScaleMode(currentNotesState.notes[0].note);
			}
		}
	}
	else {
		updateActiveNotes();
	}

	// The main pad grid only changes when the set of active notes changes, but rendering it re-transmits the whole
	// grid over UART. During rapid pressing that competes with reading incoming pad events; the reporter of #3168
	// specifically saw redundant redraws (e.g. a second finger on an already-lit note, or lifting one of two
	// fingers on the same note - both leave the highlight unchanged). Skip the main render for those no-op events,
	// but always refresh the sidebar since column-control pads can change it. uiNeedsRendering OR-accumulates, so
	// this can never suppress a render another code path already requested.
	uint32_t mainRowsToRender = (currentNotesState.states != lastNotesState.states) ? 0xFFFFFFFF : 0;
	uiNeedsRendering(this, mainRowsToRender, 0xFFFFFFFF);
	return ActionResult::DEALT_WITH;
}

void KeyboardScreen::evaluateActiveNotes() {
	lastNotesState = currentNotesState;
	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->evaluatePads(pressedPads);
	currentNotesState = layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->getNotesState();
}

void KeyboardScreen::updateActiveNotes() {
	Instrument* activeInstrument = getCurrentInstrument();
	char modelStackMemory[MODEL_STACK_MAX_SIZE];
	ModelStack* modelStack = setupModelStackWithSong(modelStackMemory, currentSong);
	bool clipIsActiveOnInstrument = makeCurrentClipActiveOnInstrumentIfPossible(modelStack);

	// Map from the current index of a note to its index in the previous note state.
	//
	// -1 if the note was not present in the previous
	std::array<size_t, kMaxNumActiveNotes> currentToLastIdx;
	{
		size_t currentIdx;
		for (currentIdx = 0; currentIdx < currentNotesState.count; ++currentIdx) {
			auto& currentNote = currentNotesState.notes[currentIdx];
			size_t lastIdx;

			// Minor optimization: if we know the note can't be enabled, immediately write -1 and go next
			if (!lastNotesState.noteEnabled(currentNote.note)) {
				currentToLastIdx[currentIdx] = -1;
				continue;
			}

			static_assert(kMaxNumActiveNotes < 12, "N2 loop below, performance will suffer");
			for (lastIdx = 0; lastIdx < lastNotesState.count; ++lastIdx) {
				auto& lastNote = lastNotesState.notes[lastIdx];

				if (lastNote.note == currentNote.note) {
					currentToLastIdx[currentIdx] = lastIdx;
					break;
				}
			}

			if (lastIdx == lastNotesState.count) {
				// Failed to find in previous notes
				currentToLastIdx[currentIdx] = -1;
			}
		}

		for (; currentIdx < currentToLastIdx.size(); ++currentIdx) {
			currentToLastIdx[currentIdx] = -1;
		}
	}

	// Send note-offs for things we're going to retrigger
	for (auto idx = 0; idx < currentNotesState.count; ++idx) {
		if (currentToLastIdx[idx] < 0) {
			// Note was not on in the last pass, can not require retriggering.
			continue;
		}
		auto& currentNote = currentNotesState.notes[idx];
		auto& oldNote = lastNotesState.notes[currentToLastIdx[idx]];
		if (oldNote.activationCount < currentNote.activationCount) {
			// Retrigger required. A note still waiting in the strum queue has not started, and one that a "short"
			// strum hold has ended already is no longer sounding: nothing to stop in either case.
			if (strumEndedEarly[currentNote.note]) {
				strumEndedEarly[currentNote.note] = false;
			}
			else if (!strumIsPending(currentNote.note)) {
				strumCancelOff(activeInstrument, currentNote.note);
				noteOff(*modelStack, *activeInstrument, clipIsActiveOnInstrument, currentNote.note);
			}
		}
	}

	// Strum: if a strum column has a speed set and more than one note starts in this pass (a chord), the first
	// note starts now and each further one a gap later, in pitch order. strumDelay holds the delay per note
	// in audio samples; 0 means "now". strumVelocity holds the velocity per note after the strum's velocity ramp.
	// strumFixedLength and strumRingOn are the two sides of the strum's hold setting: notes of a strummed chord end
	// by themselves that long after their start, or ring on that long after the chord is let go. 0 means "no".
	std::array<uint32_t, kMaxNumActiveNotes> strumDelay{};
	std::array<uint8_t, kMaxNumActiveNotes> strumVelocity{};
	std::array<bool, kMaxNumActiveNotes> inStrum{};
	uint32_t strumFixedLength = 0;
	uint32_t strumRingOn = 0;
	if (activeInstrument->type != OutputType::KIT) {
		controls::StrumSettings& strum = getCurrentInstrumentClip()->keyboardState.columnControl.strum;
		uint32_t gapSamples = strum.getGapSamples();
		if (gapSamples != 0) {
			strumFixedLength = strum.getFixedLengthSamples();
			strumRingOn = strum.getRingOnSamples();
			std::array<uint8_t, kMaxNumActiveNotes> starting{};
			uint8_t numStarting = 0;
			for (uint8_t idx = 0; idx < currentNotesState.count; ++idx) {
				bool isNew = (currentToLastIdx[idx] == static_cast<size_t>(-1));
				if (isNew
				    || lastNotesState.notes[currentToLastIdx[idx]].activationCount
				           < currentNotesState.notes[idx].activationCount) {
					starting[numStarting++] = idx;
				}
			}
			if (numStarting > 1) {
				std::sort(starting.begin(), starting.begin() + numStarting, [this](uint8_t a, uint8_t b) {
					return currentNotesState.notes[a].note < currentNotesState.notes[b].note;
				});
				bool downwards = strum.takeNextDirectionIsDown();
				for (uint8_t position = 0; position < numStarting; ++position) {
					uint8_t idx = starting[downwards ? (numStarting - 1 - position) : position];
					inStrum[idx] = true;
					strumDelay[idx] = strum.getNoteDelay(gapSamples, position, numStarting);
					strumVelocity[idx] =
					    strum.getRampedVelocity(currentNotesState.notes[idx].velocity, position, numStarting);
				}
			}
		}
	}

	// Handle added notes
	for (uint8_t idx = 0; idx < currentNotesState.count; ++idx) {
		auto& newNoteState = currentNotesState.notes[idx];
		auto newNote = newNoteState.note;

		if (currentToLastIdx[idx] == -1) {
			// This is a completely new note, handle stuff that we don't want to do for retriggers
			//
			// Flash Song button if another clip with the same instrument is currently playing
			if (!clipIsActiveOnInstrument && currentNotesState.count > 0) {
				indicator_leds::indicateAlertOnLed(IndicatorLED::SESSION_VIEW);
			}

			// If note range menu is open and row is
			if (currentNotesState.count == 1 && !currentNotesState.notes[idx].generatedNote
			    && activeInstrument->type == OutputType::SYNTH) {
				if (getCurrentUI() == &soundEditor && soundEditor.getCurrentMenuItem() == &menu_item::multiRangeMenu) {
					menu_item::multiRangeMenu.noteOnToChangeRange(newNote
					                                              + ((SoundInstrument*)activeInstrument)->transpose);
				}
			}
		}
		else {
			NoteState& oldNote = lastNotesState.notes[currentToLastIdx[idx]];
			if (oldNote.activationCount >= newNoteState.activationCount) {
				continue;
			}
		}

		// Ensure the note the user is trying to sound isn't already sounding
		NoteRow* noteRow = ((InstrumentClip*)activeInstrument->getActiveClip())->getNoteRowForYNote(newNote);
		if (noteRow) {
			if (noteRow->sequenced) {
				continue;
			}
		}

		// Actually sounding the note
		bool strumDelayed = (strumDelay[idx] != 0);
		// Part of a strummed chord: the strum's velocity ramp applies, also to the note that starts right now
		uint8_t noteVelocity = (strumVelocity[idx] != 0) ? strumVelocity[idx] : currentNotesState.notes[idx].velocity;
		strumRemove(newNote); // in case it was still waiting from an earlier chord
		// Still ringing on from an earlier chord: it starts afresh
		if (strumCancelOff(activeInstrument, newNote)) {
			noteOff(*modelStack, *activeInstrument, clipIsActiveOnInstrument, newNote);
		}
		strumPart[newNote] = inStrum[idx];
		strumEndedEarly[newNote] = false;
		if (strumDelayed) {
			// Sounded and recorded later, by strumTimerCallback()
			strumEnqueue(newNoteState, strumVelocity[idx], AudioEngine::audioSampleTimer + strumDelay[idx]);
		}
		else if (activeInstrument->type == OutputType::KIT) {
			unscrolledPadAudition(currentNotesState.notes[idx].velocity, newNote, false);
		}
		else {
			((MelodicInstrument*)activeInstrument)
			    ->beginAuditioningForNote(modelStack, newNote, noteVelocity, currentNotesState.notes[idx].mpeValues);
			// A "short" strum hold ends the note by itself
			if (inStrum[idx] && strumFixedLength != 0) {
				strumScheduleOff(activeInstrument, newNote, AudioEngine::audioSampleTimer + strumFixedLength);
			}
		}

		// Post sound logic for non-retrigger events
		if (currentToLastIdx[idx] == -1) {
			if (!currentNotesState.notes[idx].generatedNote) {
				drawNoteCode(newNote);
			}
			enterUIMode(UI_MODE_AUDITIONING);

			// Begin resampling - yup this is even allowed if we're in the card routine!
			if (Buttons::isButtonPressed(deluge::hid::button::RECORD)
			    && audioRecorder.recordingSource == AudioInputChannel::NONE) {
				audioRecorder.beginOutputRecording();
				Buttons::recordButtonPressUsedUp = true;
			}
		}

		// Recording. A strum-delayed note is recorded when it actually starts, see strumTimerCallback()
		if (!strumDelayed) {
			recordNoteOn(modelStack, activeInstrument, clipIsActiveOnInstrument, newNote, noteVelocity);
		}
	}

	// Handle removed notes
	//
	// With a strum hold above 0, the notes of a strummed chord ring on after it is let go, those still waiting for
	// their turn in the strum still come, and all of them end together: the hold time after the last one has started.
	uint32_t strumOffTime = 0;
	if (strumRingOn != 0) {
		int32_t lastStart = 0; // counted from now
		for (uint8_t idx = 0; idx < lastNotesState.count; ++idx) {
			uint8_t oldNote = lastNotesState.notes[idx].note;
			StrumQueueEntry* pending = currentNotesState.noteEnabled(oldNote) ? nullptr : strumFindPending(oldNote);
			if (pending != nullptr) {
				lastStart = std::max(lastStart, static_cast<int32_t>(pending->dueTime - AudioEngine::audioSampleTimer));
			}
		}
		strumOffTime = AudioEngine::audioSampleTimer + lastStart + strumRingOn;
	}

	for (uint8_t idx = 0; idx < lastNotesState.count; ++idx) {
		uint8_t oldNote = lastNotesState.notes[idx].note;
		if (currentNotesState.noteEnabled(oldNote)) {
			continue;
		} // Note is still enabled

		bool wasStrummed = strumPart[oldNote];
		strumPart[oldNote] = false;

		// A "short" strum hold has ended it already
		if (strumEndedEarly[oldNote]) {
			strumEndedEarly[oldNote] = false;
			continue;
		}

		// Strum hold: it rings on, or still comes if its turn in the strum is yet to come
		if (wasStrummed && strumRingOn != 0) {
			StrumQueueEntry* pending = strumFindPending(oldNote);
			if (pending != nullptr) {
				pending->released = true;
				pending->offTime = strumOffTime;
			}
			else {
				strumScheduleOff(activeInstrument, oldNote, strumOffTime);
			}
			continue;
		}

		// Let go before its turn in the strum came: it never started, so there is nothing to stop
		if (strumRemove(oldNote)) {
			continue;
		}

		strumCancelOff(activeInstrument, oldNote); // in case a "short" strum hold was about to end it
		noteOff(*modelStack, *activeInstrument, clipIsActiveOnInstrument, oldNote);
	}

	strumArmTimer();

	if (lastNotesState.count != 0 && currentNotesState.count == 0) {
		exitUIMode(UI_MODE_AUDITIONING);

		if (display->haveOLED()) {
			deluge::hid::display::OLED::removePopup();
		}
		else {
			redrawNumericDisplay();
		}
	}
}

/// Records a note-on from the keyboard into the current clip, if recording is on.
void KeyboardScreen::recordNoteOn(ModelStack* modelStack, Instrument* activeInstrument, bool clipIsActiveOnInstrument,
                                  int32_t note, int32_t velocity) {
	// Recording - this only works *if* the Clip that we're viewing right now is the Instrument's activeClip
	if (activeInstrument->type != OutputType::KIT && clipIsActiveOnInstrument && playbackHandler.shouldRecordNotesNow()
	    && currentSong->isClipActive(getCurrentClip()) && getCurrentClip()->armedForRecording) {
		ModelStackWithTimelineCounter* modelStackWithTimelineCounter = modelStack->addTimelineCounter(getCurrentClip());

		// If count-in is on, we only got here if it's very nearly finished, so pre-empt that note.
		// This is basic. For MIDI input, we do this in a couple more cases - see noteMessageReceived()
		// in MelodicInstrument and Kit
		if (isUIModeActive(UI_MODE_RECORD_COUNT_IN)) { // It definitely will be auditioning if we're here
			ModelStackWithNoteRow* modelStackWithNoteRow = modelStackWithTimelineCounter->addNoteRow(0, NULL);
			static_cast<MelodicInstrument*>(activeInstrument)->earlyNotes[note] = {
			    .velocity = static_cast<uint8_t>(velocity),
			    .still_active = getCurrentInstrumentClip()->allowNoteTails(modelStackWithNoteRow),
			};
		}

		else {
			Action* action = actionLogger.getNewAction(ActionType::RECORD, ActionAddition::ALLOWED);

			bool scaleAltered = false;

			ModelStackWithNoteRow* modelStackWithNoteRow = getCurrentInstrumentClip()->getOrCreateNoteRowForYNote(
			    note, modelStackWithTimelineCounter, action, &scaleAltered);
			NoteRow* thisNoteRow = modelStackWithNoteRow->getNoteRowAllowNull();
			if (thisNoteRow) {
				getCurrentInstrumentClip()->recordNoteOn(modelStackWithNoteRow, velocity);

				// If this caused the scale to change, update scroll
				if (action && scaleAltered) {
					action->updateYScrollClipViewAfter();
				}
			}
		}
	}
}

KeyboardScreen::StrumQueueEntry* KeyboardScreen::strumFindPending(uint8_t note) {
	for (uint8_t i = 0; i < strumQueueCount; ++i) {
		if (strumQueue[i].note == note) {
			return &strumQueue[i];
		}
	}
	return nullptr;
}

/// Takes a note out of the strum queue. Returns whether it was in there.
bool KeyboardScreen::strumRemove(uint8_t note) {
	for (uint8_t i = 0; i < strumQueueCount; ++i) {
		if (strumQueue[i].note == note) {
			for (uint8_t j = i + 1; j < strumQueueCount; ++j) {
				strumQueue[j - 1] = strumQueue[j];
			}
			strumQueueCount--;
			return true;
		}
	}
	return false;
}

void KeyboardScreen::strumEnqueue(const NoteState& noteState, uint8_t velocity, uint32_t dueTime) {
	if (strumQueueCount >= strumQueue.size()) {
		return; // can't happen: the queue is as big as the list of active notes
	}
	StrumQueueEntry& entry = strumQueue[strumQueueCount++];
	entry.note = noteState.note;
	entry.velocity = velocity;
	memcpy(entry.mpeValues, noteState.mpeValues, sizeof(entry.mpeValues));
	entry.dueTime = dueTime;
	entry.released = false;
	entry.offTime = 0;
}

/// Puts off the end of a sounding note until dueTime. A note that is waiting for its end already just gets the new
/// time.
void KeyboardScreen::strumScheduleOff(Output* output, uint8_t note, uint32_t dueTime) {
	for (uint8_t i = 0; i < strumOffCount; ++i) {
		if (strumOffQueue[i].note == note && strumOffQueue[i].output == output) {
			strumOffQueue[i].dueTime = dueTime;
			return;
		}
	}
	if (strumOffCount >= strumOffQueue.size()) {
		// No room left: the note that has been waiting longest ends right now
		StrumOffEntry oldest = strumOffQueue[0];
		strumCancelOff(oldest.output, oldest.note);
		strumDoOff(oldest);
	}
	strumOffQueue[strumOffCount++] = {output, dueTime, note};
}

/// Takes a note out of the list of put-off ends, without ending it. Returns whether it was in there.
bool KeyboardScreen::strumCancelOff(Output* output, uint8_t note) {
	for (uint8_t i = 0; i < strumOffCount; ++i) {
		if (strumOffQueue[i].note == note && strumOffQueue[i].output == output) {
			for (uint8_t j = i + 1; j < strumOffCount; ++j) {
				strumOffQueue[j - 1] = strumOffQueue[j];
			}
			strumOffCount--;
			return true;
		}
	}
	return false;
}

/// Ends a note whose end was put off. By now the user may be anywhere: on another clip, in another view, or the
/// instrument may be gone - so nothing is taken for granted here.
void KeyboardScreen::strumDoOff(const StrumOffEntry& entry) {
	// Is what the note was played on still in the song? If not, its notes went with it.
	Output* output = (currentSong != nullptr) ? currentSong->firstOutput : nullptr;
	while (output != nullptr && output != entry.output) {
		output = output->next;
	}
	if (output == nullptr
	    || (output->type != OutputType::SYNTH && output->type != OutputType::MIDI_OUT
	        && output->type != OutputType::CV)) {
		return;
	}
	auto* instrument = static_cast<MelodicInstrument*>(output);
	if (!instrument->isNoteAuditioning(entry.note)) {
		return; // Something else has ended it already
	}

	char modelStackMemory[MODEL_STACK_MAX_SIZE];
	ModelStack* modelStack = setupModelStackWithSong(modelStackMemory, currentSong);

	// Still on the keyboard it was played on: end it the way a released pad does, which also records the note's end
	if (getRootUI() == this && getCurrentInstrument() == instrument) {
		bool clipIsActiveOnInstrument = makeCurrentClipActiveOnInstrumentIfPossible(modelStack);
		noteOff(*modelStack, *instrument, clipIsActiveOnInstrument, entry.note);
		if (currentNotesState.noteEnabled(entry.note)) {
			strumEndedEarly[entry.note] = true; // Its pad is still down: nothing left to stop when that is let go
		}
		return;
	}

	// Elsewhere by now. Same check as noteOff() makes: leave the note alone if the sequence is playing it.
	auto* activeClip = static_cast<InstrumentClip*>(instrument->getActiveClip());
	if (activeClip != nullptr) {
		NoteRow* noteRow = activeClip->getNoteRowForYNote(entry.note);
		if (noteRow != nullptr && noteRow->sequenced) {
			return;
		}
	}
	instrument->endAuditioningForNote(modelStack, entry.note);
}

/// (Re)starts the timer for the queued note that is due first
void KeyboardScreen::strumArmTimer() {
	if (strumQueueCount == 0 && strumOffCount == 0) {
		if (uiTimerManager.isTimerSet(TimerName::KEYBOARD_STRUM)) {
			uiTimerManager.unsetTimer(TimerName::KEYBOARD_STRUM);
		}
		return;
	}
	int32_t soonest = 2147483647;
	for (uint8_t i = 0; i < strumQueueCount; ++i) {
		int32_t timeTil = static_cast<int32_t>(strumQueue[i].dueTime - AudioEngine::audioSampleTimer);
		soonest = std::min(soonest, timeTil);
	}
	for (uint8_t i = 0; i < strumOffCount; ++i) {
		int32_t timeTil = static_cast<int32_t>(strumOffQueue[i].dueTime - AudioEngine::audioSampleTimer);
		soonest = std::min(soonest, timeTil);
	}
	uiTimerManager.setTimerSamples(TimerName::KEYBOARD_STRUM, std::max<int32_t>(soonest, 1));
}

void KeyboardScreen::strumTimerCallback() {
	if (strumQueueCount == 0 && strumOffCount == 0) {
		return;
	}

	// Starting or ending a note may record it into the clip - not while the SD card routine is running. Try again
	// shortly.
	if (sdRoutineLock) {
		uiTimerManager.setTimer(TimerName::KEYBOARD_STRUM, 1);
		return;
	}

	// Notes still waiting for their turn only come if the keyboard they were played on is still there
	if (getRootUI() != this || getCurrentOutputType() == OutputType::KIT) {
		strumQueueCount = 0;
	}
	else if (strumQueueCount != 0) {
		Instrument* activeInstrument = getCurrentInstrument();
		char modelStackMemory[MODEL_STACK_MAX_SIZE];
		ModelStack* modelStack = setupModelStackWithSong(modelStackMemory, currentSong);
		bool clipIsActiveOnInstrument = makeCurrentClipActiveOnInstrumentIfPossible(modelStack);
		uint32_t fixedLength = getCurrentInstrumentClip()->keyboardState.columnControl.strum.getFixedLengthSamples();

		uint8_t i = 0;
		while (i < strumQueueCount) {
			if (static_cast<int32_t>(strumQueue[i].dueTime - AudioEngine::audioSampleTimer) > 0) {
				++i; // not yet
				continue;
			}

			StrumQueueEntry entry = strumQueue[i];
			strumRemove(entry.note); // the next entry moves to position i

			// Only if the chord is still held, or a strum hold lets it play on after it was let go. (Without a
			// hold, a released note is taken out of the queue right away.)
			bool held = currentNotesState.noteEnabled(entry.note);
			if (!held && !entry.released) {
				continue;
			}

			// Ensure the note isn't already sounding from the sequence
			auto* activeClip = static_cast<InstrumentClip*>(activeInstrument->getActiveClip());
			if (activeClip == nullptr) {
				continue;
			}
			NoteRow* noteRow = activeClip->getNoteRowForYNote(entry.note);
			if (noteRow && noteRow->sequenced) {
				continue;
			}

			((MelodicInstrument*)activeInstrument)
			    ->beginAuditioningForNote(modelStack, entry.note, entry.velocity, entry.mpeValues);
			recordNoteOn(modelStack, activeInstrument, clipIsActiveOnInstrument, entry.note, entry.velocity);

			// Strum hold: the note ends with the rest of its chord, or by itself after its fixed length
			if (!held) {
				strumScheduleOff(activeInstrument, entry.note, entry.offTime);
			}
			else if (fixedLength != 0) {
				strumScheduleOff(activeInstrument, entry.note, AudioEngine::audioSampleTimer + fixedLength);
			}
		}
	}

	// Notes whose end was put off and is due now. These are dealt with wherever the user has got to.
	uint8_t i = 0;
	while (i < strumOffCount) {
		if (static_cast<int32_t>(strumOffQueue[i].dueTime - AudioEngine::audioSampleTimer) > 0) {
			++i; // not yet
			continue;
		}
		StrumOffEntry entry = strumOffQueue[i];
		strumCancelOff(entry.output, entry.note); // the next entry moves to position i
		strumDoOff(entry);
	}

	strumArmTimer();
}

void KeyboardScreen::noteOff(ModelStack& modelStack, Instrument& activeInstrument, bool clipIsActiveOnInstrument,
                             int32_t note) {
	NoteRow* noteRow = (static_cast<InstrumentClip*>(activeInstrument.getActiveClip()))->getNoteRowForYNote(note);
	if (noteRow) {
		if (noteRow->sequenced) {
			return; // Note was activated by sequence
		}
	}

	if (activeInstrument.type == OutputType::KIT) {
		unscrolledPadAudition(0, note, false);
	}
	else {
		(static_cast<MelodicInstrument*>(&activeInstrument))->endAuditioningForNote(&modelStack, note);
	}

	// Recording - this only works *if* the Clip that we're viewing right now is the Instrument's activeClip
	if (activeInstrument.type != OutputType::KIT && clipIsActiveOnInstrument && playbackHandler.shouldRecordNotesNow()
	    && currentSong->isClipActive(getCurrentClip())) {
		ModelStackWithTimelineCounter* modelStackWithTimelineCounter = modelStack.addTimelineCounter(getCurrentClip());
		ModelStackWithNoteRow* modelStackWithNoteRow =
		    getCurrentInstrumentClip()->getNoteRowForYNote(note, modelStackWithTimelineCounter);
		if (modelStackWithNoteRow->getNoteRowAllowNull()) {
			getCurrentInstrumentClip()->recordNoteOff(modelStackWithNoteRow);
		}
	}
}

ActionResult KeyboardScreen::buttonAction(deluge::hid::Button b, bool on, bool inCardRoutine) {
	using namespace deluge::hid::button;

	if (inCardRoutine) {
		return ActionResult::REMIND_ME_OUTSIDE_CARD_ROUTINE;
	}

	// Scale mode button
	if (b == SCALE_MODE) {
		if ((getCurrentOutputType() == OutputType::KIT)) {
			// Kits can't do scales!
			display->displayPopup(deluge::l10n::get(deluge::l10n::String::STRING_FOR_KEYBOARD_VIEW_CANT_ENTER_SCALE));
			return ActionResult::DEALT_WITH;
		}

		actionLogger.deleteAllLogs(); // Can't undo past this!

		bool inScaleMode = getCurrentInstrumentClip()->inScaleMode;

		if (on) {
			if (currentUIMode == UI_MODE_NONE || currentUIMode == UI_MODE_SCALE_MODE_BUTTON_PRESSED) {

				// If user holding shift and we're already in scale mode, cycle through available scales
				if (Buttons::isShiftButtonPressed() && inScaleMode) {
					cycleThroughScales();
					requestRendering();
				}

				// Or, no shift button - normal behaviour
				else {
					currentUIMode = UI_MODE_SCALE_MODE_BUTTON_PRESSED;
					toggleScaleModeOnButtonRelease = true;
					scaleButtonPressTime = AudioEngine::audioSampleTimer;
					// if you're already in scale mode, display the current scale
					if (inScaleMode) {
						currentSong->displayCurrentRootNoteAndScaleName();
					}
					// if (!getCurrentInstrumentClip()->inScaleMode) {
					// 	calculateDefaultRootNote(); // Calculate it now so we can show the user even before they've
					// released the button 	flashDefaultRootNoteOn = false; 	flashDefaultRootNote();
					// }
				}
			}

			// If user is auditioning just one note, we can go directly into Scale Mode and set that root note
			else if (currentUIMode == UI_MODE_AUDITIONING && currentNotesState.count == 1 && !inScaleMode) {
				exitAuditionMode();
				enterScaleMode(currentNotesState.notes[0].note);
			}
		}
		else {
			// Button release
			if (currentUIMode == UI_MODE_SCALE_MODE_BUTTON_PRESSED) {
				currentUIMode = UI_MODE_NONE;
			}

			if (toggleScaleModeOnButtonRelease && isShortPress(scaleButtonPressTime)) {
				toggleScaleModeOnButtonRelease = false;
				if (inScaleMode) {
					display->cancelPopup();
					exitScaleMode();
				}
				else {
					enterScaleMode(currentSong->key.rootNote);
				}
			}
			else if (inScaleMode && display->have7SEG()) {
				displayCurrentScaleName();
			}
		}
	}

	// Keyboard button - exit mode
	else if (b == KEYBOARD) {
		if (on) { // Reset used flag on key up
			keyboardButtonUsed = false;
		}
		// Store active flag
		keyboardButtonActive = on;
		if (currentUIMode == UI_MODE_NONE && !keyboardButtonActive
		    && !keyboardButtonUsed) { // Leave if key up and not used

			instrumentClipView.recalculateColours();
			if (getCurrentClip()->onAutomationClipView) {
				changeRootUI(&automationView);
			}
			else {
				changeRootUI(&instrumentClipView);
			}

			keyboardButtonUsed = false;
		}
	}

	// Song view button
	else if (b == SESSION_VIEW && on && currentUIMode == UI_MODE_NONE) {
		ClipMinder::transitionToArrangerOrSession();
	}

	// toggle UI to go back to after you exit keyboard mode between automation instrument clip view and regular
	// instrument clip view
	else if (b == CLIP_VIEW) {
		if (on) {
			if (getCurrentClip()->onAutomationClipView) {
				getCurrentClip()->onAutomationClipView = false;
				indicator_leds::setLedState(IndicatorLED::CLIP_VIEW, true);
			}
			else {
				getCurrentClip()->onAutomationClipView = true;
				indicator_leds::blinkLed(IndicatorLED::CLIP_VIEW);
			}
		}
	}

	// Kit button
	else if (b == KIT && currentUIMode == UI_MODE_NONE) {
		if (on) {
			if (instrumentClipView.handleInstrumentChange(OutputType::KIT)) {
				selectLayout(0);
			}
		}
	}

	else if (b == SYNTH && currentUIMode == UI_MODE_NONE) {
		if (on) {
			if (instrumentClipView.handleInstrumentChange(OutputType::SYNTH)) {
				selectLayout(0);
			}
		}
	}

	else if (b == MIDI && currentUIMode == UI_MODE_NONE) {
		if (on) {
			if (changeOutputType(OutputType::MIDI_OUT)) {
				selectLayout(0);
			}
		}
	}

	else if (b == CV && currentUIMode == UI_MODE_NONE) {
		if (on) {
			if (changeOutputType(OutputType::CV)) {
				selectLayout(0);
			}
		}
	}

	else if (b == SELECT_ENC && on && getCurrentInstrumentClip()->inScaleMode
	         && currentUIMode == UI_MODE_SCALE_MODE_BUTTON_PRESSED) {
		toggleScaleModeOnButtonRelease = false;
		cycleThroughScales();
		layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->precalculate();
		requestRendering();
	}

	// A sidebar column may have a use for a press of the vertical encoder while one of its pads is held
	else if (b == Y_ENC && on
	         && layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->handleVerticalEncoderPress()) {
		requestRendering();
	}

	// store if the user is holding the x encoder
	else if (b == X_ENC) {
		xEncoderActive = on;
	}

	// Load / kit button if auditioning
	else if (currentUIMode == UI_MODE_AUDITIONING && ((b == LOAD) || (b == KIT))
	         && (!playbackHandler.isEitherClockActive() || !playbackHandler.ticksLeftInCountIn)) {

		if (on) {
			if (inCardRoutine) {
				return ActionResult::REMIND_ME_OUTSIDE_CARD_ROUTINE;
			}

			InstrumentClip* instrumentClip = getCurrentInstrumentClip();
			Output* output = instrumentClip->output;

			// Auditioning drum
			if (output->type == OutputType::KIT) {
				Kit* kit = (Kit*)output;
				if (kit->selectedDrum) {
					exitAuditionMode();

					char modelStackMemory[MODEL_STACK_MAX_SIZE];

					ModelStackWithTimelineCounter* modelStack =
					    currentSong->setupModelStackWithCurrentClip(modelStackMemory);

					ModelStackWithNoteRow* modelStackWithNoteRow =
					    instrumentClip->getNoteRowForDrum(modelStack, kit->selectedDrum);

					instrumentClipView.enterDrumCreator(modelStackWithNoteRow, false);
				}
			}
		}
	}

	else {
		ActionResult result = InstrumentClipMinder::buttonAction(b, on, inCardRoutine);
		if (result != ActionResult::NOT_DEALT_WITH) {
			return result;
		}

		// This might potentially do something while inCardRoutine but the condition above discards the call anyway
		return view.buttonAction(b, on, inCardRoutine);
	}

	return ActionResult::DEALT_WITH;
}

ActionResult KeyboardScreen::verticalEncoderAction(int32_t offset, bool inCardRoutine) {
	if (inCardRoutine && !allowSomeUserActionsEvenWhenInCardRoutine) {
		return ActionResult::REMIND_ME_OUTSIDE_CARD_ROUTINE; // Allow sometimes.
	}

	if (Buttons::isShiftButtonPressed() && currentUIMode == UI_MODE_NONE) {
		getCurrentInstrumentClip()->colourOffset += offset;
		layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->precalculate();
	}
	else {
		layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->handleVerticalEncoder(offset);
		if (isUIModeWithinRange(padActionUIModes)) {
			evaluateActiveNotes();
			updateActiveNotes();
		}
	}

	requestRendering();
	return ActionResult::DEALT_WITH;
}

ActionResult KeyboardScreen::horizontalEncoderAction(int32_t offset) {

	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->handleHorizontalEncoder(
	    offset, (Buttons::isShiftButtonPressed() && isUIModeWithinRange(padActionUIModes)), pressedPads,
	    xEncoderActive);

	if (isUIModeWithinRange(padActionUIModes)) {
		evaluateActiveNotes();
		updateActiveNotes();
	}

	requestRendering();
	return ActionResult::DEALT_WITH;
}

void KeyboardScreen::selectLayout(int8_t offset) {
	KeyboardLayoutType lastLayout = getCurrentInstrumentClip()->keyboardState.currentLayout;

	int32_t nextLayout = getCurrentInstrumentClip()->keyboardState.currentLayout + offset;

	uint32_t searchCount = 0;
	while (searchCount < KeyboardLayoutType::KeyboardLayoutTypeMaxElement) {
		if (nextLayout < 0) {
			nextLayout = KeyboardLayoutType::KeyboardLayoutTypeMaxElement - 1;
		}
		if (nextLayout >= KeyboardLayoutType::KeyboardLayoutTypeMaxElement) {
			nextLayout = 0;
		}

		if ((runtimeFeatureSettings.get(RuntimeFeatureSettingType::DisplayNornsLayout) == RuntimeFeatureStateToggle::Off
		     && nextLayout == KeyboardLayoutType::KeyboardLayoutTypeNorns)
		    || (runtimeFeatureSettings.get(RuntimeFeatureSettingType::DisplayChordKeyboard)
		            == RuntimeFeatureStateToggle::Off
		        && nextLayout == KeyboardLayoutType::KeyboardLayoutTypeChordLibrary)
		    || (runtimeFeatureSettings.get(RuntimeFeatureSettingType::DisplayChordKeyboard)
		            == RuntimeFeatureStateToggle::Off
		        && nextLayout == KeyboardLayoutType::KeyboardLayoutTypeChord)

		) {
			// Don't check the next conditions, this one is already lost
		}
		else if (getCurrentOutputType() == OutputType::KIT && layout_list[nextLayout]->supportsKit()) {
			break;
		}
		else if (getCurrentOutputType() != OutputType::KIT && layout_list[nextLayout]->supportsInstrument()) {
			break;
		}

		// Use sign of offset as search step so fast spinning still scans one layout at a time.
		nextLayout += (offset >= 0) ? 1 : -1;
		++searchCount;
	}

	if (searchCount >= KeyboardLayoutType::KeyboardLayoutTypeMaxElement) {
		nextLayout = 0;
	}

	getCurrentInstrumentClip()->keyboardState.currentLayout = (KeyboardLayoutType)nextLayout;
	if (getCurrentInstrumentClip()->keyboardState.currentLayout != lastLayout) {
		display->displayPopup(l10n::get(layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->name()));
	}

	// Ensure scale mode is as expected
	if (getCurrentOutputType() != OutputType::KIT) {
		auto requiredScaleMode =
		    layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->requiredScaleMode();
		if (requiredScaleMode == RequiredScaleMode::Enabled && !getCurrentInstrumentClip()->inScaleMode) {
			getCurrentInstrumentClip()->yScroll =
			    instrumentClipView.setupForEnteringScaleMode(currentSong->key.rootNote);
			setLedStates();
		}
		else if (requiredScaleMode == RequiredScaleMode::Disabled) {
			getCurrentInstrumentClip()->yScroll += instrumentClipView.setupForExitingScaleMode();
			exitScaleMode();
			setLedStates();
		}
	}

	// Ensure scroll values are calculated in bounds
	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->handleHorizontalEncoder(0, false, pressedPads,
	                                                                                              xEncoderActive);

	// Precalculate because changing instruments can change pad colours
	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->precalculate();
	requestRendering();
}

void KeyboardScreen::selectEncoderAction(int8_t offset) {
	if (keyboardButtonActive) {
		keyboardButtonUsed = true;
		selectLayout(offset);
	}
	else if (getCurrentOutputType() != OutputType::KIT && currentUIMode == UI_MODE_SCALE_MODE_BUTTON_PRESSED
	         && getCurrentInstrumentClip()->inScaleMode) {

		bool useSharps = FlashStorage::defaultUseSharps;
		toggleScaleModeOnButtonRelease = false;
		int32_t newRootNote = ((currentSong->key.rootNote + kOctaveSize) + offset) % kOctaveSize;
		instrumentClipView.setupChangingOfRootNote(newRootNote);

		char noteName[3] = {0};
		noteName[0] = useSharps ? noteCodeToNoteLetter[newRootNote] : noteCodeToNoteLetterFlats[newRootNote];
		if (display->haveOLED()) {
			if (noteCodeIsSharp[newRootNote]) {
				char accidential = useSharps ? '#' : FLAT_CHAR;
				noteName[1] = accidential;
			}
		}
		display->displayPopup(noteName, 3, false, (noteCodeIsSharp[newRootNote] ? 0 : 255));
		layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->handleHorizontalEncoder(
		    0, false, pressedPads, xEncoderActive);
		layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->precalculate();
		requestRendering();
	}
	else {
		InstrumentClipMinder::selectEncoderAction(offset);
		// Ensure scroll values are calculated in bounds
		layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->handleHorizontalEncoder(
		    0, false, pressedPads, xEncoderActive);
		layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->precalculate();
		requestRendering();
	}
}

void KeyboardScreen::exitAuditionMode() {
	memset(&pressedPads, 0, sizeof(pressedPads));
	evaluateActiveNotes();
	updateActiveNotes();

	exitUIMode(UI_MODE_AUDITIONING);
	if (display->have7SEG()) {
		redrawNumericDisplay();
	}
}

bool KeyboardScreen::opened() {
	focusRegained();
	openedInBackground();
	return true;
}

void KeyboardScreen::focusRegained() {
	keyboardButtonUsed = true; // Ensure we don't leave the mode on button up
	InstrumentClipMinder::focusRegained();
	setLedStates();

	selectLayout(0); // Make sure we get a valid layout from the loaded file
}

void KeyboardScreen::displayOrLanguageChanged() {
	InstrumentClipMinder::displayOrLanguageChanged();
}

void KeyboardScreen::openedInBackground() {
	getCurrentInstrumentClip()->onKeyboardScreen = true;

	// Ensure scroll values are calculated in bounds
	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->handleHorizontalEncoder(0, false, pressedPads,
	                                                                                              xEncoderActive);
	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->precalculate();
	requestRendering(); // This one originally also included sidebar, the other ones didn't
}

void KeyboardScreen::checkNewInstrument(Instrument* newInstrument) {
	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->checkNewInstrument(newInstrument);
}

bool KeyboardScreen::renderMainPads(uint32_t whichRows, RGB image[][kDisplayWidth + kSideBarWidth],
                                    uint8_t occupancyMask[][kDisplayWidth + kSideBarWidth], bool drawUndefinedArea) {
	if (!image) {
		return true;
	}

	if (isUIModeActive(UI_MODE_INSTRUMENT_CLIP_COLLAPSING) || isUIModeActive(UI_MODE_IMPLODE_ANIMATION)) {
		return true;
	}

	PadLEDs::renderingLock = true;

	// We assume the whole screen is occupied
	memset(occupancyMask, 64, sizeof(uint8_t) * kDisplayHeight * (kDisplayWidth + kSideBarWidth));

	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->renderPads(image);

	PadLEDs::renderingLock = false;

	return true;
}

bool KeyboardScreen::renderSidebar(uint32_t whichRows, RGB image[][kDisplayWidth + kSideBarWidth],
                                   uint8_t occupancyMask[][kDisplayWidth + kSideBarWidth]) {
	if (!image) {
		return true;
	}

	if (isUIModeActive(UI_MODE_INSTRUMENT_CLIP_COLLAPSING) || isUIModeActive(UI_MODE_IMPLODE_ANIMATION)) {
		return true;
	}

	layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->renderSidebarPads(image);

	if (occupancyMask) {
		for (int32_t y = 0; y < kDisplayHeight; y++) {
			PadLEDs::refreshSidebarOccupancy(image[y], occupancyMask[y]);
		}
	}

	return true;
}

void KeyboardScreen::flashDefaultRootNote() {
	uiTimerManager.setTimer(TimerName::DEFAULT_ROOT_NOTE, kFlashTime);
	flashDefaultRootNoteOn = !flashDefaultRootNoteOn;
	requestRendering();
}

void KeyboardScreen::enterScaleMode(int32_t selectedRootNote) {
	auto requiredScaleMode = layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->requiredScaleMode();
	if (requiredScaleMode == RequiredScaleMode::Disabled) {
		return;
	}

	getCurrentInstrumentClip()->yScroll = instrumentClipView.setupForEnteringScaleMode(selectedRootNote);

	if (display->haveOLED()) {
		currentSong->displayCurrentRootNoteAndScaleName();
	}
	else {
		displayCurrentScaleName();
	}

	evaluateActiveNotes();
	updateActiveNotes();

	requestRendering();
	setLedStates();
}

void KeyboardScreen::exitScaleMode() {
	auto requiredScaleMode = layout_list[getCurrentInstrumentClip()->keyboardState.currentLayout]->requiredScaleMode();
	if (requiredScaleMode == RequiredScaleMode::Enabled) {
		return;
	}

	getCurrentInstrumentClip()->yScroll += instrumentClipView.setupForExitingScaleMode();

	evaluateActiveNotes();
	updateActiveNotes();

	requestRendering();
	setLedStates();
}

void KeyboardScreen::setLedStates() {
	indicator_leds::setLedState(IndicatorLED::KEYBOARD, true);
	InstrumentClipMinder::setLedStates();
}

void KeyboardScreen::drawNoteCode(int32_t noteCode) {
	// Might not want to actually do this...
	if (!getCurrentUI()->toClipMinder()) {
		return;
	}

	if (getCurrentOutputType() != OutputType::KIT) {
		drawActualNoteCode(noteCode);
	}
}

bool KeyboardScreen::getAffectEntire() {
	return getCurrentInstrumentClip()->affectEntire;
}

void KeyboardScreen::unscrolledPadAudition(int32_t velocity, int32_t note, bool shiftButtonDown) {
	// Ideally evaluateActiveNotes and InstrumentClipView::auditionPadAction should be harmonized
	// (even in the original keyboard_screen most of the non kit sounding was a copy from auditionPadAction)
	// but this refactor needs to wait for another day.
	// Until then we set the scroll to 0 during the auditioning
	int32_t yScrollBackup = getCurrentInstrumentClip()->yScroll;
	getCurrentInstrumentClip()->yScroll = trunc(note / 8) * 8;
	instrumentClipView.auditionPadAction(velocity, note % 8, shiftButtonDown);
	getCurrentInstrumentClip()->yScroll = yScrollBackup;
}

uint8_t keyboardTickSquares[kDisplayHeight] = {255, 255, 255, 255, 255, 255, 255, 255};
const uint8_t keyboardTickColoursBasicRecording[kDisplayHeight] = {0, 0, 0, 0, 0, 0, 0, 0};
const uint8_t keyboardTickColoursLinearRecording[kDisplayHeight] = {0, 0, 0, 0, 0, 0, 0, 2};

void KeyboardScreen::graphicsRoutine() {
	int32_t newTickSquare;

	const uint8_t* colours = keyboardTickColoursBasicRecording;

	if (!playbackHandler.isEitherClockActive() || !playbackHandler.isCurrentlyRecording()
	    || !currentSong->isClipActive(getCurrentClip()) || currentUIMode == UI_MODE_EXPLODE_ANIMATION
	    || currentUIMode == UI_MODE_IMPLODE_ANIMATION || playbackHandler.ticksLeftInCountIn) {
		newTickSquare = 255;
	}
	else {
		newTickSquare = (uint64_t)(getCurrentClip()->lastProcessedPos
		                           + playbackHandler.getNumSwungTicksInSinceLastActionedSwungTick())
		                * kDisplayWidth / getCurrentClip()->loopLength;
		if (newTickSquare < 0 || newTickSquare >= kDisplayWidth) {
			newTickSquare = 255;
		}

		if (getCurrentClip()->getCurrentlyRecordingLinearly()) {
			colours = keyboardTickColoursLinearRecording;
		}
	}

	keyboardTickSquares[kDisplayHeight - 1] = newTickSquare;

	PadLEDs::setTickSquares(keyboardTickSquares, colours);
}

} // namespace deluge::gui::ui::keyboard
