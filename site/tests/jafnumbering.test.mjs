// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 K2COP (JAF)
// JAF's stored numbering in the Codeplug Editor (static/js/codeplug/modes.js kindToWire and the rest): a JAF radio
// (CONFIG_CODEPLUG_W2WFP, core/codeplug/codeplug_modes.h) stores MM COMTECH's CPS numbers, AES 6 and D-STAR 9 with 5
// Capacity Plus, and keys a kind's radio-wide record by that number. JAF's site turns it on; RadioFoundry's numbers
// stay the editor's own ids. Run with node --test site/tests/ (site/tests/run.sh).

import { test, after } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

import { decodeArea, getValue, setValue, putArea } from "../static/js/codeplug/kv.js";
import { decode, encode, empty, newChannel, numberAll } from "../static/js/codeplug/model.js";
import { MODE_KEY, decodeTag, encodeTag, newSystem, setKind, decodeSystemRecord } from "../static/js/codeplug/channelmodes.js";
import { setWireNumbering, kindFromWire, kindToWire, typeFromWire, typeToWire, kindName, KIND_CAPPLUS } from "../static/js/codeplug/modes.js";

const area = (img) => decodeArea(img.bytes).entries;
after(() => setWireNumbering(false));

// the firmware's numbers, so the two stay in step
const HEADER = readFileSync(new URL("../../core/codeplug/codeplug_modes.h", import.meta.url), "utf8");
const W2 = Object.fromEntries(["CAPPLUS", "AES", "DSTAR"].map((n) => [n, Number(HEADER.match(new RegExp(`#define CODEPLUG_W2_${n}\\s+(\\d+)u`))[1])]));

test("the stored numbers are the firmware's (codeplug_modes.h CODEPLUG_W2_*)", () => {
	assert.deepEqual(W2, { CAPPLUS: 5, AES: 6, DSTAR: 9 });
	setWireNumbering(true);
	assert.equal(kindToWire(5), W2.AES);
	assert.equal(kindToWire(6), W2.DSTAR);
	assert.equal(kindFromWire(W2.AES), 5);
	assert.equal(kindFromWire(W2.DSTAR), 6);
	assert.equal(kindFromWire(W2.CAPPLUS), KIND_CAPPLUS);
	for (const k of [1, 2, 3, 4, 10, 103]) assert.equal(kindFromWire(kindToWire(k)), k, `kind ${k} is stored as itself`);
	assert.equal(typeToWire(5), W2.AES);
	assert.equal(typeFromWire(W2.AES, 4), 5);
	assert.equal(typeFromWire(W2.CAPPLUS, 8), KIND_CAPPLUS, "Capacity Plus");
	assert.equal(typeFromWire(W2.CAPPLUS, 1), 5, "an AES system an older editor numbered RadioFoundry's way");
	setWireNumbering(false);
	assert.equal(kindToWire(5), 5, "off: stored and editor numbers are the same");
	assert.equal(kindFromWire(9), 9);
});

test("a D-STAR channel is stored as kind 9, its radio-wide record under 0x0A09", () => {
	setWireNumbering(true);
	const m = empty(), c = newChannel({ name: "DV Rpt", rxHz: 439412500, txHz: 431812500, rxOnly: false });
	m.channels.push(c);
	numberAll(m);
	setKind(m, c, 6);
	m.modeSettings[6] = { my: "N0CALL", suffix: "MOBL", msg: "Hello" };
	const img = encode(m), e = area(img);
	assert.equal(getValue(e, MODE_KEY.tag + c.number - 1)[0], W2.DSTAR);
	assert.ok(getValue(e, MODE_KEY.setting + W2.DSTAR), "the station record is keyed by the stored number");
	assert.equal(getValue(e, MODE_KEY.setting + 6), null, "not by the editor's id");
	const d = decode(img);
	assert.equal(d.channels[0].kind, 6);
	assert.deepEqual(d.modeSettings[6], { my: "N0CALL", suffix: "MOBL", msg: "Hello" });
	assert.deepEqual(encode(d).bytes, img.bytes, "unedited, byte for byte");
	setWireNumbering(false);
});

test("an AES channel and its system are stored as 6", () => {
	setWireNumbering(true);
	const m = empty(), c = newChannel({ name: "Voice" });
	m.channels.push(c);
	m.systems.push(newSystem(m, 5, "North"));
	numberAll(m);
	setKind(m, c, 5);
	const img = encode(m), e = area(img);
	assert.equal(getValue(e, MODE_KEY.tag + c.number - 1)[0], W2.AES);
	assert.equal(getValue(e, MODE_KEY.system + 0)[0], W2.AES);
	assert.equal(decodeSystemRecord(getValue(e, MODE_KEY.system + 0)).type, 5);
	const d = decode(img);
	assert.equal(d.channels[0].kind, 5);
	assert.equal(d.systems[0].type, 5);
	setWireNumbering(false);
});

test("a Capacity Plus tag from MM COMTECH's CPS reads as unknown and is written back as it was", () => {
	setWireNumbering(true);
	const m = empty(), c = newChannel({ name: "CapPlus", rxHz: 451000000, txHz: 456000000, rxOnly: false });
	m.channels.push(c);
	numberAll(m);
	setKind(m, c, 6);
	const img = encode(m);
	const key = MODE_KEY.tag + c.number - 1;
	const stored = getValue(area(img), key).slice();
	stored[0] = W2.CAPPLUS;
	putArea(img.bytes, setValue(area(img), key, stored));
	assert.equal(decodeTag(stored).kind, KIND_CAPPLUS);
	assert.equal(kindName(KIND_CAPPLUS), "?");
	assert.equal(encodeTag(decodeTag(stored))[0], W2.CAPPLUS);
	const d = decode(img);
	assert.deepEqual([...getValue(area(encode(d)), key)], [...stored], "kept as stored");
	setWireNumbering(false);
});
