// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Joseph Bay (KE0TSE)
// Copyright (c) 2026 K2COP (JAF changes)
// JAF Pro dual watch (Settings > Display > Dual watch style), after KE0TSE's Modern Pro for MM ComTech
// (https://github.com/KE0TSE/radioworks, core/ui/dual_pro.inc, MIT): a navy screen, white text, blue for the selected
// channel, tan for RX, red for TX. A strip with the clock and battery, the two channels as cards, the LAST HEARD
// list under them, and a caller card over everything while a call comes in, for three seconds after it (LAST CALL) and
// while transmitting. Changed for JAF: drawn from the dual watch state RadioFoundry keeps (ui_dual.c), so the caller
// card needs no state of its own; no tactical themes, Duty, Pro 2.0 or classic overlay. Included by ui_screens.c
// inside CONFIG_DUAL_WATCH, built with CONFIG_DUAL_PRO. On a 240x320-class screen the caller card
// fills the screen, with a DMR caller's callsign, name, ID and location first, after KE0TSE's full-screen caller cards
// (radioworks 3ec86e222, MIT: pro_title_font and pro_location are his), drawn in JAF Pro's colors

#define PRO_BG RGB565(2, 9, 22)
#define PRO_PANEL RGB565(7, 23, 45)
#define PRO_BAR RGB565(15, 40, 71)
#define PRO_LINE RGB565(56, 83, 117)
#define PRO_BLUE RGB565(16, 155, 255)
#define PRO_TEXT RGB565(248, 252, 255)
#define PRO_SOFT RGB565(164, 186, 208)
// RX and the caller: Bubble Tan's tan, with its charcoal for text on it (lyra XE1POC's DM32-nxdn-p25, core/ui/custom_ui.inc,
// MIT), in place of Modern Pro's green
#define PRO_RX RGB565(201, 191, 159)
#define PRO_RX_INK RGB565(58, 58, 57)
#define PRO_TX RGB565(255, 106, 111)

// How long the caller card stays after a call, as LAST CALL
#define PRO_HOLD_MS 3000u

static uint8_t dual_style;	// UI_DUAL_STYLE_*

void ui_dual_style_set(uint8_t style)
{
	dual_style = style < UI_DUAL_STYLE_COUNT ? style : UI_DUAL_STYLE_PRO;
}

// A box with rounded corners: edge around inside
static void pro_box(int x, int y, int w, int h, int r, color_t edge, color_t inside)
{
	for (int i = 0; i < h; i++) {
		int n = i < h - 1 - i ? i : h - 1 - i;
		int inset = n < r ? r - n : 0;
		int width = w - 2 * inset;
		gfx_hline(x + inset, y + i, width, edge);
		if (n)
			gfx_hline(x + inset + 1, y + i, width - 2, inside);
	}
}

// s in the box x, y, w, h (align -1 left, 0 center, 1 right): a smaller font when it doesn't fit, then shortened
static void pro_text(const font_t *f, int x, int y, int w, int h, const char *s, int align, color_t c)
{
	if (w <= 0 || !s || !*s)
		return;
	const font_t *sizes[] = { ui_layout.medium, ui_layout.small, ui_layout.tiny, &font_aa_6x12, &font_5x8 };
	for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0] && gfx_text_width(f, s) > w; i++)
		if (sizes[i]->h <= h && sizes[i]->w < f->w)
			f = sizes[i];
	char fit[64];
	gfx_text_fit(f, s, w, fit, sizeof fit);
	int extra = w - gfx_text_width(f, fit);
	gfx_text(f, x + (align < 0 ? 0 : align ? extra : extra / 2), y + (h - f->h) / 2, fit, c);
}

// Ten bars for a signal of dbm (0: none)
static void pro_meter(int x, int y, int w, int h, int dbm, color_t c)
{
	int n = dbm < 0 ? (dbm + 130) / 6 : 0;
	for (int i = 0; i < 10; i++)
		gfx_fill(x + i * w / 10, y, w / 10 - 1, h, i < n ? c : PRO_LINE);
}

