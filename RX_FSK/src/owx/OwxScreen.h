/* OpenWX screens: fixed layouts compiled in from screens/owx_disp_*.scr by
   tools/screentool.py gen (OwxScreens.h, OwxFields.h). This file holds the
   table types and the renderer interface. */
#pragma once
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "OwxFields.h"

enum OwxKind : uint8_t {
	OWX_FILL, OWX_PANEL, OWX_LINE, OWX_TEXT, OWX_FIELD,
	OWX_BADGE, OWX_BAR, OWX_HIST, OWX_ICON, OWX_COMPASS
};

/* One drawing item. Meaning of the generic slots per kind:
   PANEL  x y w h r, c0 fill, c1 outline, align bit0 has fill, bit1 has outline
   LINE   x y = start, w h = end, c0
   TEXT   x y baseline, font, c0, w box (-1 none), align 0 l 1 r 2 c, s1 text
   FIELD  as TEXT, field id, s1 unit, s2 prefix, c3 colour underneath
   BADGE  x y w h r, c0 fill, c1 text, font, field, c3 underneath
   BAR    x y w h r, field, lo..hi, c0 on, c1 off, c3 underneath
   HIST   x y w h, c0 ok, c1 error, c2 nothing, c3 underneath
   ICON   x y, field = icon id, c0 ok, c1 off, c3 underneath
   COMPASS x y centre, w radius, field (bearing), c0 ring, c1 face, c2 arrow */
struct OwxItem {
	uint8_t kind, font, field, align, r;
	int16_t x, y, w, h, lo, hi;
	uint16_t c[4];
	const char *s1, *s2;
};

struct OwxScreen {
	const char *name;
	const OwxItem *items;
	uint8_t n;
};

struct OwxSet {
	uint16_t w, h;
	uint8_t mono;
	const OwxScreen *screens;
	uint8_t nscreens;
};

/* 1-bit frame buffer for the OLED, laid out like SSD1306 pages: byte
   [page*W + x], bit (y & 7). An 8x8 block of it is exactly one U8x8 tile,
   so the renderer draws here and only changed tiles go over I2C. */
class OwxCanvas : public Arduino_GFX {
public:
	static const int W = 128, H = 64;
	uint8_t buf[W * H / 8];
	uint8_t shown[W * H / 8];   // what the panel shows, for change detection
	OwxCanvas() : Arduino_GFX(W, H) { memset(buf, 0, sizeof(buf)); memset(shown, 0, sizeof(shown)); }
	void begin(int32_t speed = 0) override { }
	void writePixelPreclipped(int16_t x, int16_t y, uint16_t color) override {
		uint8_t *b = &buf[(y >> 3) * W + x];
		if (color) *b |= (1 << (y & 7)); else *b &= ~(1 << (y & 7));
	}
	const uint8_t *tile(int col, int row) const { return &buf[row * W + col * 8]; }
	/* True if tile (col,row) differs from the panel; marks it as shown. */
	bool takeDirty(int col, int row) {
		int o = row * W + col * 8;
		if (memcmp(&buf[o], &shown[o], 8) == 0) return false;
		memcpy(&shown[o], &buf[o], 8);
		return true;
	}
	void panelCleared() { memset(shown, 0, sizeof(shown)); }
};

class OwxRenderer {
public:
	/* Picks the screen set that matches the panel size and colour depth;
	   false if there is none. flush() runs after every update, for panels
	   drawn through a frame buffer. */
	bool begin(Arduino_GFX *gfx, bool mono = false, void (*flush)() = NULL);
	bool active() const { return set != NULL; }
	/* Keep the panel for splashMono() but leave the screens to the old code. */
	void disable() { set = NULL; scr = NULL; }
	/* Map a legacy layout (by its label) to one of our screens and force a
	   full redraw on the next update(). */
	void select(const char *layoutLabel, bool scanner);
	void invalidate() { full = true; }
	/* Boot logo and credits on the OLED frame buffer (U8x8 text does not
	   show on every panel). Takes the lock and flushes. */
	void splashMono();
	/* Redraw what changed. Takes the SPI lock itself. */
	void update();
	bool isScanner() const { return scanner; }
	const char *screenName() const { return scr ? scr->name : NULL; }
private:
	Arduino_GFX *tft = NULL;
	void (*flushFn)() = NULL;
	const OwxSet *set = NULL;
	const OwxScreen *scr = NULL;
	bool full = true;
	bool scanner = false;
	void drawStatic(const OwxItem *it);
	void drawDynamic(int idx, const OwxItem *it, bool force);
	void drawText(const OwxItem *it, const char *s, uint16_t col, int16_t *xout);
	void drawIcon(const OwxItem *it, bool ok);
	void drawCompass(const OwxItem *it, int bearing);
	void drawHist(const OwxItem *it, const uint8_t *stat);
	int textWidth(const GFXfont *f, const char *s);
};

extern OwxRenderer owx;
