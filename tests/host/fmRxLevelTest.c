// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// JAF: FM receive leveling (core/radio/fm_rx_level.c). The fixed levels give their dB; Auto level plays the first
// talker as is, turns a soft one up and a loud one down against the reference it learns from the overs; Auto up only
// turns up; a closed squelch and a sub-audio tone teach it nothing; the poll starts, feeds and stops the board's path
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "radio/digital_rx_trim.h"
#include "radio/fm_rx_level.h"

static int failures, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define N FM_RX_LEVEL_BLOCK
static unsigned phase;

static void tone(int16_t *b, double hz, int amp)
{
	for (unsigned i = 0; i < N; i++, phase++)
		b[i] = (int16_t)lround(amp * sin(2.0 * M_PI * hz * phase / 8000.0));
}

// blocks of a 1 kHz voice stand-in at amp (0: silence), open or not; the last block's gain
static int8_t run(unsigned blocks, int amp, bool open, uint8_t step)
{
	int16_t b[N];
	int8_t db = 0;
	for (unsigned i = 0; i < blocks; i++) {
		if (amp)
			tone(b, 1000.0, amp);
		else
			memset(b, 0, sizeof b);
		db = fm_rx_level_block(b, open, step);
	}
	return db;
}

static void test_fixed(void)
{
	fm_rx_level_reset();
	CHECK(run(10, 3000, true, 0) == 0, "off: 0 dB");
	CHECK(run(10, 3000, true, 1) == -6, "fixed -6");
	CHECK(run(10, 3000, true, 3) == -18, "fixed -18");
	CHECK(run(10, 3000, true, 4) == 6, "fixed +6");
	CHECK(run(10, 300, false, 5) == 12, "fixed +12, squelch or not");
}

static void test_auto_level(void)
{
	const uint8_t L = DIGITAL_RX_AUTO_LEVEL_STEP;
	fm_rx_level_reset();
	int8_t db = run(100, 4000, true, L);
	CHECK(db == 0, "the first talker plays as is: %d", db);
	run(60, 0, true, L);	// a pause over a second: the over ends, the reference is learned
	CHECK(fm_rx_level_ref_q4() != 0, "a reference after the first over");
	int16_t ref1 = fm_rx_level_ref_q4();

	// A soft talker, 18 dB under: up to the limit, within about a second
	db = run(25, 500, true, L);
	CHECK(db > 3 && db < 12, "a soft talker comes up gradually: %d after 0.5 s", db);
	db = run(50, 500, true, L);
	CHECK(db == 12, "a soft talker is turned up to +12: %d", db);
	run(60, 0, true, L);
	int16_t ref2 = fm_rx_level_ref_q4();
	CHECK(ref2 < ref1 && ref1 - ref2 > 16 * 3 && ref1 - ref2 < 16 * 6, "the reference moves a quarter way: %d to %d",
	      ref1, ref2);

	// A loud talker, 12 dB over the first: down at once
	db = run(1, 16000, true, L);
	CHECK(db <= -11, "a loud onset is taken down at its first block: %d", db);
	db = run(50, 16000, true, L);
	CHECK(db == -12, "a loud talker stays down: %d", db);
	run(60, 0, true, L);

	// One near the reference plays as is (the dead band)
	fm_rx_level_reset();
	run(100, 4000, true, L);
	run(60, 0, true, L);
	db = run(100, 4600, true, L);
	CHECK(db == 0, "a talker 1.2 dB over plays as is: %d", db);
	run(60, 0, true, L);
	db = run(100, 2000, true, L);
	CHECK(db >= 5 && db <= 7, "a talker 6 dB under comes up about 6: %d", db);
}

static void test_auto_up(void)
{
	const uint8_t U = DIGITAL_RX_AUTO_STEP;
	fm_rx_level_reset();
	run(100, 4000, true, U);
	run(60, 0, true, U);
	int8_t db = run(100, 16000, true, U);
	CHECK(db == 0, "Auto up never turns a talker down: %d", db);
	run(60, 0, true, U);
	db = run(100, 400, true, U);
	CHECK(db > 6, "Auto up turns a soft talker up: %d", db);
	// Never past full scale: a near full-scale peak gets no boost
	fm_rx_level_reset();
	run(100, 30000, true, U);
	run(60, 0, true, U);
	run(100, 30000, true, U);
	run(60, 0, true, U);
	db = run(100, 31000, true, U);
	CHECK(db == 0, "no boost past full scale: %d", db);
}

