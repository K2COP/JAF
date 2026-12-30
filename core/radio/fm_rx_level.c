// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// JAF: FM receive leveling (fm_rx_level.h). The level is worked in 1/16 dB of the mean |sample| of each 20 ms block,
// after a 4th-order high-pass at 300 Hz (100 Hz down 38 dB, 250 Hz 7 dB), so a sub-audio tone (CTCSS, DCS) isn't
// voice; a block 20 dB under the talker is a pause between words, the tone and the hiss under it.
//
// The FM audio's level for a normally modulated station isn't known on every board, so Auto has no fixed target. It
// learns one: the first talker plays as without leveling, and at the end of each over the reference moves a quarter
// of the way to that over's level. A talker under the reference is turned up, one over it down, up to 12 dB either
// way. Auto level leaves a talker within 2 dB of the reference alone; Auto up only turns up. As in the digital
// leveler: a louder block takes the gain down at once, the gain rises slowly, a block's peak is never pushed past full
// scale, and a second without a voice ends the talker's turn.
#include "radio/fm_rx_level.h"

#if CONFIG_FM_RX_LEVEL
#include <stddef.h>
#include "radio/digital_rx_trim.h"

#define Q4(db)		((db) * 16)
#define PAUSE_UNDER	Q4(20)	// a block this far under the talker is a pause between words
#define GATE		256u	// a block whose peak is under this (-42 dBFS) is a pause
#define QUIET_RESET	50u	// blocks: a second of pause ends the talker's turn
#define OVER_MIN	25u	// blocks: an over shorter than half a second doesn't move the reference
#define DEAD_BAND	Q4(2)	// Auto level: a talker within this of the reference plays as is
#define REF_SHIFT	2	// the reference moves 1/4 of the way to each over's level
#define UP_SHIFT	3	// the gain closes 1/8 of the way to its aim per block when it rises

// The high-pass: two Butterworth sections (Q 0.54 and 1.31) at 300 Hz, 8 kHz, Q14: b0 b1 b2 a1 a2
static const int16_t hp_c[2][5] = { { 13291, -26582, 13291, -26210, 10571 }, { 14833, -29665, 14833, -29250, 13697 } };

static struct {
	int32_t x[2][2], y[2][2];	// each section's last two inputs and outputs
	int32_t over_sum;	// the over's levels, summed per block
	uint16_t over_n;	// ... and how many blocks
	int16_t env;		// the talker's level (1/16 dB), 0 = no talker yet
	int16_t ref;		// the reference (1/16 dB), 0 = none yet
	int16_t gain;		// the gain now (1/16 dB)
	uint8_t quiet;		// blocks in a row without a voice, up to QUIET_RESET
	uint8_t seen;		// the step the last block saw: a change starts over
} f;

static bool running, retry_wait;
static uint32_t retry_ms;
static int8_t applied;
static int16_t buf[FM_RX_LEVEL_BLOCK];
static uint16_t fill;

// 20 log10(x) in 1/16 dB, from the leading bit (96.33 a bit) and the next four
static int16_t level_q4(uint32_t x)
{
	static const uint8_t frac[16] = { 0, 8, 16, 24, 31, 38, 44, 50, 56, 62, 67, 73, 78, 83, 87, 92 };
	if (x == 0)
		return 0;
	unsigned n = 31u - (unsigned)__builtin_clz(x);
	unsigned top = n >= 4 ? (x >> (n - 4)) & 15u : (x << (4 - n)) & 15u;
	return (int16_t)((n * 9633u + 50u) / 100u + frac[top]);
}

void fm_rx_level_reset(void)
{
	f = (__typeof__(f)){ 0 };
	applied = 0;
}

static void talker_end(void)
{
	if (f.over_n >= OVER_MIN) {
		int16_t over = (int16_t)(f.over_sum / f.over_n);
		f.ref = f.ref == 0 ? over : (int16_t)(f.ref + ((over - f.ref) >> REF_SHIFT));
		if (f.ref == 0)
			f.ref = 1;
	}
	f.env = 0;
	f.gain = 0;
	f.over_sum = 0;
	f.over_n = 0;
}

static int8_t round_db(int16_t q4)
{
	return (int8_t)(q4 >= 0 ? (q4 + 8) / 16 : -((-q4 + 8) / 16));
}