static void pro_freq(char *out, size_t len, const char *prefix, uint32_t hz)
{
	sbuf_t b;
	sb_init(&b, out, len);
	sb_str(&b, prefix);
	if (!hz) {
		sb_str(&b, "--");
		return;
	}
	sb_u32(&b, hz / 1000000u, 1);
	sb_chr(&b, '.');
	sb_u32(&b, hz / 100u % 10000u, 4);
	if (hz % 100u)
		sb_u32(&b, hz % 100u, 2);
}

// A pane's bottom row: the slot and color code (or the tone, the NAC) and the talk group
static void pro_row_text(const ui_dual_pane_t *p, char *out, size_t len)
{
	sbuf_t b;
	sb_init(&b, out, len);
	sb_str(&b, p->detail);
	if (p->target[0]) {
		if (p->detail[0])
			sb_chr(&b, ' ');
		sb_str(&b, p->target);
	}
}

// The status strip: the clock (GPS time, Z) or DUAL, the name, the battery. Anything that needs the full strip
// (lock, unread messages, a low battery, transmitting) gets the standard one
static void pro_strip(const radio_view_t *v, const ui_state_t *s, int h)
{
	int w = gfx_width();
	const font_t *f = h >= 18 ? &font_aa_8x16 : &font_5x8;
	if (s->locked || s->unread || s->no_battery || s->battery_pct <= 15 || v->state == RS_TX) {
		ui_draw_top(v, s, NULL, NULL);
		return;
	}
	gfx_fill(0, 0, w, h - 1, PRO_PANEL);
	char buf[16];
	sbuf_t b;
	sb_init(&b, buf, sizeof buf);
#if CONFIG_GPS
	ui_position_t pos;
	if (s->gps >= UI_GPS_SEARCH && ui_svc_position(&pos) && pos.utc_hms != 0xffffffffu) {
		uint32_t mins = pos.utc_hms / 10000u * 60u + pos.utc_hms / 100u % 100u;
		sb_u32(&b, mins / 60u % 24u, 2);
		sb_chr(&b, ':');
		sb_u32(&b, mins % 60u, 2);
		sb_chr(&b, 'Z');
	} else
#endif
	{
		sb_str(&b, "DUAL");
	}
	pro_text(f, 4, 0, 6 * f->w, h, buf, -1, PRO_TEXT);
	pro_text(f, 0, 0, w, h, "JAF", 0, PRO_TEXT);
	sb_init(&b, buf, sizeof buf);
	sb_u32(&b, s->battery_pct, 1);
	sb_chr(&b, '%');
	int x = w - 3 - gfx_text_width(f, buf);
	pro_text(f, x, 0, w - x, h, buf, -1, PRO_TEXT);
	int bw = 2 * f->w, bh = f->h / 2 + 1;
	x -= bw + 4;
	gfx_icon_battery(x, (h - bh) / 2, bw, bh, s->battery_pct, PRO_TEXT, PRO_TEXT);
#if CONFIG_GPS
	if (s->gps != UI_GPS_NONE && h >= 18) {
		const gps_glyph_t *g = gps_glyph(bh);
		gps_icon(x - g->w - 3, (h - g->h) / 2, g, s->gps, PRO_TEXT);
	}
#endif
}

