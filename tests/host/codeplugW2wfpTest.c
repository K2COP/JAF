// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 K2COP (JAF changes)
// JAF: the codeplug read and written with radioworks numbering (CONFIG_CODEPLUG_W2WFP, core/codeplug/codeplug_modes.h)
// on a simulated NOR flash: tags as KE0TSE's / MM COMTECH's CPS stores them for the DM-32UV (D-STAR 9 with a 24-byte
// route block, AES 6, Capacity Plus 5) read as the radio's own kinds; what the radio writes goes back in those numbers;
// the D-STAR radio-wide record at its stored number; system types 6, 5 and an old misnumbered AES 5
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "codeplug/codeplug.h"
#include "codeplug/codeplug_kv.h"
#include "codeplug/codeplug_tag.h"
#include "codeplug/codeplug_records.h"
#include "dstar/dstar_codeplug.h"
#include "storage/storage.h"
#include "sim/sim_flash.h"

#if !CONFIG_CODEPLUG_W2WFP || !CONFIG_DSTAR
#error "built with CONFIG_CODEPLUG_W2WFP=1 and CONFIG_DSTAR=1"
#endif

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

void storage_lock(void) {}
void storage_unlock(void) {}
bool radio_dstar_fits(void) { return true; }

#define FLASH_SIZE	0x200000u

static const hal_flash_map_t map = {
	.settings_addr = 0x11000u, .settings_size = 0x8000u, .journal_addr = 0x19000u,
	.openfw_eeprom = 0, .openfw_flash = 0x20000u, .openfw_end = FLASH_SIZE,
	.calibration_addr = 0x10000u, .calibration_size = 0x200u,
};

static band_t bands[] = { { 136000000, 174000000, true }, { 400000000, 900000000, true } };

const board_t board = { .name = "test", .bands = bands, .band_count = 2, .power_count = 9, .flash = &sim_flash };

static void fresh(void)
{
	sim_flash_create(FLASH_SIZE, &map);
	CHECK(storage_init());
	codeplug_init();
}

static channel_t make(const char *name, uint32_t rx, uint32_t tx)
{
	channel_t c;
	memset(&c, 0, sizeof c);
	strncpy(c.name, name, CODEPLUG_NAME_LEN);
	c.rx_hz = rx;
	c.tx_hz = tx;
	c.mode = RADIO_MODE_DMR;	// the safe stand-in the CPS writes: DMR, receive only
	c.rx_only = true;
	c.power = CODEPLUG_POWER_DEFAULT;
	c.color_code = 1;
	c.timeslot = 1;
	c.system = CODEPLUG_SYSTEM_NONE;
	return c;
}

// A tag as the CPS stores it: kind as stored, no system, transmit allowed, params
static void raw_tag(uint16_t number, const char *name, uint8_t kind, uint8_t system, const void *params, size_t n)
{
	uint8_t v[64];
	v[0] = kind;
	v[1] = system;
	uint16_t check = codeplug_name_check(name);
	v[2] = (uint8_t)check;
	v[3] = (uint8_t)(check >> 8);
	v[4] = CODEPLUG_TAG_TX;
	memcpy(&v[CODEPLUG_TAG_HDR], params, n);
	CHECK(codeplug_kv_set((uint16_t)(CODEPLUG_KEY_CH_TAG + number - 1), v, (uint16_t)(CODEPLUG_TAG_HDR + n)));
}

