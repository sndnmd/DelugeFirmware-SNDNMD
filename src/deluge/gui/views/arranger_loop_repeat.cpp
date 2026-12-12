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

// Arranger loop (community feature): repeating a loop's passage in the arrangement.
//
// What lies between a loop's points A and B is put into the arrangement once more, directly after B, and the rest of
// the song moves later to make room. The copy holds what the loop plays when it goes round: a clip that runs past B
// is cut there, and a clip that comes in from before A is in the copy from A on, in phase. The song's own automation
// between A and B comes along. And if it's the second or third loop that's repeated while its own FX settings are
// latched, the copy gets those written into it as well - it sounds the way the loop sounds as it goes round.
//
// It also works while the arrangement plays, as long as the play-head hasn't got to B yet: everything that changes
// then lies ahead of it.

#include "definitions_cxx.hpp"
#include "gui/colour/colour.h"
#include "gui/l10n/l10n.h"
#include "gui/views/arranger_view.h"
#include "gui/views/session_view.h"
#include "hid/display/display.h"
#include "model/action/action_logger.h"
#include "model/clip/audio_clip.h"
#include "model/clip/clip.h"
#include "model/clip/clip_instance.h"
#include "model/model_stack.h"
#include "model/output.h"
#include "model/song/song.h"
#include "modulation/automation/auto_param.h"
#include "modulation/params/param_node.h"
#include "modulation/params/param_set.h"
#include "playback/mode/arrangement.h"
#include "playback/playback_handler.h"
#include "processing/engines/audio_engine.h"
#include <algorithm>