// Channel i's card: A or B, the mode, power and state, the name, RX and TX frequencies, the detail and the signal.
// dim: the caller card is over it
static void pro_pane(const ui_state_t *s, int i, int y, int h, bool dim, bool tx)
{
	const ui_dual_pane_t *p = &s->dual.pane[i];
	int w = gfx_width();
	bool big = gfx_height() >= 280, sel = s->dual.sel == i;
	int margin = big ? 6 : 2, x = big ? 12 : 6, end = w - x;
	const font_t *f = big ? ui_layout.small : &font_5x8;
	int row = big ? 20 : 8;
	int title = big ? row : h >= 36 ? 12 : row;
	const font_t *label = !big && title == 12 ? &font_aa_6x12 : f;
	color_t ink = dim ? PRO_LINE : PRO_TEXT, blue = dim ? PRO_LINE : PRO_BLUE;
	color_t accent = dim ? PRO_LINE : tx ? PRO_TX : p->rx ? PRO_RX : sel ? PRO_BLUE : PRO_LINE;
	pro_box(margin, y, w - 2 * margin, h, big ? 6 : 3, accent, PRO_PANEL);
	int top = y + (big ? 4 : 2);
	int tag = big ? 24 : 10;
	gfx_fill(x, top, tag, title, blue);
	pro_text(label, x, top, tag, title, i ? "B" : "A", 0, PRO_BG);
	const char *state = tx ? "TX" : p->rx ? "RX" : p->busy ? "BUSY" : sel ? "PTT" : "";
	char buf[48];
	dual_name(s, i, buf, sizeof buf);
	if (big) {
		int mx = x + tag + 6;
		gfx_fill(mx, top, 49, row, blue);
		pro_text(f, mx, top, 49, row, dual_mode_word(p), 0, PRO_BG);
		pro_text(f, mx + 56, top, end - mx - 94, row, ui_power_name(p->power, p->tx_hz), -1, ink);
		pro_text(f, end - 36, top, 36, row, state, 1, tx || p->rx ? accent : ink);
		pro_text(ui_layout.large, x, top + row, end - x, h - 66, buf, -1, ink);
	} else {
		pro_text(label, x + tag + 3, top, 28, title, dual_mode_word(p), -1, blue);
		pro_text(label, x + tag + 32, top, end - x - tag - 55, title, buf, -1, ink);
		pro_text(label, end - 22, top, 22, title, state, 1, ink);
	}
	int freq_h = big ? row : h >= 38 ? 12 : row;
	const font_t *freq = !big && freq_h == 12 ? &font_aa_6x12 : f;
	int fy = big ? y + h - 42 : top + title + (h - 4 - title - freq_h - row) / 2;
	int half = (end - x) / 2;
	pro_freq(buf, sizeof buf, "RX ", p->rx_hz);
	pro_text(freq, x, fy, half - 1, freq_h, buf, -1, ink);
	pro_freq(buf, sizeof buf, "TX ", p->tx_hz);
	pro_text(freq, x + half, fy, half, freq_h, buf, 1, dim ? PRO_LINE : PRO_TX);
	pro_row_text(p, buf, sizeof buf);
	int dy = y + h - row - 2, mw = big ? 78 : 40;
	pro_text(f, x, dy, end - x - mw - 3, row, buf, -1, dim ? PRO_LINE : PRO_SOFT);
	pro_meter(end - mw, dy + row / 4, mw, row / 2, p->rx ? p->rssi_dbm : 0, dim ? PRO_LINE : PRO_RX);
}

