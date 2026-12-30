// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The registry of channel kinds and system types (docs/spec/channel-modes.md 4): the one list C reads. Each row is
// X(id, token, short name, built), where built is the condition of the code that runs it (a CONFIG_ expression, or one
// that also asks the board; 0 while that code is not in the tree). Ids are only appended and never reused; 0 and 0xFF
// are never ids. The editor's list (site/static/js/codeplug/modes.js) and the spec's tables hold the same rows:
// tools/check_modes.py checks them. The generic layer (codeplug_tag.c, codeplug_records.c) takes any id: a row only
// gives the name shown and whether the radio runs it
#ifndef RFOUNDRY_CODEPLUG_MODES_H
#define RFOUNDRY_CODEPLUG_MODES_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

// What runs P25 conventional: the build (CONFIG_P25) and a board whose air interface can receive it
// (core/radio/radio_p25.c; it asks the board's provider, no state)
#if CONFIG_P25
bool radio_p25_fits(void);
#define CODEPLUG_RUNS_P25	radio_p25_fits()
#else
#define CODEPLUG_RUNS_P25	0
#endif

// What runs NXDN conventional: the build (CONFIG_NXDN) and a board whose air interface carries it at either rate
// (core/radio/radio_nxdn.c)
#if CONFIG_NXDN
bool radio_nxdn_fits(void);
#define CODEPLUG_RUNS_NXDN	radio_nxdn_fits()
#else
#define CODEPLUG_RUNS_NXDN	0
#endif

// What runs YSF: the build (CONFIG_YSF) and a board whose air interface carries it (core/radio/radio_ysf.c)
#if CONFIG_YSF
bool radio_ysf_fits(void);
#define CODEPLUG_RUNS_YSF	radio_ysf_fits()
#else
#define CODEPLUG_RUNS_YSF	0
#endif

// What runs D-STAR DV: the build (CONFIG_DSTAR) and a board whose air interface carries it (core/radio/radio_dstar.c)
#if CONFIG_DSTAR
bool radio_dstar_fits(void);
#define CODEPLUG_RUNS_DSTAR	radio_dstar_fits()
#else
#define CODEPLUG_RUNS_DSTAR	0
#endif

// What receives dPMR: the build (CONFIG_DPMR, which needs NXDN's engine) and a board whose air interface takes the
// NXDN engine's dPMR mode
#if CONFIG_DPMR && CONFIG_NXDN
bool radio_dpmr_fits(void);
#define CODEPLUG_RUNS_DPMR	radio_dpmr_fits()
#else
#define CODEPLUG_RUNS_DPMR	0
#endif

// Channel kinds: the first byte of a channel tag
#define CODEPLUG_KINDS(X) \
	X(1, DMR_TRUNK, "T3", CONFIG_DMR_TRUNK)	/* DMR Tier III trunked (radio/radio_trunk.h) */ \
	X(2, P25, "P25", CODEPLUG_RUNS_P25)	/* P25 conventional: the radio core runs it (core/radio/radio_p25.c) */ \
	X(3, P25_TRUNK, "P25T", CONFIG_P25_TRUNK && CODEPLUG_RUNS_P25)	/* P25 trunked, receive only (radio_p25.c) */ \
	X(4, NXDN, "NXDN", CODEPLUG_RUNS_NXDN)	/* NXDN conventional: the radio core runs it (core/radio/radio_nxdn.c) */ \
	X(5, DMR_AES, "AES", CONFIG_DMR_AES) \
	X(6, DSTAR, "DV", CODEPLUG_RUNS_DSTAR)	/* D-STAR DV (core/radio/radio_dstar.c) */ \
	X(10, DPMR, "dPMR", CODEPLUG_RUNS_DPMR)	/* dPMR conventional voice, receive only (core/radio/radio_nxdn.c) */ \
	X(103, YSF, "YSF", CODEPLUG_RUNS_YSF)	/* 0x67: YSF DN (core/radio/radio_ysf.c) */

// System types: the first byte of a system record
#define CODEPLUG_SYSTEM_TYPES(X) \
	X(1, DMR_TRUNK, "T3", CONFIG_DMR_TRUNK)	/* a DMR Tier III system */ \
	X(3, P25_TRUNK, "P25T", CONFIG_P25_TRUNK)	/* a P25 trunked system (2 is reserved for a P25 conventional one) */ \
	X(4, NXDN, "NXDN", CODEPLUG_RUNS_NXDN) /* NXDN conventional identity and traffic keys */ \
	X(5, DMR_AES, "AES", CONFIG_DMR_AES)

// A test (or a build that adds a mode out of tree) may append rows of its own, defined before this header
#ifndef CODEPLUG_KINDS_EXTRA
#define CODEPLUG_KINDS_EXTRA(X)
#endif
#ifndef CODEPLUG_SYSTEM_TYPES_EXTRA
#define CODEPLUG_SYSTEM_TYPES_EXTRA(X)
#endif

// Whether this build reads the mode-scoped record families (codeplug_records.h): the OR of the build conditions of the
// modes that use them: P25, NXDN, YSF and D-STAR read their radio-wide records, Tier III its systems. A test defines it 1
#ifndef CODEPLUG_MODE_RECORDS
#define CODEPLUG_MODE_RECORDS	(CONFIG_P25 || CONFIG_NXDN || CONFIG_YSF || CONFIG_DSTAR || CONFIG_DMR_TRUNK || CONFIG_DMR_AES)
#endif