static void test_not_learned(void)
{
	const uint8_t L = DIGITAL_RX_AUTO_LEVEL_STEP;
	fm_rx_level_reset();
	run(100, 4000, true, L);
	run(60, 0, true, L);
	int16_t ref = fm_rx_level_ref_q4();
	// Loud noise with the squelch closed: no talker, the reference stays
	int8_t db = run(200, 30000, false, L);
	CHECK(db == 0 && fm_rx_level_ref_q4() == ref, "a closed squelch teaches nothing: %d, ref %d", db,
	      fm_rx_level_ref_q4());
	// A sub-audio tone alone (100 Hz at a usual level under voice) is a pause, not a talker
	int16_t b[N];
	for (unsigned i = 0; i < 200; i++) {
		tone(b, 100.0, 1500);
		db = fm_rx_level_block(b, true, L);
	}
	CHECK(db == 0 && fm_rx_level_ref_q4() == ref, "a CTCSS tone is not a talker: %d, ref %d", db, fm_rx_level_ref_q4());
	// An over on a toned repeater: words with 250 Hz under them, 15 dB down, and the tone alone between them. The
	// pauses don't count as a soft talker: the gain stays where the words put it
	fm_rx_level_reset();
	run(100, 4000, true, L);
	run(60, 0, true, L);
	ref = fm_rx_level_ref_q4();
	int8_t worst = 0;
	for (unsigned w = 0; w < 8; w++) {
		for (unsigned i = 0; i < 15; i++) {	// a word: 300 ms
			for (unsigned j = 0; j < N; j++, phase++)
				b[j] = (int16_t)lround(4000 * sin(2.0 * M_PI * 1000.0 * phase / 8000.0) +
						       700 * sin(2.0 * M_PI * 250.0 * phase / 8000.0));
			db = fm_rx_level_block(b, true, L);
		}
		for (unsigned i = 0; i < 15; i++) {	// the pause, tone only
			tone(b, 250.0, 700);
			db = fm_rx_level_block(b, true, L);
			if (db > worst)
				worst = db;
		}
	}
	CHECK(worst <= 1, "the tone between words isn't turned up: up to %d dB", worst);
	run(60, 0, true, L);
	ref = fm_rx_level_ref_q4();
	// A short over (a kerchunk) doesn't move the reference
	run(10, 500, true, L);
	run(60, 0, true, L);
	CHECK(fm_rx_level_ref_q4() == ref, "a kerchunk doesn't move the reference");
}

// The poll against a fake board path
static int uses, use_fails, db_calls;
static bool in_use, fail_use;
static int8_t last_db = 99;
static int amp_now = 500;

static bool f_use(bool on)
{
	uses++;
	if (on && fail_use) {
		use_fails++;
		return false;
	}
	in_use = on;
	return true;
}

static uint16_t f_read(int16_t *b, uint16_t max)
{
	if (!in_use)
		return 0;
	uint16_t n = max < 200 ? max : 200;	// 25 ms at 8 kHz
	for (uint16_t i = 0; i < n; i++, phase++)
		b[i] = (int16_t)lround(amp_now * sin(2.0 * M_PI * 1000.0 * phase / 8000.0));
	return n;
}

static int reads_left;
static uint16_t f_read_poll(int16_t *b, uint16_t max)
{
	if (reads_left <= 0)
		return 0;
	reads_left--;
	return f_read(b, max);
}

static void f_db(int8_t db)
{
	db_calls++;
	last_db = db;
}

static void test_poll(void)
{
	hal_radio_t r = { 0 };
	r.fm_level_use = f_use;
	r.fm_level_read = f_read_poll;
	r.fm_level_db = f_db;
	fm_rx_level_reset();

	// The setting off: nothing starts
	digital_rx_trim_set(0);
	reads_left = 1;
	fm_rx_level_poll(&r, true, true, 0);
	CHECK(uses == 0 && !in_use, "off: no path");

	// A fixed level: the path starts and the gain is set once
	digital_rx_trim_set(4);
	uint32_t t = 0;
	for (int i = 0; i < 4; i++, t += 25) {
		reads_left = 1;
		fm_rx_level_poll(&r, true, true, t);
	}
	CHECK(in_use && uses == 1 && last_db == 6 && db_calls == 1, "fixed +6: path on, set once (%d uses, %d sets, %d dB)",
	      uses, db_calls, last_db);

	// Leaving FM: back to 0 dB, then the path stops
	reads_left = 1;
	fm_rx_level_poll(&r, false, false, t);
	CHECK(!in_use && last_db == 0 && uses == 2, "leaving: 0 dB and the path off");

	// A path that won't start is tried again after a second, not every poll
	fail_use = true;
	digital_rx_trim_set(DIGITAL_RX_AUTO_LEVEL_STEP);
	for (int i = 0; i < 40; i++, t += 25) {	// one second
		reads_left = 1;
		fm_rx_level_poll(&r, true, true, t);
	}
	CHECK(use_fails == 1, "one try in the first second: %d", use_fails);
	for (int i = 0; i < 4; i++, t += 25) {
		reads_left = 1;
		fm_rx_level_poll(&r, true, true, t);
	}
	CHECK(use_fails == 2, "tried again after it: %d", use_fails);
	fail_use = false;
	for (int i = 0; i < 44; i++, t += 25) {
		reads_left = 1;
		fm_rx_level_poll(&r, true, true, t);
	}
	CHECK(in_use, "started once it can");
	fm_rx_level_poll(&r, false, false, t);
	digital_rx_trim_set(0);
}

int main(void)
{
	test_fixed();
	test_auto_level();
	test_auto_up();
	test_not_learned();
	test_poll();
	if (failures) {
		printf("fmRxLevelTest: %d checks, %d failures\n", checks, failures);
		return 1;
	}
	printf("fmRxLevelTest: %d checks passed\n", checks);
	return 0;
}