// The last calls heard, newest first, with the channel they came in on and how long ago
static void pro_history(const ui_state_t *s, int y, int bottom, bool dim)
{
	int w = gfx_width(), left = 6;
	bool big = bottom - y >= 70;
	const font_t *f = big ? &font_aa_8x16 : &font_5x8;
	color_t ink = dim ? PRO_LINE : PRO_TEXT;
	if (big) {
		gfx_fill(left, y, w - 2 * left, 18, PRO_BAR);
		pro_text(f, 12, y, w - 24, 18, TR(DUAL_PRO_LAST_HEARD, "LAST HEARD"), -1, ink);
		y += 18;
	}
	const ui_dual_t *d = &s->dual;
	int row = (bottom - y) / 3;
	if (row < 8)
		return;
	if (!d->calls)
		pro_text(f, left, y, w - left * 2, row, TR(EMPTY_NO_CALLS_HEARD, "No calls heard yet"), 0, PRO_SOFT);
	for (int i = 0; i < d->calls && i < 3; i++, y += row) {
		int tw = big ? 16 : 9;
		gfx_fill(left, y, w - left * 2, row, PRO_PANEL);
		if (row > f->h)
			gfx_hline(left, y + row - 1, w - left * 2, PRO_LINE);
		gfx_fill(left + 2, y + (row - f->h) / 2, tw, f->h, dim ? PRO_LINE : PRO_BLUE);
		pro_text(f, left + 2, y, tw, row, d->hist[i].pane ? "B" : "A", 0, PRO_BG);
		int x = left + tw + 7, end = w - left - 3;
		char age[16];
		sbuf_t b;
		sb_init(&b, age, sizeof age);
		sb_age_long(&b, s->now_ms - d->hist[i].ms);
		const char *name = d->hist[i].caller;
		int aw = gfx_text_width(f, age);
		if (gfx_text_width(f, name) + aw + 2 * f->w <= end - x) {
			pro_text(f, end - aw, y, aw, row, age, 1, dim ? PRO_LINE : PRO_SOFT);
			end -= aw + f->w;
		}
		pro_text(f, x, y, end - x, row, name, -1, ink);
	}
}

static void pro_pair(int x, int y, int width, int h, const char *label, const char *value, color_t fg)
{
	const font_t *f = h >= 16 ? &font_aa_8x16 : &font_5x8;
	int offset = gfx_text_width(f, label) + f->w;
	pro_text(f, x, y, offset, h, label, -1, fg);
	if (h >= 28 && gfx_text_width(&font_12x24, value) <= width - offset)
		f = &font_12x24;	// a full-screen card's row: the value one size up where it fits
	pro_text(f, x + offset, y, width - offset, h, value, 1, fg);
}

// The caller card fills the screen: a color screen of 220x300 or more (the visible area), with nothing at the bottom
// (the key lock, talk back, a toast or a banner keep the card in its box over the panes)
static bool pro_full_card(bool status)
{
	return !status && gfx_width() >= 220 && gfx_height() >= 300 && gfx_bpp() != 1;
}

// The largest font text fits width in
static const font_t *pro_title_font(const char *text, int width)
{
	if (gfx_text_width(FONT_LARGEST, text) <= width)
		return FONT_LARGEST;
	return gfx_text_width(&font_12x24, text) <= width ? &font_12x24 : &font_8x16;
}

// The rest of a directory record (surname and city, "Smith Boston") in x, y, w, h: on one line where it fits, else
// over two, split at the space that leaves the longer line shortest
static void pro_location(const char *extra, int x, int y, int w, int h, char *buf, size_t len)
{
	if (gfx_text_width(&font_12x24, extra) <= w) {
		pro_text(&font_12x24, x, y, w, h, extra, -1, PRO_TEXT);
		return;
	}
	str_copy(buf, len, extra);
	char *split = NULL;
	int best = 0;
	for (char *c = buf; *c; c++) {
		if (*c != ' ')
			continue;
		*c = 0;
		int left = gfx_text_width(&font_12x24, buf), right = gfx_text_width(&font_12x24, c + 1);
		*c = ' ';
		int widest = left > right ? left : right;
		if (left && right && (!split || widest < best)) {
			best = widest;
			split = c;
		}
	}
	if (!split) {
		pro_text(&font_8x16, x, y, w, h, buf, -1, PRO_TEXT);
		return;
	}
	*split++ = 0;
	const font_t *f = best <= w ? &font_12x24 : &font_8x16;
	pro_text(f, x, y, w, h / 2, buf, -1, PRO_TEXT);
	pro_text(f, x, y + h / 2, w, h / 2, split, -1, PRO_TEXT);
}

