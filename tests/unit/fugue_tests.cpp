#include "CppUTest/TestHarness.h"
#include "model/fugue/fugue_transform.h"

#include <set>
#include <vector>

using namespace deluge::fugue;

namespace {

constexpr int32_t kBar = 96; // one bar of 16th-notes at 6 ticks each
constexpr int32_t kSixteenth = 6;

FugueScale cMajor() {
	FugueScale scale;
	scale.active = true;
	scale.root = 0;
	scale.size = 7;
	int8_t notes[7] = {0, 2, 4, 5, 7, 9, 11};
	for (int32_t i = 0; i < 7; i++) {
		scale.notes[i] = notes[i];
	}
	return scale;
}

/// A source pattern, in a buffer with the room fugueApplyLayer() asks for
struct Pattern {
	std::vector<FugueNote> notes;
	int32_t numNotes{0};

	void add(int32_t y, int32_t pos, int32_t length = kSixteenth) {
		notes.resize((numNotes + 1) * kFugueMaxSpeed);
		notes[numNotes] = {y, pos, length, numNotes};
		numNotes++;
	}

	int32_t apply(Role role, int32_t amount, uint32_t seed, const FugueScale& scale, int32_t clipLength = kBar,
	              FugueError* errorOut = nullptr) {
		FugueLayer layer;
		layer.role = role;
		layer.amount = amount;
		layer.seed = seed;
		FugueError error;
		int32_t numOut = fugueApplyLayer(notes.data(), numNotes, clipLength, scale, layer, &error);
		if (errorOut != nullptr) {
			*errorOut = error;
		}
		else {
			CHECK(error == FugueError::NONE);
		}
		return numOut;
	}
};

/// Sixteen 16th-notes walking up and down the C major scale from middle C
Pattern scaleRun() {
	Pattern pattern;
	int32_t ys[16] = {60, 62, 64, 65, 67, 69, 71, 72, 71, 69, 67, 65, 64, 62, 60, 62};
	for (int32_t i = 0; i < 16; i++) {
		pattern.add(ys[i], i * kSixteenth);
	}
	return pattern;
}

/// What every result has to satisfy, whatever the role
void checkTidy(const Pattern& pattern, int32_t numOut, int32_t clipLength = kBar) {
	for (int32_t i = 0; i < numOut; i++) {
		const FugueNote& note = pattern.notes[i];
		CHECK(note.pos >= 0 && note.pos < clipLength);
		CHECK(note.length >= 1 && note.length <= clipLength);
		CHECK(note.y >= 0 && note.y <= kFugueMaxNote);
		CHECK(note.tag >= 0 && note.tag < pattern.numNotes);
		if (i > 0) {
			const FugueNote& previous = pattern.notes[i - 1];
			// Sorted by pitch, then position; no two notes of a pitch at one position, none running into the next
			CHECK(previous.y < note.y || (previous.y == note.y && previous.pos < note.pos));
			if (previous.y == note.y) {
				CHECK(previous.pos + previous.length <= note.pos);
			}
		}
	}
}

} // namespace

TEST_GROUP(FugueTest){};

TEST(FugueTest, emptyInput) {
	Pattern pattern;
	pattern.notes.resize(kFugueMaxSpeed);
	FugueLayer layer;
	FugueError error;
	CHECK_EQUAL(0, fugueApplyLayer(pattern.notes.data(), 0, kBar, cMajor(), layer, &error));
	CHECK(error == FugueError::NONE);

	Pattern run = scaleRun();
	CHECK_EQUAL(0, fugueApplyLayer(run.notes.data(), run.numNotes, 0, cMajor(), layer, &error));
}

TEST(FugueTest, bassKeepsOneNotePerWindowAnOctaveDown) {
	for (uint32_t seed = 1; seed < 50; seed++) {
		Pattern source = scaleRun();
		Pattern pattern = scaleRun();
		int32_t numOut = pattern.apply(Role::BASS, kBar / 4, seed, cMajor());
		CHECK_EQUAL(4, numOut);
		checkTidy(pattern, numOut);

		bool windowUsed[4] = {};
		for (int32_t i = 0; i < numOut; i++) {
			const FugueNote& note = pattern.notes[i];
			const FugueNote& from = source.notes[note.tag];
			CHECK_EQUAL(from.y - 12, note.y);
			CHECK_EQUAL(from.pos, note.pos);
			int32_t window = note.pos / (kBar / 4);
			CHECK(!windowUsed[window]);
			windowUsed[window] = true;
		}
	}
}

