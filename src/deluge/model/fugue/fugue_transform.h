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

// The note maths of the Fugue feature. Deliberately free of any other firmware header, so it can be compiled and
// tested on a desktop machine (tests/unit/fugue_tests.cpp).

#include <algorithm>
#include <cstdint>

namespace deluge::fugue {

/// One note of a layer. `tag` is the index of the source note it was made from, so the caller can look up velocity,
/// probability etc. once the maths is done.
struct FugueNote {
	int32_t y;
	int32_t pos;
	int32_t length;
	int32_t tag;
};

/// The scale the pitch operations work in. With `active` false everything is in semitones.
struct FugueScale {
	bool active{false};
	int32_t root{0};
	int32_t size{12};
	int8_t notes[12]{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}; // semitones above root, ascending, notes[0] == 0
};

/// A role is one known way of deriving a layer from the pattern.
enum class Role : uint8_t {
	BASS,   // an octave down, only the lowest of notes that start together, one note per window
	HIGH,   // an octave up, only the highest of notes that start together, every Nth of those
	LONG,   // one chord per window, held until the next one
	FAST,   // the whole pattern at a multiple of its speed, repeated to fill the clip
	ECHO,   // the same notes, later
	CANON,  // the same notes a fifth higher, later
	MIRROR, // the inversion around the first note
};
constexpr int32_t kNumRoles = 7;

struct FugueLayer {
	Role role{Role::BASS};
	/// BASS, LONG: the window in ticks. HIGH: N. FAST: the speed multiple. ECHO, CANON: how much later, in ticks.
	int32_t amount{1};
	/// Decides whatever the role leaves open: which note of a window, where the count starts. Same seed, same notes.
	uint32_t seed{1};
};

enum class FugueError : uint8_t { NONE, PITCH_OUT_OF_RANGE };

constexpr int32_t kFugueMaxNote = 127;
/// FAST writes this many notes per source note at most - the note buffer has to have room for them
constexpr int32_t kFugueMaxSpeed = 4;

/// How loud a layer's notes are, as a share of the source note's velocity
constexpr int32_t fugueVelocityPercent(Role role) {
	switch (role) {
	case Role::HIGH:
	case Role::LONG:
	case Role::FAST:
		return 70;
	case Role::ECHO:
		return 60;
	default:
		return 100;
	}
}

inline int32_t fugueFloorDiv(int32_t a, int32_t b) {
	int32_t q = a / b;
	if ((a % b != 0) && ((a < 0) != (b < 0))) {
		q--;
	}
	return q;
}

/// Note code -> position on the scale ladder (scale steps counted from the root at octave 0). A note between two
/// degrees counts as the one below it.
inline int32_t fugueNoteToStep(const FugueScale& scale, int32_t y) {
	if (!scale.active) {
		return y;
	}
	int32_t rel = y - scale.root;
	int32_t octave = fugueFloorDiv(rel, 12);
	int32_t interval = rel - octave * 12;
	int32_t degree = 0;
	for (int32_t d = 0; d < scale.size; d++) {
		if (scale.notes[d] <= interval) {
			degree = d;
		}
	}
	return octave * scale.size + degree;
}

inline int32_t fugueStepToNote(const FugueScale& scale, int32_t step) {
	if (!scale.active) {
		return step;
	}
	int32_t octave = fugueFloorDiv(step, scale.size);
	int32_t degree = step - octave * scale.size;
	return scale.root + octave * 12 + scale.notes[degree];
}

/// xorshift32. The state must not be 0.
inline uint32_t fugueRandom(uint32_t* state) {
	uint32_t x = *state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*state = x;
	return x;
}

/// Whether a goes before b: in time order (of notes that start together, the lowest first), or in pitch order (of
/// notes of one pitch, the earliest first). The source note's index settles what is left.
inline bool fugueGoesBefore(const FugueNote& a, const FugueNote& b, bool byPitch) {
	int32_t firstA = byPitch ? a.y : a.pos;
	int32_t firstB = byPitch ? b.y : b.pos;
	if (firstA != firstB) {
		return firstA < firstB;
	}
	int32_t secondA = byPitch ? a.pos : a.y;
	int32_t secondB = byPitch ? b.pos : b.y;
	if (secondA != secondB) {
		return secondA < secondB;
	}
	return a.tag < b.tag;
}

/// A shellsort. It is a few lines of code where each use of the library's sort brings a couple of kilobytes, and it
/// is quick enough for the notes of a clip.
inline void fugueSort(FugueNote* notes, int32_t numNotes, bool byPitch) {
	for (int32_t gap = numNotes / 2; gap > 0; gap = (gap == 2) ? 1 : (gap * 5 / 11)) {
		for (int32_t i = gap; i < numNotes; i++) {
			FugueNote note = notes[i];
			int32_t j = i;
			for (; j >= gap && fugueGoesBefore(note, notes[j - gap], byPitch); j -= gap) {
				notes[j] = notes[j - gap];
			}
			notes[j] = note;
		}
	}
}

/// Turns the source notes in `notes` (numNotes entries, any order) into the layer's notes, in place, and returns how
/// many there are. The buffer must have room for numNotes * kFugueMaxSpeed entries. The clip length stays as it is.
/// The result is sorted by pitch, then position, and no two notes of the same pitch overlap.
inline int32_t fugueApplyLayer(FugueNote* notes, int32_t numNotes, int32_t clipLength, const FugueScale& scale,
                               const FugueLayer& layer, FugueError* error) {
	*error = FugueError::NONE;
	if (clipLength <= 0 || numNotes <= 0) {
		return 0;
	}

	// Stir the seed first: xorshift's first numbers follow the pattern of a small or regular seed
	uint32_t rng = layer.seed * 2654435761u + 0x9E3779B9u;
	if (rng == 0) {
		rng = 1;
	}
	fugueRandom(&rng);
	int32_t amount = std::max<int32_t>(layer.amount, 1);

	// In time order; of notes that start together, the lowest first
	fugueSort(notes, numNotes, false);

	int32_t numOut = numNotes;

	switch (layer.role) {

	// One note per window - a random one of those that start in it
	case Role::BASS: {
		numOut = 0;
		int32_t lastPos = -1;
		int32_t window = -1;
		uint32_t seenInWindow = 0;
		for (int32_t i = 0; i < numNotes; i++) {
			if (notes[i].pos == lastPos) {
				continue; // Starts together with a lower note
			}
			lastPos = notes[i].pos;
			int32_t thisWindow = lastPos / amount;
			if (thisWindow != window) {
				window = thisWindow;
				seenInWindow = 1;
				notes[numOut++] = notes[i];
			}
			else {
				seenInWindow++;
				if (fugueRandom(&rng) % seenInWindow == 0) {
					notes[numOut - 1] = notes[i];
				}
			}
		}
		for (int32_t i = 0; i < numOut; i++) {
			notes[i].y -= 12;
		}
		break;
	}

	// Every Nth start, counted from a random one of the first N
	case Role::HIGH: {
		int32_t numStarts = 0;
		for (int32_t i = 0; i < numNotes; i++) {
			if (i == 0 || notes[i].pos != notes[i - 1].pos) {
				numStarts++;
			}
		}
		int32_t phase = fugueRandom(&rng) % (uint32_t)std::min(amount, numStarts);

		numOut = 0;
		int32_t start = -1;
		for (int32_t i = 0; i < numNotes; i++) {
			bool lastOfStart = (i + 1 == numNotes) || (notes[i + 1].pos != notes[i].pos);
			if (!lastOfStart) {
				continue; // A higher note starts together with this one
			}
			start++;
			if (start % amount == phase) {
				notes[numOut] = notes[i];
				notes[numOut].y += 12;
				numOut++;
			}
		}
		break;
	}

	// One chord per window - a random one of those that start in it - held until the next chord
	case Role::LONG: {
		numOut = 0;
		int32_t window = -1;
		uint32_t seenInWindow = 0;
		int32_t keptFrom = 0; // Where the chord kept for the current window sits in the output
		int32_t i = 0;
		while (i < numNotes) {
			int32_t chordEnd = i + 1;
			while (chordEnd < numNotes && notes[chordEnd].pos == notes[i].pos) {
				chordEnd++;
			}

			int32_t thisWindow = notes[i].pos / amount;
			bool keep;
			if (thisWindow != window) {
				window = thisWindow;
				seenInWindow = 1;
				keptFrom = numOut;
				keep = true;
			}
			else {
				seenInWindow++;
				keep = (fugueRandom(&rng) % seenInWindow == 0);
			}
			if (keep) {
				// keptFrom is never beyond i, so copying forwards is safe
				numOut = (int32_t)(std::copy(notes + i, notes + chordEnd, notes + keptFrom) - notes);
			}
			i = chordEnd;
		}

		int32_t firstPos = notes[0].pos;
		i = 0;
		while (i < numOut) {
			int32_t chordEnd = i + 1;
			while (chordEnd < numOut && notes[chordEnd].pos == notes[i].pos) {
				chordEnd++;
			}
			int32_t nextPos = (chordEnd < numOut) ? notes[chordEnd].pos : (firstPos + clipLength);
			for (int32_t n = i; n < chordEnd; n++) {
				notes[n].length = nextPos - notes[n].pos;
			}
			i = chordEnd;
		}
		break;
	}

	// The pattern squeezed to 1/speed of the clip, written speed times in a row
	case Role::FAST: {
		int32_t speed = std::clamp<int32_t>(amount, 2, kFugueMaxSpeed);
		// Back to front, so the source notes at the start of the buffer are overwritten last
		for (int32_t copy = speed - 1; copy >= 0; copy--) {
			for (int32_t i = 0; i < numNotes; i++) {
				FugueNote note = notes[i];
				note.pos = (int32_t)(((int64_t)copy * clipLength + note.pos) / speed);
				note.length = std::max<int32_t>(note.length / speed, 1);
				notes[copy * numNotes + i] = note;
			}
		}
		numOut = numNotes * speed;
		break;
	}

	case Role::ECHO:
	case Role::CANON:
		for (int32_t i = 0; i < numNotes; i++) {
			notes[i].pos = (int32_t)(((int64_t)notes[i].pos + amount) % clipLength);
			if (layer.role == Role::CANON) {
				// A fifth up, or whatever the scale has at or just below that
				notes[i].y = fugueStepToNote(scale, fugueNoteToStep(scale, notes[i].y + 7));
			}
		}
		break;

	// Around the first note of the clip; the lowest one if several start together
	case Role::MIRROR: {
		int32_t axisStep = fugueNoteToStep(scale, notes[0].y);
		for (int32_t i = 0; i < numNotes; i++) {
			notes[i].y = fugueStepToNote(scale, 2 * axisStep - fugueNoteToStep(scale, notes[i].y));
		}
		break;
	}
	}

	for (int32_t i = 0; i < numOut; i++) {
		if (notes[i].y < 0 || notes[i].y > kFugueMaxNote) {
			*error = FugueError::PITCH_OUT_OF_RANGE;
			return 0;
		}
	}

	// --- Tidy up: sort, drop collisions (first source note wins), stop notes running into the next one --------------
	fugueSort(notes, numOut, true);

	int32_t numNotesIn = numOut;
	numOut = 0;
	for (int32_t i = 0; i < numNotesIn; i++) {
		if (numOut > 0 && notes[numOut - 1].y == notes[i].y && notes[numOut - 1].pos == notes[i].pos) {
			continue;
		}
		notes[numOut++] = notes[i];
	}

	int32_t rowStart = 0;
	while (rowStart < numOut) {
		int32_t rowEnd = rowStart;
		while (rowEnd < numOut && notes[rowEnd].y == notes[rowStart].y) {
			rowEnd++;
		}
		for (int32_t i = rowStart; i < rowEnd; i++) {
			int32_t nextPos =
			    (i + 1 < rowEnd) ? notes[i + 1].pos : (notes[rowStart].pos + clipLength); // last one wraps
			int32_t maxLength = nextPos - notes[i].pos;
			notes[i].length = std::clamp(notes[i].length, (int32_t)1, std::max(maxLength, (int32_t)1));
		}
		rowStart = rowEnd;
	}

	return numOut;
}

} // namespace deluge::fugue