// The volume overlay can be taller than the strip
static int pro_volume_height(const ui_state_t *s)
{
#if CONFIG_VOLUME_BAR
	if (s->volbar >= 0)
		return RFOUNDRY_VOLUME_B && s->volbar_b >= 0 ? gfx_height() - ui_volume_bars_y() : ui_layout.strip_h;
#endif
	return 0;
}

// The channel or the repeater isn't ours yet: nothing said now goes out
#if CONFIG_DMR
#define PRO_TX_WAITS(v) ((v)->ch.mode == RADIO_MODE_DMR && (v)->dmr.active && (v)->dmr.state == RDMR_TX_WAIT)
#else
#define PRO_TX_WAITS(v) false
#endif

// Which caller card shows: transmitting (the selected pane), a call coming in (live, on the pane hearing it), or the
// last call for PRO_HOLD_MS after it ended. False: none
static bool pro_card_of(const ui_state_t *s, bool tx, unsigned *pane, bool *live)
{
	const ui_dual_t *d = &s->dual;
	*live = false;
	if (tx) {
		*pane = d->sel;
		return true;
	}
	// The pane whose call is heard, else any pane receiving (on two receivers d->rx may name none while both hear)
	for (unsigned i = 0; i < 3; i++) {
		unsigned n = i == 0 ? d->rx : i - 1u;
		if (n < 2 && d->pane[n].rx) {
			*pane = n;
			*live = true;
			return true;
		}
	}
	if (d->last < 2 && d->calls && s->now_ms - d->last_ms < PRO_HOLD_MS) {
		*pane = d->last;
		return true;
	}
	return false;
}

// What comes in on pane p without a caller to name (the same words as ui_dual.c's signal_word)
static const char *pro_signal_word(const ui_dual_pane_t *p)
{
	if (p->mode == RADIO_MODE_DMR)
		return TR(DUAL_VALUE_DMR_CALL, "DMR call");
	if (p->mode == RADIO_MODE_P25)
		return TR(DUAL_VALUE_P25_CALL, "P25 call");
	if (p->mode == RADIO_MODE_NXDN)
		return TR(DUAL_VALUE_NXDN_CALL, "NXDN call");
	if (p->mode == RADIO_MODE_YSF)
		return TR(DUAL_VALUE_YSF_CALL, "YSF call");
#if CONFIG_DSTAR
	if (p->mode == RADIO_MODE_DSTAR)
		return TR(DUAL_VALUE_DSTAR_CALL, "D-STAR call");
#endif
	return p->am ? TR(DUAL_VALUE_AM_SIGNAL, "AM signal") : TR(DUAL_VALUE_FM_SIGNAL, "FM signal");
}