TEST(FugueTest, bassTakesTheLowestOfAChord) {
	Pattern pattern;
	pattern.add(67, 0);
	pattern.add(60, 0);
	pattern.add(64, 0);
	int32_t numOut = pattern.apply(Role::BASS, kBar, 7, cMajor());
	CHECK_EQUAL(1, numOut);
	CHECK_EQUAL(48, pattern.notes[0].y);
}

TEST(FugueTest, highKeepsEveryNthStartAnOctaveUp) {
	for (int32_t n = 2; n <= 4; n++) {
		std::set<int32_t> firstPositions;
		for (uint32_t seed = 1; seed < 60; seed++) {
			Pattern source = scaleRun();
			Pattern pattern = scaleRun();
			int32_t numOut = pattern.apply(Role::HIGH, n, seed, cMajor());
			CHECK(numOut == 16 / n || numOut == (16 + n - 1) / n); // depends on where the count starts
			checkTidy(pattern, numOut);

			int32_t firstPos = kBar;
			for (int32_t i = 0; i < numOut; i++) {
				const FugueNote& note = pattern.notes[i];
				CHECK_EQUAL(source.notes[note.tag].y + 12, note.y);
				firstPos = std::min(firstPos, note.pos);
			}
			// All kept starts are N apart
			for (int32_t i = 0; i < numOut; i++) {
				CHECK_EQUAL(0, (pattern.notes[i].pos - firstPos) % (n * kSixteenth));
			}
			firstPositions.insert(firstPos);
		}
		// Different seeds start the count in different places
		CHECK_EQUAL((size_t)n, firstPositions.size());
	}
}

TEST(FugueTest, highTakesTheHighestOfAChord) {
	Pattern pattern;
	pattern.add(60, 0);
	pattern.add(67, 0);
	pattern.add(64, 0);
	int32_t numOut = pattern.apply(Role::HIGH, 2, 3, cMajor());
	CHECK_EQUAL(1, numOut);
	CHECK_EQUAL(79, pattern.notes[0].y);
}

TEST(FugueTest, longHoldsOneChordPerWindowUntilTheNext) {
	for (uint32_t seed = 1; seed < 50; seed++) {
		Pattern pattern;
		// A triad on every beat, and single notes in between
		for (int32_t beat = 0; beat < 4; beat++) {
			pattern.add(60, beat * 24);
			pattern.add(64, beat * 24);
			pattern.add(67, beat * 24);
			pattern.add(72, beat * 24 + 12);
		}
		int32_t numOut = pattern.apply(Role::LONG, kBar / 2, seed, cMajor());
		checkTidy(pattern, numOut);

		// Two windows, so two starts: each either a triad or a single note
		std::set<int32_t> starts;
		for (int32_t i = 0; i < numOut; i++) {
			starts.insert(pattern.notes[i].pos);
		}
		CHECK_EQUAL((size_t)2, starts.size());
		int32_t first = *starts.begin();
		int32_t second = *starts.rbegin();
		CHECK(first < kBar / 2 && second >= kBar / 2);

		for (int32_t i = 0; i < numOut; i++) {
			const FugueNote& note = pattern.notes[i];
			// Held exactly until the other chord starts (the second one wraps round the end of the clip)
			int32_t expected = (note.pos == first) ? (second - first) : (first + kBar - second);
			CHECK_EQUAL(expected, note.length);
		}
	}
}

TEST(FugueTest, longWithASingleChordFillsTheClip) {
	Pattern pattern;
	pattern.add(60, 12);
	pattern.add(64, 12);
	int32_t numOut = pattern.apply(Role::LONG, 2 * kBar, 5, cMajor());
	CHECK_EQUAL(2, numOut);
	CHECK_EQUAL(kBar, pattern.notes[0].length);
	CHECK_EQUAL(kBar, pattern.notes[1].length);
}

