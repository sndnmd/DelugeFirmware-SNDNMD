#include "CppUTest/TestHarness.h"
#include "gui/ui/keyboard/column_controls/strum_maths.h"

using namespace deluge::gui::ui::keyboard::controls;

TEST_GROUP(StrumTest){};

TEST(StrumTest, noCurveGivesEvenGaps) {
	for (int32_t numNotes = 1; numNotes <= 10; numNotes++) {
		for (int32_t position = 0; position < numNotes; position++) {
			CHECK_EQUAL((uint32_t)(position * 441), strumNoteDelay(441, position, numNotes, 0));
		}
	}
}

TEST(StrumTest, curveKeepsTheLengthOfTheStrumAndTheOrderOfTheNotes) {
	uint32_t gaps[3] = {1, 441, 2000000}; // a sample, 10 ms, and a slow synced strum
	for (uint32_t gap : gaps) {
		for (int32_t numNotes = 2; numNotes <= 10; numNotes++) {
			for (int32_t curve = -100; curve <= 100; curve += 10) {
				CHECK_EQUAL((uint32_t)0, strumNoteDelay(gap, 0, numNotes, curve));
				CHECK_EQUAL(gap * (uint32_t)(numNotes - 1), strumNoteDelay(gap, numNotes - 1, numNotes, curve));
				for (int32_t position = 1; position < numNotes; position++) {
					uint32_t before = strumNoteDelay(gap, position - 1, numNotes, curve);
					uint32_t here = strumNoteDelay(gap, position, numNotes, curve);
					CHECK(here >= before);
					if (gap >= 10) {
						// No gap is shorter than about a fifth of the even one
						CHECK(here - before >= gap / 5 - 1);
					}
				}
			}
		}
	}
}

TEST(StrumTest, plusSpeedsUpAndMinusSlowsDown) {
	int32_t numNotes = 6;
	uint32_t gap = 1000;
	uint32_t firstGapUp = strumNoteDelay(gap, 1, numNotes, 100);
	uint32_t lastGapUp = strumNoteDelay(gap, 5, numNotes, 100) - strumNoteDelay(gap, 4, numNotes, 100);
	CHECK_EQUAL((uint32_t)1800, firstGapUp);
	CHECK_EQUAL((uint32_t)200, lastGapUp);

	uint32_t firstGapDown = strumNoteDelay(gap, 1, numNotes, -100);
	uint32_t lastGapDown = strumNoteDelay(gap, 5, numNotes, -100) - strumNoteDelay(gap, 4, numNotes, -100);
	CHECK_EQUAL((uint32_t)200, firstGapDown);
	CHECK_EQUAL((uint32_t)1800, lastGapDown);

	// Half the setting, half the bend
	CHECK_EQUAL((uint32_t)1400, strumNoteDelay(gap, 1, numNotes, 50));
}

TEST(StrumTest, twoNotesHaveNothingToCurve) {
	CHECK_EQUAL((uint32_t)441, strumNoteDelay(441, 1, 2, 100));
	CHECK_EQUAL((uint32_t)441, strumNoteDelay(441, 1, 2, -100));
}

TEST(StrumTest, positionsOutOfRangeAreClamped) {
	CHECK_EQUAL((uint32_t)0, strumNoteDelay(441, -3, 5, 40));
	CHECK_EQUAL((uint32_t)(4 * 441), strumNoteDelay(441, 9, 5, 40));
	CHECK_EQUAL((uint32_t)0, strumNoteDelay(441, 0, 1, 40));
	CHECK_EQUAL((uint32_t)0, strumNoteDelay(441, 2, 0, 40));
}

TEST(StrumTest, holdTimes) {
	CHECK_EQUAL((uint32_t)0, strumHoldMs(0));
	// Plus: ring on after release, longer the further up
	CHECK_EQUAL((uint32_t)50, strumHoldMs(1));
	CHECK_EQUAL((uint32_t)500, strumHoldMs(7));
	CHECK_EQUAL((uint32_t)2000, strumHoldMs(kStrumHoldSteps));
	CHECK_EQUAL((uint32_t)2000, strumHoldMs(kStrumHoldSteps + 5));
	// Minus: note length from its start, shorter the further down
	CHECK_EQUAL((uint32_t)2000, strumHoldMs(-1));
	CHECK_EQUAL((uint32_t)500, strumHoldMs(-5));
	CHECK_EQUAL((uint32_t)50, strumHoldMs(-kStrumHoldSteps));
	CHECK_EQUAL((uint32_t)50, strumHoldMs(-kStrumHoldSteps - 5));
	for (int32_t hold = 1; hold < kStrumHoldSteps; hold++) {
		CHECK(strumHoldMs(hold + 1) > strumHoldMs(hold));
		CHECK(strumHoldMs(-hold - 1) < strumHoldMs(-hold));
	}
}
