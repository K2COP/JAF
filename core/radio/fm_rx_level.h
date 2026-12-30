// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// JAF: FM receive leveling (CONFIG_FM_RX_LEVEL; docs/spec/radio-features.md, FM receive level). The Digital RX level
// setting (digital_rx_trim.h) on FM: the board samples the FM audio it plays and the core turns the speaker gain of
// that audio up or down in dB. Fixed levels give their dB; Auto up and Auto level follow each talker against a
// reference learned from the overs heard, so a soft station comes up and a loud one comes down. Radio task only.
#ifndef RFOUNDRY_FM_RX_LEVEL_H
#define RFOUNDRY_FM_RX_LEVEL_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "hal_radio.h"

#define FM_RX_LEVEL_BLOCK	160u	// samples measured at a time: 20 ms at 8 kHz, as the digital leveler's blocks
#define FM_RX_LEVEL_MAX_DB	12	// the most Auto turns a talker up or down
#define FM_RX_LEVEL_RETRY_MS	1000u	// a sampling path that wouldn't start is tried again this often

#if CONFIG_FM_RX_LEVEL
// Every status poll. want: FM receive that the leveler serves (an FM channel or VFO the receiver plays, not
// transmitting, not AM or broadcast); open: its audio plays (the squelch open or Monitor). Starts and stops the board's
// sampling (hal_radio_t.fm_level_use), reads its samples and sets the gain (fm_level_db) when it changes
void fm_rx_level_poll(const hal_radio_t *radio, bool want, bool open, uint32_t now_ms);

// One block of FM receive audio at the setting's stored step (digital_rx_trim.h): the gain in dB for the speaker.
// The poll's own; for tests
int8_t fm_rx_level_block(const int16_t *pcm, bool open, uint8_t step);
// Back to the start: no reference, no talker (tests)
void fm_rx_level_reset(void);
// The gain applied now, dB, and the learned reference, in 1/16 dB of the measured level (0: none yet). For tests and
// diagnostics
int8_t fm_rx_level_db(void);
int16_t fm_rx_level_ref_q4(void);
#endif
#endif