// A full-screen card's DMR caller (pro_card): the callsign, the first name, the DMR ID and the rest of the directory
// record, then the talk group, slot and color code, and the signal and the call's length along the bottom
static void __attribute__((noinline)) pro_identity(const ui_dual_t *d, unsigned pane, const char *call, const char *rest,
						     color_t accent, bool live, uint32_t talked, char *buf, size_t len)
{
	const ui_dual_pane_t *p = &d->pane[pane];
	int w = gfx_width() - 16, x = 8, footer = gfx_height() - 89;
	sbuf_t b;
	sb_init(&b, buf, len);
	sb_u32(&b, d->call[pane].src, 1);
	bool numeric = !strcmp(buf, call);	// no callsign known: the ID itself
	// The first name from the directory record, the rest (surname, city) under the ID
	char first[20] = "";
	const char *extra = "";
	if (rest != NULL && *rest) {
		const char *sp = strchr(rest, ' ');
		size_t n = sp != NULL ? (size_t)(sp - rest) : strlen(rest);
		if (n >= sizeof first)
			n = sizeof first - 1u;
		memcpy(first, rest, n);
		first[n] = 0;
		extra = sp != NULL ? sp + 1 : "";
	}
	const char *person = numeric ? "DMR ID" : first[0] ? first : p->name;
	int y = extra[0] ? 36 : 58;
	pro_text(pro_title_font(call, w), x, y, w, 44, call, -1, PRO_TEXT);
	pro_text(pro_title_font(person, w), x, y + 44, w, 40, person, -1, accent);
	sb_init(&b, buf, len);
	if (numeric) {
		sb_str(&b, p->name);
	} else {
		sb_str(&b, "DMR ID ");	// the same in every language
		sb_u32(&b, d->call[pane].src, 1);
	}
	pro_text(&font_12x24, x, y + 86, w, 32, buf, -1, PRO_SOFT);
	if (extra[0])
		pro_location(extra, x, y + 120, w, footer - y - 120, buf, len);
	gfx_hline(x, footer, w, PRO_LINE);
	pro_pair(x, footer + 3, w, 28, TR(DUAL_PRO_TALK, "Talk"), p->target[0] ? p->target : "--", PRO_TEXT);
	pro_pair(x, footer + 31, w, 28, TR(DUAL_PRO_SLOT_COLOR, "Slot / Color"), p->detail[0] ? p->detail : "--", PRO_TEXT);
	if (live && p->rssi_dbm < 0 && p->rssi_dbm != INT16_MIN) {
		sb_init(&b, buf, len);
		sb_i32(&b, p->rssi_dbm);
		sb_str(&b, " dBm");
		pro_meter(x, footer + 68, w - 146, 11, p->rssi_dbm, accent);
		pro_text(&font_8x16, x + w - 146, footer + 59, 72, 28, buf, 1, PRO_TEXT);
	}
	sb_init(&b, buf, len);
	sb_mmss(&b, talked);
	pro_text(&font_12x24, x + w - 70, footer + 59, 70, 28, buf, 1, PRO_TEXT);
}