int8_t fm_rx_level_block(const int16_t *pcm, bool open, uint8_t step)
{
	step = digital_rx_trim_step(step);
	if (step != f.seen) {
		f = (__typeof__(f)){ 0 };
		f.seen = step;
	}
	if (step == 0)
		return 0;
	if (step != DIGITAL_RX_AUTO_STEP && step != DIGITAL_RX_AUTO_LEVEL_STEP)
		return digital_rx_trim_db(step);	// a fixed level: its dB, whatever the talker

	uint32_t peak = 0, sum = 0;
	for (unsigned i = 0; i < FM_RX_LEVEL_BLOCK; i++) {
		int32_t v = pcm[i];
		for (unsigned k = 0; k < 2; k++) {
			const int16_t *c = hp_c[k];
			// 64 bits: five full-scale products overflow 32
			int64_t acc = (int64_t)c[0] * v + (int64_t)c[1] * f.x[k][0] + (int64_t)c[2] * f.x[k][1] -
				      (int64_t)c[3] * f.y[k][0] - (int64_t)c[4] * f.y[k][1];
			int32_t y = (int32_t)(acc >> 14);
			f.x[k][1] = f.x[k][0];
			f.x[k][0] = v;
			f.y[k][1] = f.y[k][0];
			f.y[k][0] = y;
			v = y;
		}
		uint32_t m = (uint32_t)(v < 0 ? -v : v);
		if (m > peak)
			peak = m;
		sum += m;
	}
	uint32_t mean = sum / FM_RX_LEVEL_BLOCK;
	int16_t l = level_q4(mean ? mean : 1u);
	if (!open || peak < GATE || (f.env != 0 && l < f.env - PAUSE_UNDER)) {
		if (f.quiet < QUIET_RESET)
			f.quiet++;
		if (f.quiet == QUIET_RESET && f.env != 0)
			talker_end();
		return round_db(f.gain);
	}
	f.quiet = 0;
	if (f.env == 0 || l > f.env) {
		f.env = (int16_t)(f.env == 0 ? l : f.env + ((l - f.env + 1) >> 1));
	} else {
		int16_t fall = (int16_t)((f.env - l) >> 4);
		f.env = (int16_t)(f.env - (fall ? fall : 1));
	}
	if (f.over_n < 3000u) {
		f.over_sum += f.env;
		f.over_n++;
	}

	// The aim: the reference less the talker's level (a block louder than the talker so far counts at its own)
	int16_t ref = f.ref != 0 ? f.ref : f.env;
	int16_t at = l > f.env ? l : f.env;
	int32_t want = ref - at;
	if (want > Q4(FM_RX_LEVEL_MAX_DB))
		want = Q4(FM_RX_LEVEL_MAX_DB);
	if (want < -Q4(FM_RX_LEVEL_MAX_DB))
		want = -Q4(FM_RX_LEVEL_MAX_DB);
	if (step == DIGITAL_RX_AUTO_LEVEL_STEP) {
		if (want > -DEAD_BAND && want < DEAD_BAND)
			want = 0;
	} else if (want < 0) {
		want = 0;	// Auto up never turns a talker down
	}
	// Never past full scale on this block's peak
	int32_t room = level_q4(32767u) - level_q4(peak);
	if (want > 0 && want > room)
		want = room < 0 ? 0 : room;

	if (want < f.gain) {
		f.gain = (int16_t)want;
	} else {
		int32_t up = (want - f.gain) >> UP_SHIFT;
		f.gain = (int16_t)(f.gain + (up ? up : (want > f.gain)));
	}
	return round_db(f.gain);
}

int8_t fm_rx_level_db(void)
{
	return applied;
}

int16_t fm_rx_level_ref_q4(void)
{
	return f.ref;
}

void fm_rx_level_poll(const hal_radio_t *radio, bool want, bool open, uint32_t now_ms)
{
	if (radio == NULL || radio->fm_level_use == NULL || radio->fm_level_read == NULL || radio->fm_level_db == NULL)
		return;
	uint8_t step = digital_rx_trim_get();
	want = want && digital_rx_trim_step(step) != 0;
	if (!want) {
		retry_wait = false;
		if (running) {
			radio->fm_level_db(0);
			applied = 0;
			radio->fm_level_use(false);
			running = false;
		}
		return;
	}
	if (!running) {
		if (retry_wait && (int32_t)(now_ms - retry_ms) < 0)
			return;
		running = radio->fm_level_use(true);
		retry_wait = !running;
		retry_ms = now_ms + FM_RX_LEVEL_RETRY_MS;
		if (!running)
			return;
		fill = 0;
	}
	uint16_t n;
	while ((n = radio->fm_level_read(&buf[fill], (uint16_t)(FM_RX_LEVEL_BLOCK - fill))) != 0) {
		fill = (uint16_t)(fill + n);
		if (fill < FM_RX_LEVEL_BLOCK)
			continue;
		fill = 0;
		int8_t db = fm_rx_level_block(buf, open, step);
		if (db != applied) {
			radio->fm_level_db(db);
			applied = db;
		}
	}
}
#endif