namespace {

/// Whether addPiece() below will be able to make a piece that comes into this clip "offset" ticks in. The one thing
/// known beforehand that it can't do: audio played backwards, where the window on the sample would have to begin
/// before the sample does.
bool pieceCanBeMade(Clip* clip, int32_t offset) {
	if (!clip || clip->type != ClipType::AUDIO) {
		return true;
	}
	AudioClip* audioClip = (AudioClip*)clip;
	int32_t intoRepeat = offset % clip->loopLength;
	if (!intoRepeat || !audioClip->sampleHolder.audioFile || !audioClip->sampleControls.isCurrentlyReversed()) {
		return true;
	}
	return (int64_t)audioClip->sampleHolder.startPos >= audioClip->getSamplesFromTicks(intoRepeat);
}

/// Puts a clip instance at pos which plays what an instance of that clip plays once it's "offset" ticks in.
/// Returns false if something had to be left out.
bool addPiece(Output* output, Clip* clip, int32_t offset, int32_t pos, int32_t length) {
	bool allThere = true;
	int32_t intoRepeat = clip ? (offset % clip->loopLength) : 0;
	bool isAudio = (clip && clip->type == ClipType::AUDIO);

	// An audio clip can't be turned round like notes can, only begun later in its sample. So when we come into the
	// middle of one of its repeats, the rest of that repeat is a piece of its own, and what follows it begins on a
	// repeat again.
	if (isAudio && intoRepeat) {
		int32_t restOfRepeat = clip->loopLength - intoRepeat;
		if (length > restOfRepeat) {
			allThere = addPiece(output, clip, offset + restOfRepeat, pos + restOfRepeat, length - restOfRepeat);
			length = restOfRepeat;
		}
	}

	int32_t i = output->clipInstances.insertAtKey(pos);
	ClipInstance* instance = output->clipInstances.getElement(i);
	if (!instance) {
		return false;
	}
	instance->length = length;
	instance->clip = clip;

	// A white clip belongs to one instance only, and a clip we come into the middle of has to begin there instead of
	// at its start. Either way this piece gets a white clip of its own.
	if (clip && (clip->isArrangementOnlyClip() || intoRepeat)) {
		bool keep = (arrangement.doUniqueCloneOnClipInstance(instance, -1, false) == Error::NONE);
		if (!keep) {
			instance->clip = nullptr; // Still the original's - not ours to delete below
			allThere = false;
		}
		else if (intoRepeat) {
			Clip* newClip = instance->clip;
			char modelStackMemory[MODEL_STACK_MAX_SIZE];
			ModelStackWithTimelineCounter* modelStack =
			    setupModelStackWithSong(modelStackMemory, currentSong)->addTimelineCounter(newClip);

			// Notes and automation wrap round, each row within its own length, so they take the whole offset.
			// Audio: the window on the sample moves on - or back, if it's played backwards.
			int32_t amount = -offset;
			if (isAudio) {
				bool reversed = ((AudioClip*)newClip)->sampleControls.isCurrentlyReversed();
				amount = reversed ? intoRepeat : -intoRepeat;
			}

			if (!newClip->shiftHorizontally(modelStack, amount, true, true)) {
				// Only audio refuses. No sample at all: nothing to move, keep the piece. Played forwards: we're
				// past the end of the sample, where there's only silence, so the piece isn't needed. Played
				// backwards, the window would have to begin before the sample does - that we can't do.
				AudioClip* audioClip = (AudioClip*)newClip;
				if (audioClip->sampleHolder.audioFile) {
					keep = false;
					if (audioClip->sampleControls.isCurrentlyReversed()) {
						allThere = false;
					}
				}
			}
		}

		if (!keep) {
			Clip* clipToDelete = instance->clip;
			output->clipInstances.deleteAtIndex(i);
			currentSong->deletingClipInstanceForClip(output, clipToDelete, nullptr, true);
		}
	}

	return allThere;
}

/// One track's part of it. Returns false if something had to be left out.
bool repeatClips(Output* output, int32_t start, int32_t end) {
	int32_t length = end - start;
	ClipInstanceVector& instances = output->clipInstances;
	bool allThere = true;

	// A clip that runs across B is cut there. What's cut off moves on with the rest of the song.
	Clip* cutClip = nullptr;
	int32_t cutOffset = 0;
	int32_t cutLength = 0;
	int32_t lastBeforeEnd = instances.search(end, LESS);
	if (ClipInstance* instance = instances.getElement(lastBeforeEnd)) {
		cutLength = instance->pos + instance->length - end;
		if (cutLength > 0) {
			cutClip = instance->clip;
			cutOffset = end - instance->pos;
			instance->length = cutOffset;
		}
	}

	// Everything from B on moves later by the loop's length
	for (int32_t i = lastBeforeEnd + 1; i < instances.getNumElements(); i++) {
		instances.getElement(i)->pos += length;
	}

	if (cutLength > 0) {
		allThere = addPiece(output, cutClip, cutOffset, end + length, cutLength);
	}

	// Now the copies of what's between A and B. They land from B on, so this loop never gets to see them.
	int32_t i = instances.search(start, LESS); // A clip that comes in from before A?
	ClipInstance* instance = instances.getElement(i);
	if (!instance || instance->pos + instance->length <= start) {
		i++;
	}
	while ((instance = instances.getElement(i++)) && instance->pos < end) {
		int32_t pieceStart = std::max(instance->pos, start);
		int32_t pieceEnd = std::min(instance->pos + instance->length, end);
		allThere &=
		    addPiece(output, instance->clip, pieceStart - instance->pos, pieceStart + length, pieceEnd - pieceStart);
	}

	return allThere;
}

/// What of a loop's own FX settings goes into the copy
struct LoopFxForCopy {
	bool write = false;
	bool fadeOut = false;
	int32_t fadeLength = 0; // In ticks. 0: no fade, the loop's settings hold throughout
};

/// Whether a copy of this loop gets the loop's own FX settings written into it: only if it's got any (the second and
/// third loops have), and only while they're latched - holding a pad down engages them just for now, and it's also how
/// a copy gets asked for.
bool takesLoopFx(int32_t lane) {
	return lane && currentSong->arrangerLoops[lane].fxLatched && currentSong->arrangerLoopFxEngagedLane == lane;
}

/// Makes there be a node at pos with this value. Returns false if out of memory.
bool putNode(AutoParam* param, int32_t pos, int32_t value, bool interpolated, bool leaveExistingAlone = false) {
	int32_t i = param->nodes.search(pos, GREATER_OR_EQUAL);
	ParamNode* node = param->nodes.getElement(i);
	if (!node || node->pos != pos) {
		if (param->nodes.insertAtIndex(i) != Error::NONE) {
			return false;
		}
		node = param->nodes.getElement(i);
		node->pos = pos;
	}
	else if (leaveExistingAlone) {
		return true;
	}
	node->value = value;
	node->interpolated = interpolated;
	return true;
}

/// One song param's automation: time is inserted at B, and what's between A and B is put in there once more.
/// Returns false if out of memory.
bool repeatParamAutomation(AutoParam* param, ModelStackWithAutoParam* modelStack, int32_t start, int32_t end) {
	int32_t length = end - start;

	// The values as they are now, at the two places where things are about to be taken apart
	int32_t valueAtStart = param->getValueAtPos(start, modelStack);
	int32_t valueBeforeEnd = param->getValueAtPos(end - 1, modelStack);

	// A slope running across B keeps its shape right up to B - in the original, and so in the copy too. And as
	// this node gets copied along, it's also what the rest of the song carries on from after the copy.
	if (!putNode(param, end - 1, valueBeforeEnd, true, true)) {
		return false;
	}

	param->insertTime(end, length);

	int32_t nodeI = param->nodes.search(start, GREATER_OR_EQUAL);
	int32_t stopI = param->nodes.search(end, GREATER_OR_EQUAL);
	for (; nodeI < stopI; nodeI++) {
		ParamNode node = *param->nodes.getElement(nodeI); // A copy - the vector's memory may move
		if (!putNode(param, node.pos + length, node.value, node.interpolated)) {
			return false;
		}
	}

	// The copy begins on the value the loop begins on - a jump, same as when the loop goes round
	return putNode(param, end, valueAtStart, false);
}

/// One of the copied loop's FX params, in the copy (which begins at pos): the song's automation there makes way for
/// the loop's setting - or for the fade to or from it that begins anew each time the loop comes round.
/// The param holds the song's own state while this is called. Returns false if out of memory.
bool writeLoopFx(AutoParam* param, ModelStackWithAutoParam* modelStack, int32_t pos, int32_t length, int32_t loopValue,
                 const LoopFxForCopy& fx) {
	int32_t songValue = param->getCurrentValue(); // Where fades come from and go to, same as when they're played
	if (!param->isAutomated() && loopValue == songValue) {
		return true; // Same setting in both - nothing to be heard, so the param can stay unautomated
	}

	int32_t valueAfter = param->getValueAtPos(pos + length, modelStack);

	int32_t i = param->nodes.search(pos, GREATER_OR_EQUAL);
	int32_t numToDelete = param->nodes.search(pos + length, GREATER_OR_EQUAL) - i;
	if (numToDelete) {
		param->nodes.deleteAtIndex(i, numToDelete);
	}

	int32_t from = loopValue;
	int32_t to = loopValue;
	if (fx.fadeLength) {
		(fx.fadeOut ? to : from) = songValue;
	}
	if (!putNode(param, pos, from, false)) {
		return false;
	}

	// A fade that's longer than the loop only gets as far as it gets before the loop comes round
	int32_t rampLength = std::min(fx.fadeLength, length - 1);
	if (rampLength > 0) {
		int32_t reached = (int32_t)(from + ((int64_t)to - from) * rampLength / fx.fadeLength);
		if (!putNode(param, pos + rampLength, reached, true)) {
			return false;
		}
	}

	// And after the copy, the song's own again
	return putNode(param, pos + length, valueAfter, false);
}

/// The song's own automation, param by param
void repeatSongAutomation(int32_t start, int32_t end, const LoopFxForCopy& fx) {
	ParamCollectionSummary* summary = currentSong->paramManager.getUnpatchedParamSetSummary();
	UnpatchedParamSet* unpatchedParams = (UnpatchedParamSet*)summary->paramCollection;

	char modelStackMemory[MODEL_STACK_MAX_SIZE];
	ModelStackWithParamCollection* modelStack = currentSong->setupModelStackWithSongAsTimelineCounter(modelStackMemory)
	                                                ->addParamCollection(unpatchedParams, summary);

	bool enoughMemory = true;
	for (int32_t p = 0; p < unpatchedParams->getNumParams() && enoughMemory; p++) {
		AutoParam* param = &unpatchedParams->params[p];
		ModelStackWithAutoParam* modelStackWithParam = modelStack->addAutoParam(p, param);

		// While a loop's own FX settings are standing in for the song's, the song's automation for those params is
		// stashed away with that loop. Get it out for just as long as it takes - nothing gets to hear the difference.
		int32_t engagedLane = currentSong->arrangerLoopFxEngagedLane;
		int32_t fxIndex = engagedLane ? currentSong->getArrangerLoopFxIndex(p) : -1;
		AutoParamState* stashed = nullptr;
		int32_t loopValue = 0;
		if (fxIndex != -1) {
			stashed = &currentSong->arrangerLoops[engagedLane].fx[fxIndex];
			// The loop's setting is what the param holds - except part-way through a fade, when it holds something in
			// between and the setting is kept to one side
			bool inFade =
			    currentSong->arrangerLoopFxFading && !(currentSong->arrangerLoopFxFadeParamsGrabbed & (1 << fxIndex));
			loopValue = inFade ? currentSong->arrangerLoopFxFadeValues[fxIndex] : param->getCurrentValue();
			param->swapState(stashed, modelStackWithParam);
		}

		if (param->isAutomated()) {
			enoughMemory = repeatParamAutomation(param, modelStackWithParam, start, end);
		}

		if (fxIndex != -1) {
			if (fx.write && enoughMemory) {
				enoughMemory = writeLoopFx(param, modelStackWithParam, end, end - start, loopValue, fx);
			}
			param->swapState(stashed, modelStackWithParam);
		}
	}
}

/// The loops themselves. The one that got repeated stays where it is; the others move along with the song.
void adjustLoopPoints(int32_t lane, int32_t end, int32_t length) {
	// Whose points the repeated loop has: its own or, coupled, the first loop's
	int32_t repeated = currentSong->arrangerLoops[lane].coupled ? 0 : lane;

	for (int32_t l = 0; l < Song::kNumArrangerLoops; l++) {
		Song::ArrangerLoop& loop = currentSong->arrangerLoops[l];
		if (loop.coupled) {
			continue; // No points of its own
		}

		// If B has never been placed it follows the end of the arrangement, which has just moved. Place it.
		if (l == repeated) {
			if (loop.end <= loop.start) {
				loop.end = end;
			}
		}
		else {
			bool endPlaced = (loop.end > loop.start);
			if (loop.start >= end) {
				loop.start += length;
			}
			if (endPlaced && loop.end > end) {
				loop.end += length;
			}
		}
	}
}

} // namespace