TEST(FugueTest, fastRepeatsThePatternAtAMultipleOfItsSpeed) {
	for (int32_t speed = 2; speed <= 4; speed++) {
		Pattern source = scaleRun();
		Pattern pattern = scaleRun();
		int32_t numOut = pattern.apply(Role::FAST, speed, 1, cMajor());
		checkTidy(pattern, numOut);

		// Every copy holds every source note that doesn't collide with the same pitch at the same tick
		int32_t perCopy[kFugueMaxSpeed] = {};
		for (int32_t i = 0; i < numOut; i++) {
			const FugueNote& note = pattern.notes[i];
			int32_t copy = note.pos * speed / kBar;
			CHECK(copy >= 0 && copy < speed);
			perCopy[copy]++;
			CHECK_EQUAL(source.notes[note.tag].y, note.y);
			CHECK_EQUAL((copy * kBar + source.notes[note.tag].pos) / speed, note.pos);
		}
		for (int32_t copy = 0; copy < speed; copy++) {
			CHECK_EQUAL(16, perCopy[copy]);
		}
	}
}

TEST(FugueTest, fastOnAnOddLengthStaysInsideTheClip) {
	Pattern pattern;
	for (int32_t i = 0; i < 7; i++) {
		pattern.add(60 + i, i * 5, 1);
	}
	int32_t clipLength = 35; // not divisible by any of the speeds
	for (int32_t speed = 2; speed <= 4; speed++) {
		Pattern copy = pattern;
		int32_t numOut = copy.apply(Role::FAST, speed, 1, cMajor(), clipLength);
		CHECK_EQUAL(7 * speed, numOut);
		checkTidy(copy, numOut, clipLength);
	}
}

TEST(FugueTest, echoMovesTheNotesAlongAndWrapsThem) {
	Pattern source = scaleRun();
	Pattern pattern = scaleRun();
	int32_t numOut = pattern.apply(Role::ECHO, kBar * 3 / 16, 1, cMajor());
	CHECK_EQUAL(16, numOut);
	checkTidy(pattern, numOut);
	for (int32_t i = 0; i < numOut; i++) {
		const FugueNote& note = pattern.notes[i];
		CHECK_EQUAL(source.notes[note.tag].y, note.y);
		CHECK_EQUAL((source.notes[note.tag].pos + 18) % kBar, note.pos);
	}
}

TEST(FugueTest, canonAnswersAFifthUpInTheScale) {
	Pattern pattern;
	pattern.add(60, 0);  // C -> G
	pattern.add(62, 6);  // D -> A
	pattern.add(71, 12); // B -> F: the scale has no F sharp
	int32_t numOut = pattern.apply(Role::CANON, kBar, 1, cMajor(), kBar);
	CHECK_EQUAL(3, numOut);
	int32_t expected[3] = {67, 69, 77};
	for (int32_t i = 0; i < numOut; i++) {
		CHECK_EQUAL(expected[pattern.notes[i].tag], pattern.notes[i].y);
	}

	// Without a scale it is seven semitones, whatever the note
	Pattern chromatic;
	chromatic.add(61, 0);
	chromatic.add(71, 6);
	FugueScale none;
	numOut = chromatic.apply(Role::CANON, 12, 1, none);
	CHECK_EQUAL(2, numOut);
	CHECK_EQUAL(68, chromatic.notes[0].y);
	CHECK_EQUAL(12, chromatic.notes[0].pos);
	CHECK_EQUAL(78, chromatic.notes[1].y);
}

TEST(FugueTest, mirrorTurnsTheIntervalsUpsideDown) {
	Pattern pattern;
	pattern.add(60, 0);  // the axis
	pattern.add(64, 6);  // a third up   -> a third down, in the scale: A
	pattern.add(67, 12); // a fifth up   -> a fifth down: F
	pattern.add(59, 18); // a step down  -> a step up: D
	int32_t numOut = pattern.apply(Role::MIRROR, 1, 1, cMajor());
	CHECK_EQUAL(4, numOut);
	int32_t expected[4] = {60, 57, 53, 62};
	for (int32_t i = 0; i < numOut; i++) {
		CHECK_EQUAL(expected[pattern.notes[i].tag], pattern.notes[i].y);
	}

	Pattern chromatic;
	chromatic.add(60, 0);
	chromatic.add(63, 6);
	FugueScale none;
	numOut = chromatic.apply(Role::MIRROR, 1, 1, none);
	CHECK_EQUAL(2, numOut);
	CHECK_EQUAL(57, chromatic.notes[0].y);
	CHECK_EQUAL(60, chromatic.notes[1].y);
}

