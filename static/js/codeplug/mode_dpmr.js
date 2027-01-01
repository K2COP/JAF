// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The dPMR mode module of the Codeplug Editor (docs/spec/nxdn.md 11): kind 10 on the channel-mode layer
// (channelmodes.js). A dPMR channel is receive only and has no settings of its own: no block, no system type, no
// contacts. Its frequency is the base record's RX; the radio never transmits on it, so a new one is made receive only.

export const dpmrKind = {
	id: 10,
	feature: "DPMR",
	systemType: null,
	contacts: false,
	ownFreqs: true,
	defaultTx: false,
	recordFields: [],
	flags: {},
	newParams: () => ({}),
	decode: () => ({}),
	encode: (p, prev) => prev ?? new Uint8Array(0),
	fields: () => [],
	encryptsTx: () => false,
	validate() {},
};