/// Begins or ends the showing of what repeatLoop() is about to do: the clips concerned pulse (see
/// renderLoopRepeatPreview() below) and the display asks.
void ArrangerView::showLoopRepeatPreview(bool show) {
	loopRepeatPreview = show;
	loopRepeatPreviewBlinkOn = true;
	loopRepeatFlash = false;
	if (show) {
		// Stays until it's taken away again. On 7SEG, that kind of popup blinks.
		display->popupText(deluge::l10n::get(takesLoopFx(loopLaneHeldLane)
		                                         ? deluge::l10n::String::STRING_FOR_ARRANGER_LOOP_REPEAT_PREVIEW_FX
		                                         : deluge::l10n::String::STRING_FOR_ARRANGER_LOOP_REPEAT_PREVIEW));
	}
	else {
		display->cancelPopup();
	}
	uiNeedsRendering(this, 0xFFFFFFFF, 0);
}

/// Called every few milliseconds while there's something of ours on show: keeps the preview pulsing, and takes away
/// what was put up when a loop had just been repeated.
void ArrangerView::loopRepeatRoutine() {
	if (loopRepeatPreview) {
		bool newBlinkOn = !((AudioEngine::audioSampleTimer >> 12) & 1); // Flips about every 95ms
		if (newBlinkOn != loopRepeatPreviewBlinkOn) {
			loopRepeatPreviewBlinkOn = newBlinkOn;
			if (getCurrentUI() == this) {
				uiNeedsRendering(this, 0xFFFFFFFF, 0);
			}
		}
	}
	else if (loopRepeatDone) {
		uint32_t samplesSince = AudioEngine::audioSampleTimer - loopRepeatDoneTime;
		if (loopRepeatFlash && samplesSince >= kSampleRate / 3) {
			loopRepeatFlash = false;
			if (getCurrentUI() == this) {
				uiNeedsRendering(this, 0xFFFFFFFF, 0);
			}
		}
		if (samplesSince >= kSampleRate) {
			loopRepeatDone = false;
			if (display->have7SEG()) {
				sessionView.redrawNumericDisplay(); // Takes "DONE" away again
			}
		}
	}
}