static void test_numbers(void)
{
	CHECK(codeplug_kind_from_wire(9) == CODEPLUG_KIND_DSTAR && codeplug_kind_to_wire(CODEPLUG_KIND_DSTAR) == 9);
	CHECK(codeplug_kind_from_wire(6) == CODEPLUG_KIND_DMR_AES && codeplug_kind_to_wire(CODEPLUG_KIND_DMR_AES) == 6);
	CHECK(codeplug_kind_from_wire(5) == CODEPLUG_KIND_CAPPLUS && codeplug_kind_to_wire(CODEPLUG_KIND_CAPPLUS) == 5);
	CHECK(!codeplug_kind_built(CODEPLUG_KIND_CAPPLUS) && strcmp(codeplug_kind_name(CODEPLUG_KIND_CAPPLUS), "?") == 0);
	// The kinds both numberings share pass through
	static const uint8_t same[] = { 1, 2, 3, 4, 103 };
	for (unsigned i = 0; i < sizeof same; i++)
		CHECK(codeplug_kind_from_wire(same[i]) == same[i] && codeplug_kind_to_wire(same[i]) == same[i]);
	CHECK(codeplug_systype_from_wire(6, 1) == CODEPLUG_SYSTYPE_DMR_AES && codeplug_systype_to_wire(CODEPLUG_SYSTYPE_DMR_AES) == 6);
	CHECK(codeplug_systype_from_wire(5, 1) == CODEPLUG_SYSTYPE_DMR_AES);	// an AES block (1 octet) an old editor numbered 5
	CHECK(codeplug_systype_from_wire(5, 8) == CODEPLUG_KIND_CAPPLUS && codeplug_systype_to_wire(CODEPLUG_KIND_CAPPLUS) == 5);
	CHECK(codeplug_systype_from_wire(3, 8) == CODEPLUG_SYSTYPE_P25_TRUNK && codeplug_systype_from_wire(4, 8) == 4);
}

static void test_cps_dstar(void)
{
	fresh();
	// MM COMTECH's CPS: URCALL, RPT1, RPT2, 24 bytes, no flags byte
	channel_t c = make("DV Rpt", 439412500, 431812500);
	CHECK(codeplug_set_channel(10, &c));
	raw_tag(10, "DV Rpt", 9, CODEPLUG_SYSTEM_NONE, "CQCQCQ  N0ABC  BN0ABC  G", 24);
	CHECK(codeplug_channel(10, &c) && c.kind == CODEPLUG_KIND_DSTAR && !c.rx_only);
	CHECK(codeplug_kind_built(c.kind));
	dstar_chan_t got;
	CHECK(dstar_chan_load(10, &c, &got));
	CHECK(memcmp(got.ur, "CQCQCQ  ", 8) == 0 && memcmp(got.rpt1, "N0ABC  B", 8) == 0 && memcmp(got.rpt2, "N0ABC  G", 8) == 0);
	CHECK(got.flags == 0);	// no flags byte: radio_dstar.c sends via a repeater because RPT1 names one

	// Its simplex form: an empty block, calling CQ direct
	channel_t s = make("DV Simplex", 438625000, 438625000);
	CHECK(codeplug_set_channel(11, &s));
	raw_tag(11, "DV Simplex", 9, CODEPLUG_SYSTEM_NONE, "", 0);
	CHECK(codeplug_channel(11, &s) && s.kind == CODEPLUG_KIND_DSTAR && dstar_chan_load(11, &s, &got));
	CHECK(memcmp(got.ur, DSTAR_CP_UR_CQ, 8) == 0 && memcmp(got.rpt1, "        ", 8) == 0);

	// A gateway command the CPS stored in the eighth place stays there
	channel_t e = make("Echo", 438625000, 438625000);
	CHECK(codeplug_set_channel(12, &e));
	raw_tag(12, "Echo", 9, CODEPLUG_SYSTEM_NONE, "       EN0ABC  BN0ABC  G", 24);
	CHECK(codeplug_channel(12, &e) && dstar_chan_load(12, &e, &got) && memcmp(got.ur, "       E", 8) == 0);

	// A channel the radio's own editor writes goes back as kind 9 for the CPS to read
	dstar_chan_t dc = got;
	CHECK(dstar_chan_write(12, "Echo", &dc, true));
	uint8_t v[64];
	int n = codeplug_kv_get((uint16_t)(CODEPLUG_KEY_CH_TAG + 12 - 1), v, sizeof v);
	CHECK(n >= (int)(CODEPLUG_TAG_HDR + 24) && v[0] == 9 && memcmp(&v[CODEPLUG_TAG_HDR], "       EN0ABC  BN0ABC  G", 24) == 0);
	CHECK(codeplug_channel(12, &e) && e.kind == CODEPLUG_KIND_DSTAR);

	// The radio-wide record (Settings > My radio > D-STAR callsign) at 0x0A00 + 9
	CHECK(codeplug_kv_set((uint16_t)(CODEPLUG_KEY_MODE_SET + 9), (const uint8_t *)"N0ABC   ", 8));
	dstar_station_t st;
	CHECK(dstar_station_load(&st) && memcmp(st.my, "N0ABC   ", 8) == 0);
}