#define CODEPLUG_KIND_ENUM(id, token, name, built)	CODEPLUG_KIND_##token = id,
enum { CODEPLUG_KIND_NONE = 0, CODEPLUG_KINDS(CODEPLUG_KIND_ENUM) };
#undef CODEPLUG_KIND_ENUM
#define CODEPLUG_SYSTYPE_ENUM(id, token, name, built)	CODEPLUG_SYSTYPE_##token = id,
enum { CODEPLUG_SYSTYPE_NONE = 0, CODEPLUG_SYSTEM_TYPES(CODEPLUG_SYSTYPE_ENUM) };
#undef CODEPLUG_SYSTYPE_ENUM

// JAF: the numbers the codeplug stores. The ids above are the radio's own (RadioFoundry's, which every other part of
// the firmware uses); with CONFIG_CODEPLUG_W2WFP the stored ones are those of the radioworks images
// (KE0TSE's and MM COMTECH's CPS write them: its channelmodes.js numberingFor/wireId), so a codeplug made there
// reads right. Kinds: AES is 6 there and D-STAR 9; 5 is Capacity Plus, which this firmware doesn't run: it reads as
// CODEPLUG_KIND_CAPPLUS, unknown ("?"), and a tag rewritten in place goes back as 5. System types: AES is 6 and 5 is
// Capacity Plus, except a type 5 record with a block under 4 octets, an AES system an older editor numbered
// RadioFoundry's way (as channelmodes.js misnumberedAes). Off: stored and radio numbers are the same
#ifndef CONFIG_CODEPLUG_W2WFP
#define CONFIG_CODEPLUG_W2WFP	0
#endif
#define CODEPLUG_KIND_CAPPLUS	0xF5u	/* radioworks' Capacity Plus kind and type, as read: no row, never built */
#define CODEPLUG_W2_CAPPLUS	5u
#define CODEPLUG_W2_AES		6u
#define CODEPLUG_W2_DSTAR	9u

static inline uint8_t codeplug_kind_from_wire(uint8_t v)
{
#if CONFIG_CODEPLUG_W2WFP
	switch (v) {
	case CODEPLUG_W2_CAPPLUS: return CODEPLUG_KIND_CAPPLUS;
	case CODEPLUG_W2_AES: return CODEPLUG_KIND_DMR_AES;
	case CODEPLUG_W2_DSTAR: return CODEPLUG_KIND_DSTAR;
	default: return v;
	}
#else
	return v;
#endif
}

static inline uint8_t codeplug_kind_to_wire(uint8_t kind)
{
#if CONFIG_CODEPLUG_W2WFP
	switch (kind) {
	case CODEPLUG_KIND_CAPPLUS: return CODEPLUG_W2_CAPPLUS;
	case CODEPLUG_KIND_DMR_AES: return CODEPLUG_W2_AES;
	case CODEPLUG_KIND_DSTAR: return CODEPLUG_W2_DSTAR;
	default: return kind;
	}
#else
	return kind;
#endif
}

// A system record's stored type, its block block_len octets long
static inline uint8_t codeplug_systype_from_wire(uint8_t v, int block_len)
{
#if CONFIG_CODEPLUG_W2WFP
	if (v == CODEPLUG_W2_CAPPLUS) {
		return block_len < 4 ? (uint8_t)CODEPLUG_SYSTYPE_DMR_AES : (uint8_t)CODEPLUG_KIND_CAPPLUS;
	}
	return v == CODEPLUG_W2_AES ? (uint8_t)CODEPLUG_SYSTYPE_DMR_AES : v;
#else
	(void)block_len;
	return v;
#endif
}

static inline uint8_t codeplug_systype_to_wire(uint8_t type)
{
#if CONFIG_CODEPLUG_W2WFP
	return type == CODEPLUG_SYSTYPE_DMR_AES ? CODEPLUG_W2_AES : type == CODEPLUG_KIND_CAPPLUS ? CODEPLUG_W2_CAPPLUS : type;
#else
	return type;
#endif
}

// Whether this build runs a kind or a system type: false for 0, 0xFF and every id it doesn't know. The short name shown
// for one: "?" for an id this build doesn't know
#define CODEPLUG_REG_BUILT(id, token, name, built)	case id: return (built) != 0;
#define CODEPLUG_REG_NAME(id, token, name, built)	case id: return name;
static inline bool codeplug_kind_built(uint8_t kind)
{
	switch (kind) {
	CODEPLUG_KINDS(CODEPLUG_REG_BUILT)
	CODEPLUG_KINDS_EXTRA(CODEPLUG_REG_BUILT)
	default: return false;
	}
}

// A kind whose channel follows its system (a control channel, the grants): never a scan stop or a dual watch channel
static inline bool codeplug_kind_trunked(uint8_t kind)
{
	return kind == CODEPLUG_KIND_DMR_TRUNK || kind == CODEPLUG_KIND_P25_TRUNK;
}

static inline bool codeplug_systype_built(uint8_t type)
{
	switch (type) {
	CODEPLUG_SYSTEM_TYPES(CODEPLUG_REG_BUILT)
	CODEPLUG_SYSTEM_TYPES_EXTRA(CODEPLUG_REG_BUILT)
	default: return false;
	}
}

static inline const char *codeplug_kind_name(uint8_t kind)
{
	switch (kind) {
	CODEPLUG_KINDS(CODEPLUG_REG_NAME)
	CODEPLUG_KINDS_EXTRA(CODEPLUG_REG_NAME)
	default: return "?";
	}
}

static inline const char *codeplug_systype_name(uint8_t type)
{
	switch (type) {
	CODEPLUG_SYSTEM_TYPES(CODEPLUG_REG_NAME)
	CODEPLUG_SYSTEM_TYPES_EXTRA(CODEPLUG_REG_NAME)
	default: return "?";
	}
}
#undef CODEPLUG_REG_BUILT
#undef CODEPLUG_REG_NAME

#endif