/// Lights up, on one track's row, either what repeatLoop() is about to put in once more - pulsing for what'll be
/// repeated, red for what can't be done - or, for a moment afterwards, what it has put in.
void ArrangerView::renderLoopRepeatPreview(Output* output, int32_t xScroll, uint32_t xZoom, RGB* image,
                                           int32_t renderWidth) {
	bool justDone = !loopRepeatPreview;
	int32_t start = justDone ? loopRepeatFlashStart : currentSong->getArrangerLoopStart(loopLaneHeldLane);
	int32_t end = justDone ? loopRepeatFlashEnd : currentSong->getArrangerLoopEnd(loopLaneHeldLane);

	// A clip that runs across B gets cut there, and what's cut off moves on with the rest of the song. If that can't
	// be made to begin in the right place, it's this clip's part past B that will go.
	int32_t lostFrom = end;
	int32_t lostTo = end;
	if (!justDone) {
		ClipInstance* crossing = output->clipInstances.getElement(output->clipInstances.search(end, LESS));
		if (crossing && !pieceCanBeMade(crossing->clip, end - crossing->pos)) {
			lostTo = std::max(end, crossing->pos + crossing->length);
		}
	}

	for (int32_t x = 0; x < renderWidth; x++) {
		int32_t squareStart = getPosFromSquare(x, xScroll, xZoom);
		int32_t squareEnd = getPosFromSquare(x + 1, xScroll, xZoom);

		if (squareStart < lostTo && squareEnd > lostFrom) {
			image[x] = deluge::gui::colours::red;
		}

		// The part of this square that's inside the loop (or inside what's new)
		squareStart = std::max(squareStart, start);
		squareEnd = std::min(squareEnd, end);
		if (squareStart >= squareEnd) {
			continue;
		}
		// The last clip that begins in or before it - does it reach in?
		ClipInstance* instance = output->clipInstances.getElement(output->clipInstances.search(squareEnd, LESS));
		if (!instance || instance->pos + instance->length <= squareStart) {
			continue;
		}
		if (!justDone && !pieceCanBeMade(instance->clip, std::max(instance->pos, start) - instance->pos)) {
			image[x] = deluge::gui::colours::red;
		}
		else if (justDone || loopRepeatPreviewBlinkOn) {
			image[x] = RGB::blend(image[x], deluge::gui::colours::white, 32768);
		}
	}
}