static void test_cps_other_kinds(void)
{
	fresh();
	// Kind 6 from the CPS is AES, never D-STAR
	channel_t a = make("AES Ops", 453100000, 458100000);
	CHECK(codeplug_set_channel(20, &a));
	raw_tag(20, "AES Ops", 6, CODEPLUG_SYSTEM_NONE, "\x25\x01\x00", 3);
	CHECK(codeplug_channel(20, &a) && a.kind == CODEPLUG_KIND_DMR_AES);
	dstar_chan_t got;
	CHECK(!dstar_chan_load(20, &a, &got));

	// Kind 5 is Capacity Plus: unknown here, parked, its tag kept as stored
	channel_t cp = make("CapPlus", 453200000, 458200000);
	CHECK(codeplug_set_channel(21, &cp));
	raw_tag(21, "CapPlus", 5, CODEPLUG_SYSTEM_NONE, "\x01\x02\x03\x04", 4);
	CHECK(codeplug_channel(21, &cp) && cp.kind == CODEPLUG_KIND_CAPPLUS && !codeplug_kind_built(cp.kind));
	uint8_t v[32];
	CHECK(codeplug_kv_get((uint16_t)(CODEPLUG_KEY_CH_TAG + 21 - 1), v, sizeof v) == (int)CODEPLUG_TAG_HDR + 4 && v[0] == 5);

	// The kinds both share: P25 is still 2
	channel_t p = make("P25 Ops", 453100000, 458100000);
	CHECK(codeplug_set_channel(22, &p));
	raw_tag(22, "P25 Ops", 2, CODEPLUG_SYSTEM_NONE, "", 0);
	CHECK(codeplug_channel(22, &p) && p.kind == CODEPLUG_KIND_P25);
}

static void test_cps_systems(void)
{
	fresh();
	uint8_t r[CODEPLUG_SYS_HDR + 8];
	memset(r, 0, sizeof r);
	memcpy(&r[12], "Sys", 3);
	uint8_t block[CODEPLUG_SYS_HDR + 16];	// the reader takes the header into it too
	codeplug_system_t s;

	r[0] = 6;	// AES there
	CHECK(codeplug_kv_set((uint16_t)(CODEPLUG_KEY_SYSTEM + 1), r, CODEPLUG_SYS_HDR + 1));
	CHECK(codeplug_system(1, &s, block, 16) >= 0 && s.type == CODEPLUG_SYSTYPE_DMR_AES);
	r[0] = 5;	// an AES system an old editor numbered 5: a one-octet block
	CHECK(codeplug_kv_set((uint16_t)(CODEPLUG_KEY_SYSTEM + 2), r, CODEPLUG_SYS_HDR + 1));
	CHECK(codeplug_system(2, &s, block, 16) >= 0 && s.type == CODEPLUG_SYSTYPE_DMR_AES);
	r[CODEPLUG_SYS_HDR] = 1;	// Capacity Plus: a version 1 block of at least 4 octets
	CHECK(codeplug_kv_set((uint16_t)(CODEPLUG_KEY_SYSTEM + 3), r, CODEPLUG_SYS_HDR + 8));
	CHECK(codeplug_system(3, &s, block, 16) >= 0 && s.type == CODEPLUG_KIND_CAPPLUS);
	CHECK(!codeplug_systype_built(s.type));
}

int main(void)
{
	test_numbers();
	test_cps_dstar();
	test_cps_other_kinds();
	test_cps_systems();
	sim_flash_free();
	if (failures) {
		printf("codeplugW2wfpTest: %d failure(s)\n", failures);
		return 1;
	}
	printf("codeplugW2wfpTest: all passed\n");
	return 0;
}