TEST(FugueTest, notesLeavingTheRangeAreAnError) {
	FugueError error;

	Pattern low;
	low.add(5, 0);
	CHECK_EQUAL(0, low.apply(Role::BASS, kBar, 1, cMajor(), kBar, &error));
	CHECK(error == FugueError::PITCH_OUT_OF_RANGE);

	Pattern high;
	high.add(120, 0);
	CHECK_EQUAL(0, high.apply(Role::HIGH, 2, 1, cMajor(), kBar, &error));
	CHECK(error == FugueError::PITCH_OUT_OF_RANGE);

	Pattern canon;
	canon.add(125, 0);
	CHECK_EQUAL(0, canon.apply(Role::CANON, 6, 1, cMajor(), kBar, &error));
	CHECK(error == FugueError::PITCH_OUT_OF_RANGE);

	Pattern mirror;
	mirror.add(10, 0);
	mirror.add(100, 6);
	CHECK_EQUAL(0, mirror.apply(Role::MIRROR, 1, 1, cMajor(), kBar, &error));
	CHECK(error == FugueError::PITCH_OUT_OF_RANGE);
}

TEST(FugueTest, theSameSeedGivesTheSameNotesAndOthersGiveVariations) {
	Role roles[3] = {Role::BASS, Role::HIGH, Role::LONG};
	int32_t amounts[3] = {kBar / 2, 3, kBar / 2};
	for (int32_t r = 0; r < 3; r++) {
		std::set<std::vector<int32_t>> results;
		for (uint32_t seed = 1; seed < 40; seed++) {
			std::vector<int32_t> tags[2];
			for (int32_t run = 0; run < 2; run++) {
				Pattern pattern = scaleRun();
				int32_t numOut = pattern.apply(roles[r], amounts[r], seed, cMajor());
				for (int32_t i = 0; i < numOut; i++) {
					tags[run].push_back(pattern.notes[i].tag);
				}
			}
			CHECK(tags[0] == tags[1]);
			results.insert(tags[0]);
		}
		CHECK(results.size() > 1);
	}
}

TEST(FugueTest, sameNoteTwiceAtOneTickIsWrittenOnce) {
	Pattern pattern;
	pattern.add(60, 0, 24);
	pattern.add(60, 0, 12);
	pattern.add(60, 12, 48);
	int32_t numOut = pattern.apply(Role::ECHO, 6, 1, cMajor());
	CHECK_EQUAL(2, numOut);
	checkTidy(pattern, numOut);
	CHECK_EQUAL(0, pattern.notes[0].tag);
	CHECK_EQUAL(12, pattern.notes[0].length); // cut where the next one starts
}

TEST(FugueTest, velocityShares) {
	CHECK_EQUAL(100, fugueVelocityPercent(Role::BASS));
	CHECK_EQUAL(70, fugueVelocityPercent(Role::HIGH));
	CHECK_EQUAL(70, fugueVelocityPercent(Role::LONG));
	CHECK_EQUAL(70, fugueVelocityPercent(Role::FAST));
	CHECK_EQUAL(60, fugueVelocityPercent(Role::ECHO));
	CHECK_EQUAL(100, fugueVelocityPercent(Role::CANON));
	CHECK_EQUAL(100, fugueVelocityPercent(Role::MIRROR));
}

TEST(FugueTest, sortPutsNotesInTimeOrderAndInPitchOrder) {
	// Every length from nothing to a few hundred notes, in a scrambled order with plenty of ties
	for (int32_t numNotes = 0; numNotes < 300; numNotes += (numNotes < 20) ? 1 : 37) {
		std::vector<FugueNote> notes(numNotes + 1);
		uint32_t rng = 12345 + numNotes;
		for (int32_t i = 0; i < numNotes; i++) {
			notes[i] = {(int32_t)(fugueRandom(&rng) % 9), (int32_t)(fugueRandom(&rng) % 11), 1, i};
		}
		for (int32_t byPitch = 0; byPitch < 2; byPitch++) {
			fugueSort(notes.data(), numNotes, byPitch != 0);
			std::set<int32_t> tags;
			for (int32_t i = 0; i < numNotes; i++) {
				tags.insert(notes[i].tag);
				if (i > 0) {
					CHECK(fugueGoesBefore(notes[i - 1], notes[i], byPitch != 0));
				}
			}
			CHECK_EQUAL((size_t)numNotes, tags.size()); // nothing lost, nothing doubled
		}
	}
}