/// Puts what's between the loop's A and B into the arrangement once more, directly after B.
void ArrangerView::repeatLoop(int32_t lane) {
	uiNeedsRendering(this, 0xFFFFFFFF, 0xFFFFFFFF); // Whatever happens, the preview has to go

	int32_t start = currentSong->getArrangerLoopStart(lane);
	int32_t end = currentSong->getArrangerLoopEnd(lane);
	int32_t length = end - start;
	if (length <= 0) {
		return; // No loop region - nothing in the arrangement yet
	}
	if (playbackHandler.recording != RecordingMode::OFF) {
		display->displayPopup(deluge::l10n::get(deluge::l10n::String::STRING_FOR_ARRANGER_LOOP_REPEAT_RECORDING));
		return;
	}
	// While the arrangement plays, only what lies ahead of the play-head may change
	if (playbackHandler.playbackState && currentPlaybackMode == &arrangement && arrangement.getLivePos() >= end) {
		display->displayPopup(deluge::l10n::get(deluge::l10n::String::STRING_FOR_ARRANGER_LOOP_REPEAT_PAST_END));
		return;
	}
	if (currentSong->getArrangementLength() > kMaxSequenceLength - length) {
		display->displayPopup(deluge::l10n::get(deluge::l10n::String::STRING_FOR_MAXIMUM_LENGTH_REACHED));
		return;
	}

	// The loop's own FX settings, if they're latched - and a latched fade the way it sets off each time round.
	// (Any other fade is a one-off, and leaves nothing to write down.)
	LoopFxForCopy fx;
	fx.write = takesLoopFx(lane);
	const LoopFxFadeState& fade = loopFxFades[lane];
	if (fx.write && fade.type != LoopFxFade::NONE && fade.repeat) {
		fx.fadeOut = (fade.type == LoopFxFade::OUT);
		float fadeTicks = (float)fade.lengthSamples / playbackHandler.getTimePerInternalTickFloat();
		fx.fadeLength = std::max<int32_t>(1, (int32_t)(fadeTicks + 0.5f));
	}

	// White clips get made, and that can't be undone - so none of this can
	actionLogger.deleteAllLogs();

	repeatSongAutomation(start, end, fx);

	bool allThere = true;
	for (Output* output = currentSong->firstOutput; output; output = output->next) {
		allThere &= repeatClips(output, start, end);
		AudioEngine::routineWithClusterLoading(); // Copying clips takes a while, and the music may be playing
	}

	adjustLoopPoints(lane, end, length);

	// A clip that got cut at B now ends sooner than playback was counting on
	playbackHandler.expectEvent();

	// What's new lights up for a moment
	loopRepeatFlash = true;
	loopRepeatFlashStart = end;
	loopRepeatFlashEnd = end + length;
	loopRepeatDone = true;
	loopRepeatDoneTime = AudioEngine::audioSampleTimer;

	if (!allThere) {
		display->displayPopup(deluge::l10n::get(deluge::l10n::String::STRING_FOR_ARRANGER_LOOP_REPEATED_PARTLY));
	}
	else if (display->haveOLED()) {
		display->displayPopup(deluge::l10n::get(deluge::l10n::String::STRING_FOR_ARRANGER_LOOP_REPEATED));
	}
	else {
		// Steady, where the question blinked. loopRepeatRoutine() takes it away again.
		display->setText(deluge::l10n::get(deluge::l10n::String::STRING_FOR_ARRANGER_LOOP_REPEATED));
	}
}