// The caller card: RECEIVING, LAST CALL or TRANSMITTING; who, to whom, and the channel. full: over the whole screen
static void pro_card(const radio_view_t *v, const ui_state_t *s, bool tx, unsigned pane, bool live, bool full)
{
	const ui_dual_t *d = &s->dual;
	const ui_dual_pane_t *p = &d->pane[pane];
	int w = gfx_width(), h = gfx_height();
	bool big = h >= 280;
	int pad = big ? 12 : 5, x = full ? 8 : pad + (big ? 11 : 4), width = w - 2 * x;
	int height = big ? 218 : 106, y = (h - height) / 2;
	int bars = pro_volume_height(s);
	if (bars > y && bars + height <= h)
		y = bars;
	color_t accent = tx ? PRO_TX : live ? PRO_RX : PRO_BLUE;
	color_t head_ink = !tx && live ? PRO_RX_INK : PRO_BG;	// charcoal on tan, as Bubble Tan
	int head = full ? 34 : big ? 25 : 13;
	int hy = full ? 0 : y + 2;
	if (full) {
		// the accent as a frame round the whole screen, the header its top
		gfx_fill(0, 0, w, h, accent);
		gfx_fill(1, head, w - 2, h - head - 1, PRO_PANEL);
		y = 0;
	} else {
		pro_box(pad, y, w - 2 * pad, height, big ? 7 : 2, accent, PRO_PANEL);
		gfx_fill(pad + 2, hy, w - 2 * pad - 4, head, accent);
	}
	const font_t *f = full ? &font_8x16 : big ? &font_aa_8x16 : &font_5x8;
	pro_text(full ? &font_12x24 : big ? ui_layout.medium : f, x, hy, width - (big ? 55 : 32), head,
		 tx ? PRO_TX_WAITS(v) ? TR(DUAL_PRO_WAITING, "WAITING") : TR(DUAL_PRO_TRANSMITTING, "TRANSMITTING") :
		 live ? TR(DUAL_PRO_RECEIVING, "RECEIVING") : TR(DUAL_PRO_LAST_CALL, "LAST CALL"), -1, head_ink);
	pro_text(f, w - x - 5 * f->w, hy, 5 * f->w, head, pane ? "VFO B" : "VFO A", 1, head_ink);
	y += head + 3;
	// Who: our channel's name transmitting, else the caller: the ID directory's record when the DMR ID is in it
	// ("N1ABC Joe Smith Boston"), else what the radio named ("N1ABC Alexandra TG 91"). The callsign on the first line,
	// the rest under it
	const char *info = !tx ? d->call[pane].info : "";
	char name[48];
	bool more;
	gfx_text_alt(tx ? p->name : info[0] ? info : live ? p->caller : d->hist[0].caller, 0, name, sizeof name, &more);
	// A callsign has a digit; a word without one ("DMR call", a contact's name) stays on one line
	char *rest = !tx ? strchr(name, ' ') : NULL;
	bool call = false;
	for (const char *c = name; rest != NULL && c < rest; c++)
		call |= *c >= '0' && *c <= '9';
	if (call)
		*rest++ = 0;
	else
		rest = NULL;
	if (!name[0]) {		// no caller named yet: what comes in ("DMR call", "FM signal"), as ui_dual.c signal_word
		str_copy(name, sizeof name, tx ? dual_mode_word(p) : pro_signal_word(p));
		rest = NULL;
	}
	// How long this caller talked: still counting while the call runs, fixed once it ended
	uint32_t talked = live ? d->call[pane].secs :
		d->ended_ms[pane] >= d->call[pane].began_ms ? (d->ended_ms[pane] - d->call[pane].began_ms) / 1000u : 0u;
	char value[48];
	if (full && !tx && d->call[pane].src != 0u && p->mode == RADIO_MODE_DMR) {
		pro_identity(d, pane, name, rest, accent, live, talked, value, sizeof value);
		return;
	}
	int title = full ? 45 : big ? 40 : 18;
	pro_text(full ? pro_title_font(name, width) : big ? ui_layout.large : &font_aa_8x16, x, y, width, title, name, 0,
		 PRO_TEXT);
	y += title;
	int sub = full ? 34 : big ? 24 : 12;
	pro_text(full ? &font_12x24 : big ? ui_layout.medium : &font_aa_6x12, x, y, width, sub,
		 rest && *rest ? rest : tx ? p->target : p->name, 0, accent);
	y += sub;
	int loc = full ? 30 : big ? 20 : 9;
	sbuf_t b;
	sb_init(&b, value, sizeof value);
	if (!tx && d->call[pane].src != 0u) {	// the caller's DMR ID, with the mode
		sb_str(&b, dual_mode_word(p));
		sb_str(&b, " ID ");	// "DMR ID 3101234": the same in every language
		sb_u32(&b, d->call[pane].src, 1);
	} else {
		sb_str(&b, dual_mode_word(p));
	}
	pro_text(f, x, y, width, loc, value, 0, PRO_SOFT);
	y += loc;
	gfx_hline(x, y, width, PRO_LINE);
	y += big ? 3 : 1;
	int row = full ? 28 : big ? 20 : 9;
	pro_freq(value, sizeof value, "", tx ? p->tx_hz : p->rx_hz);
	pro_pair(x, y, width, row, tx ? "TX MHz" : "RX MHz", value, PRO_TEXT);
	y += row;
	if (p->target[0])
		pro_pair(x, y, width, row, TR(DUAL_PRO_TALK, "Talk"), p->target, PRO_TEXT);
	else
		pro_pair(x, y, width, row, TR(DUAL_PRO_MODE, "Mode"), dual_mode_word(p), PRO_TEXT);
	y += row;
	pro_pair(x, y, width, row, p->mode == RADIO_MODE_DMR ? TR(DUAL_PRO_SLOT_COLOR, "Slot / Color") :
		 TR(DUAL_PRO_CHANNEL, "Channel"), p->detail[0] ? p->detail : p->name, PRO_TEXT);
	y += row;
	if (!tx && !live) {
		sb_init(&b, value, sizeof value);
		sb_mmss(&b, talked);
		pro_pair(x, y, width, row, TR(DUAL_PRO_CALL_DURATION, "Call duration"), value, PRO_TEXT);
	} else if (live && p->rssi_dbm < 0 && p->rssi_dbm != INT16_MIN) {
		sb_init(&b, value, sizeof value);
		sb_i32(&b, p->rssi_dbm);
		sb_str(&b, " dBm");
		int mw = width - 9 * f->w;
		pro_meter(x, y + row / 4, mw, row / 2, p->rssi_dbm, accent);
		pro_text(f, x + mw, y, width - mw, row, value, 1, PRO_TEXT);
	} else {
		pro_pair(x, y, width, row, tx ? TR(DUAL_PRO_POWER, "Power") : TR(DUAL_PRO_SIGNAL, "Signal"),
			 tx ? ui_power_name(v->power, p->tx_hz) : "--", PRO_TEXT);
	}
	y += row;
	if (tx || live) {
		sb_init(&b, value, sizeof value);
		sb_mmss(&b, tx ? v->tx_elapsed_ms / 1000u : talked);
		pro_pair(x, y, width, row, TR(DUAL_PRO_CALL_DURATION, "Call duration"), value, PRO_TEXT);
	} else {
		sb_init(&b, value, sizeof value);
		sb_age_long(&b, s->now_ms - d->last_ms);
		pro_pair(x, y, width, row, TR(DUAL_PRO_HEARD, "Heard"), value, PRO_TEXT);
	}
}

// Dual watch Home in the JAF Pro style. False: the classic Home draws it (the Classic style, a theme other than Dark,
// a monochrome or small screen, large text, typed digits, a refused transmission, APRS, a pane picked past B)
static bool __attribute__((noinline)) pro_home(const radio_view_t *v, const ui_state_t *s)
{
	const ui_dual_t *d = &s->dual;
	if (dual_style != UI_DUAL_STYLE_PRO || gfx_bpp() == 1 || s->large_text || s->entry || ui_theme != UI_THEME_DARK ||
	    v->state == RS_TX_DENIED || v->aprs_tx || d->sel >= 2)
		return false;
	bool tx = v->state == RS_TX;
	unsigned pane;
	bool live;
	bool show = pro_card_of(s, tx, &pane, &live);
	int w = gfx_width(), h = gfx_height();
	bool big = h >= 280 && w >= 220;
	if (!big && (h < 120 || w < 160))
		return false;
	gfx_clear(PRO_BG);
	int top = big ? 23 : 13, gap = big ? 5 : 2;
	// The panes keep their height whatever shows at the bottom: the key lock, talk back, a toast and a banner draw
	// over the last heard list
	bool banner = s->banner.kind != UI_BANNER_NONE;
	bool status = s->toast || banner || (s->hints && (s->locked || d->back_to != UI_DUAL_NONE));
	int ph = (h - top - (big ? 86 : 25) - 2 * gap) / 2;
	if (ph < (big ? 90 : 28))
		return false;
	int bars = pro_volume_height(s);
	if (!status && bars >= top)
		top = bars + 1;	// the bars cover the strip: the room comes from the history
	else
		pro_strip(v, s, top - 1);
	if (show && pro_full_card(status)) {
		pro_card(v, s, tx, pane, live, true);	// over the whole screen: no panes or history under it
		return true;
	}
	for (int i = 0; i < 2; i++)
		pro_pane(s, i, top + i * (ph + gap), ph, show, tx && i == d->sel);
	pro_history(s, top + 2 * (ph + gap), h - 1, show);
	if (show)
		pro_card(v, s, tx, pane, live, false);
	if (status)
		ui_draw_bottom(s, dual_hint(v, s));
	if (banner)
		ui_draw_banner(s);
	return true;
}
