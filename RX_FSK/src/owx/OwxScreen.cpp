/* OpenWX screen renderer. Draws the compiled-in screens (OwxScreens.h,
   generated from screens/owx_disp_*.scr) on a GFX display.

   Static items (fill, panels, lines, labels) are drawn once when a screen
   is entered. Dynamic items keep what they last showed and are only redrawn
   when that changes; text is erased by printing the old string in the
   colour underneath, so nothing flickers and neighbours are left alone. */
#include "../../features.h"
#include <axp20x.h>
#include "../Pmu.h"
#include "OwxScreen.h"
#include "OwxScreens.h"
#include "../Display.h"
#include "../Sonde.h"
#include "../MySondy.h"
#include "../WifiMgr.h"

extern Sonde sonde;
extern AXP20X_Class axp;
extern bool pmu_found;
extern SemaphoreHandle_t axpSemaphore;
extern xSemaphoreHandle globalLock;

#define OWX_LOCK()   do { } while (xSemaphoreTake(globalLock, portMAX_DELAY) != pdPASS)
#define OWX_UNLOCK() xSemaphoreGive(globalLock)

OwxRenderer owx;

/* ------------------------------------------------------------ values */

#define OWX_MAXITEMS 48
#define OWX_TXT 24
struct OwxCache {
	char s[OWX_TXT];   // text shown (field, badge) or a value key (bar, icon, ...)
	int16_t x;         // left edge of the text shown
	int32_t v;         // numeric state for bar / icon / compass / hist
};
static OwxCache cache[OWX_MAXITEMS];

static struct {
	bool valid;
	int dist;      // m, -1 unknown
	int dir;       // 0..359, -1 unknown
} geo;

static void calcGeo() {
	SondeInfo *si = sonde.si();
	float mylat = sonde.config.rxlat, mylon = sonde.config.rxlon;
	bool valid = !(isnan(mylat) || isnan(mylon));
	if (gpsPos.valid) { mylat = gpsPos.lat; mylon = gpsPos.lon; valid = true; }
	geo.dist = geo.dir = -1;
	if (!valid || !VALIDPOS(si->d.validPos)) return;
	float x = radians(si->d.lon - mylon) * cos(radians((mylat + si->d.lat) / 2));
	float y = radians(si->d.lat - mylat);
	geo.dist = (int)(sqrt(x * x + y * y) * 6371000.0f);
	float lat1 = radians(mylat), lat2 = radians(si->d.lat), dl = radians(si->d.lon - mylon);
	float dir = atan2(sin(dl) * cos(lat2), cos(lat1) * sin(lat2) - sin(lat1) * cos(lat2) * cos(dl)) * 180 / PI;
	if (dir < 0) dir += 360;
	geo.dir = (int)dir % 360;
}

static int battMv() {
	if (!pmu_found) {
		if (sonde.config.batt_adc < 0) return -1;
		return (int)(analogRead(sonde.config.batt_adc) / 4095.0 * 2 * 3.3 * 1.1 * 1000);
	}
	xSemaphoreTake(axpSemaphore, portMAX_DELAY);
	int mv = pmuBattConnected() ? (int)pmuBattVoltage() : -1;
	xSemaphoreGive(axpSemaphore);
	return mv;
}

static int battPct(int mv) {
	if (mv <= 0) return -1;
	if (mv <= 3000) return 0;
	if (mv >= 4180) return 100;
	return (mv - 3000) * 100 / (4180 - 3000);
}

/* AXP192 reading by letter, as the legacy battery screen did it.
   NAN when there is no AXP or the value does not apply. */
static float axpValue(char what) {
	if (!pmu_found) return NAN;
	float v = NAN;
	xSemaphoreTake(axpSemaphore, portMAX_DELAY);
	switch (what) {
	case 'C': v = pmuBattChargeCurrent(); break;
	case 'D': v = pmuBattDischargeCurrent(); break;
	case 'U': v = pmuVbusVoltage() / 1000; break;   /* ACIN on the M5 Core2 */
	case 'I': v = pmuVbusCurrent(); break;
	case 'T': v = pmuTemp(); break;
	case 'S':
		v = !pmuBattConnected() ? (pmuVbusIn() ? 1 : 0) : (pmuCharging() ? 2 : 3);
		break;
	}
	xSemaphoreGive(axpSemaphore);
	return v;
}

/* Numeric value for bars and the compass; NAN if unknown. */
static float fieldNum(uint8_t f) {
	SondeInfo *si = sonde.si();
	switch (f) {
	case OWXF_RSSI: return -si->rssi / 2.0f;
	case OWXF_BATTPCT: { int p = battPct(battMv()); return p < 0 ? NAN : p; }
	case OWXF_SONDEBEARING: return geo.dir < 0 ? NAN : geo.dir;
	case OWXF_COURSE: return gpsPos.valid ? gpsPos.course : NAN;
	}
	return NAN;
}

/* Text of a field, without prefix and unit. Empty when unknown. */
static void fieldText(uint8_t f, char *b, int n) {
	SondeInfo *si = sonde.si();
	SondeData *d = &si->d;
	*b = 0;
	switch (f) {
	case OWXF_CALL: snprintf(b, n, "%s", sonde.config.call); break;
	case OWXF_MODE:
		if (owx.isScanner()) strcpy(b, "SCAN");
		else strcpy(b, si->lastState == 1 ? "LOCK" : "LOST");
		break;
	case OWXF_CHAN: snprintf(b, n, "%d/%d", sonde.currentSonde + 1, sonde.nSonde); break;
	case OWXF_SITE: snprintf(b, n, "%s", si->launchsite); break;
	case OWXF_FREQ: snprintf(b, n, "%.3f", si->freq); break;
	case OWXF_TYPE: snprintf(b, n, "%s", *d->typestr ? d->typestr : sondeTypeName(si->type)); break;
	case OWXF_SERIAL: if (d->validID) snprintf(b, n, "%s", *d->ser ? d->ser : d->id); break;
	case OWXF_LAT: if (VALIDPOS(d->validPos)) snprintf(b, n, "%.5f", d->lat); break;
	case OWXF_LON: if (VALIDPOS(d->validPos)) snprintf(b, n, "%.5f", d->lon); break;
	case OWXF_ALT: if (VALIDALT(d->validPos)) snprintf(b, n, "%.0f", d->alt); break;
	case OWXF_VS: if (VALIDVS(d->validPos)) snprintf(b, n, "%+.1f", d->vs); break;
	case OWXF_HS: if (VALIDHS(d->validPos)) snprintf(b, n, "%.0f", d->hs * 3.6f); break;
	case OWXF_DIST:
		if (geo.dist >= 0) snprintf(b, n, geo.dist >= 100000 ? "%.0f" : "%.1f", geo.dist / 1000.0f);
		break;
	case OWXF_DISTUNIT: if (geo.dist >= 0) strcpy(b, "km"); break;
	case OWXF_BEARING: if (geo.dir >= 0) snprintf(b, n, "%d\xB0", geo.dir); break;
	case OWXF_DIR:
		if (geo.dir >= 0) {
			static const char *const dirs[] = { "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
				"S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW" };
			snprintf(b, n, "%s", dirs[((geo.dir * 2 + 22) / 45) % 16]);
		}
		break;
	case OWXF_RSSI: snprintf(b, n, "-%d.%c", si->rssi / 2, (si->rssi & 1) ? '5' : '0'); break;
	case OWXF_FRAMES: snprintf(b, n, "%lu", (unsigned long)si->rxCount); break;
	case OWXF_KILL:
		if (d->countKT != 0xffff && d->countKT != 0)
			snprintf(b, n, "%d:%02d:%02d", d->countKT / 3600, (d->countKT / 60) % 60, d->countKT % 60);
		break;
	case OWXF_BURST: break;
	case OWXF_TEMP: if (!isnan(d->temperature)) snprintf(b, n, "%.1f", d->temperature); break;
	case OWXF_HUM: if (!isnan(d->relativeHumidity)) snprintf(b, n, "%.0f", d->relativeHumidity); break;
	case OWXF_PRESS: if (!isnan(d->pressure)) snprintf(b, n, "%.1f", d->pressure); break;
	case OWXF_IP: snprintf(b, n, "%s%s", sonde.isAP ? "AP " : "", sonde.ipaddr.c_str()); break;
	case OWXF_SATS: if (gpsPos.valid || gpsPos.sat > 0) snprintf(b, n, "%d", gpsPos.sat); else strcpy(b, "--"); break;
	case OWXF_GPSLAT: if (gpsPos.valid) snprintf(b, n, "%.5f", gpsPos.lat); break;
	case OWXF_GPSLON: if (gpsPos.valid) snprintf(b, n, "%.5f", gpsPos.lon); break;
	case OWXF_GPSALT: if (gpsPos.valid) snprintf(b, n, "%d", gpsPos.alt); break;
	case OWXF_BATTV: { int mv = battMv(); if (mv > 0) snprintf(b, n, "%.2f", mv / 1000.0f); else strcpy(b, "--"); } break;
	case OWXF_BATTPCT: { int p = battPct(battMv()); if (p >= 0) snprintf(b, n, "%d", p); } break;
	case OWXF_BATTSTAT: {
		float s = axpValue('S');
		static const char *const st[] = { "No battery", "USB", "Charging", "Battery" };
		if (!isnan(s)) snprintf(b, n, "%s", st[(int)s]);
		} break;
	case OWXF_CHARGEI: { float v = axpValue('C'); if (!isnan(v)) snprintf(b, n, "%.0f", v); } break;
	case OWXF_DISCHARGEI: { float v = axpValue('D'); if (!isnan(v)) snprintf(b, n, "%.0f", v); } break;
	case OWXF_USBV: { float v = axpValue('U'); if (!isnan(v)) snprintf(b, n, "%.2f", v); } break;
	case OWXF_USBI: { float v = axpValue('I'); if (!isnan(v)) snprintf(b, n, "%.0f", v); } break;
	case OWXF_ICTEMP: { float v = axpValue('T'); if (!isnan(v)) snprintf(b, n, "%.1f", v); } break;
	case OWXF_SCREEN: if (owx.screenName()) snprintf(b, n, "%s", owx.screenName()); break;
	case OWXF_TIME: break;
	}
}

/* ---------------------------------------------------------- renderer */

bool OwxRenderer::begin(Arduino_GFX *gfx, bool mono, void (*flush)()) {
	tft = gfx;
	flushFn = flush;
	set = NULL;
	if (!tft) return false;
	for (int i = 0; i < owxNumSets; i++) {
		const OwxSet *s = owxSets[i];
		if (s->mono == (mono ? 1 : 0) && s->w == tft->width() && s->h == tft->height()) { set = s; break; }
	}
	Serial.printf("OpenWX screens: %s for %dx%d\n", set ? "on" : "no set", tft->width(), tft->height());
	if (set) select("", true);
	return set != NULL;
}

/* The legacy screen files still decide which screen comes next (until the
   fixed key map lands); we only choose what it looks like. */
void OwxRenderer::select(const char *label, bool isScanner) {
	if (!set) return;
	scanner = isScanner;
	const char *want = "Decode";
	if (isScanner || strcasestr(label, "scan")) want = "Scan";
	else if (strcasestr(label, "batt")) want = "Battery";
	else if (strcasestr(label, "peil") || strcasestr(label, "compass") || strcasestr(label, "chase")) want = "Chase";
	// a set without the wanted screen (the OLED has no Chase) shows Decode
	const OwxScreen *dec = &set->screens[0];
	scr = NULL;
	for (int i = 0; i < set->nscreens; i++) {
		if (strcmp(set->screens[i].name, want) == 0) scr = &set->screens[i];
		if (strcmp(set->screens[i].name, "Decode") == 0) dec = &set->screens[i];
	}
	if (!scr) scr = dec;
	full = true;
}

int OwxRenderer::textWidth(const GFXfont *f, const char *s) {
	int w = 0;
	for (; *s; s++) {
		uint8_t c = *s;
		if (c < f->first || c > f->last) continue;
		w += f->glyph[c - f->first].xAdvance;
	}
	return w;
}

/* Prints s for item it in col and returns the x it used. */
void OwxRenderer::drawText(const OwxItem *it, const char *s, uint16_t col, int16_t *xout) {
	const GFXfont *f = owxFonts[it->font];
	int16_t x = it->x;
	if (it->w >= 0 && it->align) {
		int tw = textWidth(f, s);
		x = it->align == 1 ? it->x + it->w - tw : it->x + (it->w - tw) / 2;
	}
	if (xout) *xout = x;
	tft->setFont(f);
	tft->setTextColor(col);
	tft->setCursor(x, it->y);
	tft->print(s);
}

void OwxRenderer::drawStatic(const OwxItem *it) {
	switch (it->kind) {
	case OWX_FILL: tft->fillScreen(it->c[0]); break;
	case OWX_PANEL:
		if (it->align & 1) tft->fillRoundRect(it->x, it->y, it->w, it->h, it->r, it->c[0]);
		if (it->align & 2) tft->drawRoundRect(it->x, it->y, it->w, it->h, it->r, it->c[1]);
		break;
	case OWX_LINE: tft->drawLine(it->x, it->y, it->w, it->h, it->c[0]); break;
	case OWX_TEXT: drawText(it, it->s1, it->c[0], NULL); break;
	}
}

void OwxRenderer::drawIcon(const OwxItem *it, bool ok) {
	uint16_t col = ok ? it->c[0] : it->c[1], bg = it->c[3];
	int x = it->x, y = it->y;
	switch (it->field) {
	case OWXI_GPS:
		tft->fillRect(x, y, 11, 11, bg);
		tft->drawCircle(x + 5, y + 5, 5, col);
		tft->fillCircle(x + 5, y + 5, 1, col);
		break;
	case OWXI_WIFI:
		tft->fillRect(x - 2, y - 1, 15, 11, bg);
		for (int r = 4; r <= 10; r += 3)
			for (int a = 225; a <= 315; a += 5) {
				float ra = radians(a);
				tft->drawPixel(x + 5 + lroundf(r * cosf(ra)), y + 9 + lroundf(r * sinf(ra)), col);
			}
		tft->drawFastVLine(x + 5, y + 8, 2, col);
		break;
	case OWXI_BLE:
		tft->fillRect(x, y, 8, 12, bg);
		tft->drawLine(x + 1, y + 3, x + 6, y + 8, col);
		tft->drawLine(x + 6, y + 8, x + 3, y + 10, col);
		tft->drawLine(x + 3, y + 10, x + 3, y, col);
		tft->drawLine(x + 3, y, x + 6, y + 3, col);
		tft->drawLine(x + 6, y + 3, x + 1, y + 8, col);
		break;
	case OWXI_BATT: {
		tft->fillRect(x, y, 16, 9, bg);
		tft->drawRect(x, y, 14, 9, col);
		tft->fillRect(x + 14, y + 3, 2, 3, col);
		int p = battPct(battMv());
		if (p > 0) tft->fillRect(x + 2, y + 2, 1 + 9 * p / 100, 5, col);
		} break;
	case OWXI_LOCK:
		tft->fillRect(x, y, 9, 11, bg);
		tft->drawCircle(x + 4, y + 4, 3, col);
		tft->fillRect(x, y + 4, 9, 7, col);
		break;
	}
}

void OwxRenderer::drawCompass(const OwxItem *it, int bearing) {
	int x = it->x, y = it->y, r = it->w;
	tft->fillCircle(x, y, r, it->c[1]);
	tft->drawCircle(x, y, r, it->c[0]);
	for (int a = 0; a < 360; a += 30) {
		float ra = radians(a);
		int r0 = r - (a % 90 == 0 ? 5 : 3);
		tft->drawLine(x + r0 * sinf(ra), y - r0 * cosf(ra), x + r * sinf(ra), y - r * cosf(ra), it->c[0]);
	}
	if (bearing < 0) return;
	float b = radians(bearing);
	int tx = x + (r - 7) * sinf(b), ty = y - (r - 7) * cosf(b);
	int lx = x + 6 * sinf(b - 2.5f), ly = y - 6 * cosf(b - 2.5f);
	int rx = x + 6 * sinf(b + 2.5f), ry = y - 6 * cosf(b + 2.5f);
	tft->fillTriangle(tx, ty, lx, ly, x, y, it->c[2]);
	tft->fillTriangle(tx, ty, x, y, rx, ry, it->c[2]);
}

/* rxStat[0] is the newest frame; drawn on the right like the mock-up. */
void OwxRenderer::drawHist(const OwxItem *it, const uint8_t *stat) {
	const int n = 18;
	int cw = (it->w - (n - 1)) / n;
	if (cw < 1) cw = 1;
	tft->fillRect(it->x, it->y, it->w, it->h, it->c[3]);
	for (int i = 0; i < n; i++) {
		uint8_t s = stat[n - 1 - i];
		uint16_t col = (s == 0 || s == 4) ? it->c[0] : (s == 2 ? it->c[1] : it->c[2]);
		int ch = (s == 0 || s == 4 || s == 2) ? it->h : max(1, it->h / 3);
		tft->fillRect(it->x + i * (cw + 1), it->y + it->h - ch, cw, ch, col);
	}
}

void OwxRenderer::drawDynamic(int idx, const OwxItem *it, bool force) {
	OwxCache *c = &cache[idx];
	char t[OWX_TXT];
	switch (it->kind) {
	case OWX_FIELD: {
		char v[OWX_TXT];
		fieldText(it->field, v, sizeof(v));
		if (*v && strcmp(v, "--") != 0)
			snprintf(t, sizeof(t), "%s%s%s", it->s2 ? it->s2 : "", v, it->s1 ? it->s1 : "");
		else
			snprintf(t, sizeof(t), "%s%s", it->s2 ? it->s2 : "", v);
		if (!force && strcmp(t, c->s) == 0) return;
		if (!force && *c->s) {   // erase the old text by printing it in the colour underneath
			OwxItem old = *it;
			old.align = 0; old.x = c->x;
			drawText(&old, c->s, it->c[3], NULL);
		}
		drawText(it, t, it->c[0], &c->x);
		strcpy(c->s, t);
		} break;
	case OWX_BADGE:
		fieldText(it->field, t, sizeof(t));
		if (!force && strcmp(t, c->s) == 0) return;
		strcpy(c->s, t);
		if (!*t) { tft->fillRect(it->x, it->y, it->w, it->h, it->c[3]); return; }
		tft->fillRect(it->x, it->y, it->w, it->h, it->c[3]);
		tft->fillRoundRect(it->x, it->y, it->w, it->h, it->r, it->c[0]);
		{
			const GFXfont *f = owxFonts[it->font];
			int asc = 0;
			if ('A' >= f->first && 'A' <= f->last) asc = -f->glyph['A' - f->first].yOffset;
			OwxItem tx = *it;
			tx.y = it->y + (it->h + asc) / 2;
			tx.align = 2;
			drawText(&tx, t, it->c[1], NULL);
		}
		break;
	case OWX_BAR: {
		float v = fieldNum(it->field);
		int fw = 0;
		if (!isnan(v) && it->hi != it->lo) {
			float frac = (v - it->lo) / (float)(it->hi - it->lo);
			frac = frac < 0 ? 0 : (frac > 1 ? 1 : frac);
			if (frac > 0) fw = max((int)it->h, (int)lroundf(it->w * frac));
		}
		if (!force && c->v == fw) return;
		c->v = fw;
		tft->fillRect(it->x, it->y, it->w, it->h, it->c[3]);
		tft->fillRoundRect(it->x, it->y, it->w, it->h, it->r, it->c[1]);
		if (fw) tft->fillRoundRect(it->x, it->y, fw, it->h, it->r, it->c[0]);
		} break;
	case OWX_HIST: {
		const uint8_t *st = sonde.si()->rxStat;
		int32_t key = 0;
		for (int i = 0; i < 18; i++) key = key * 31 + st[i] + 1;
		if (!force && c->v == key) return;
		c->v = key;
		drawHist(it, st);
		} break;
	case OWX_ICON: {
		bool ok = true;
		switch (it->field) {
		case OWXI_GPS: ok = gpsPos.valid; break;
		case OWXI_WIFI: ok = connected; break;
		case OWXI_BLE: ok = mysondyBleActive(); break;
		case OWXI_LOCK: ok = sonde.si()->lastState == 1; break;
		}
		int32_t key = ok ? 1 : 0;
		if (it->field == OWXI_BATT) key = battPct(battMv()) / 10;
		if (!force && c->v == key) return;
		c->v = key;
		drawIcon(it, ok);
		} break;
	case OWX_COMPASS: {
		float v = fieldNum(it->field);
		int b = isnan(v) ? -1 : (int)v;
		if (!force && c->v == b) return;
		c->v = b;
		drawCompass(it, b);
		// labels placed on the compass face ("N") were painted over: put them back
		for (int j = idx + 1; j < scr->n; j++)
			if (scr->items[j].kind == OWX_TEXT) drawStatic(&scr->items[j]);
		} break;
	}
}

void OwxRenderer::splashMono() {
	if (!tft) return;
	OWX_LOCK();
	tft->fillRect(0, 0, tft->width(), tft->height(), 0);
	const GFXfont *big = &InterBold18, *mid = &InterSemiBold12, *small = &InterMedium9;
	int W = tft->width();
	int w1 = textWidth(big, "OpenWX"), w2 = textWidth(mid, "TTGO"), gap = 5;
	int x = (W - (w1 + gap + w2)) / 2;
	tft->setTextColor(0xffff);
	tft->setFont(big); tft->setCursor(x, 18); tft->print("OpenWX");
	tft->setFont(mid); tft->setCursor(x + w1 + gap, 18); tft->print("TTGO");
	tft->drawFastHLine(0, 24, W, 0xffff);
	static const char *const credits[] = { "(C) DL2MF@darc.de", "Based on rdzTTGOsonde", "by H. Reiser, DL9RDZ" };
	tft->setFont(small);
	for (int i = 0; i < 3; i++) {
		tft->setCursor((W - textWidth(small, credits[i])) / 2, 37 + 12 * i);
		tft->print(credits[i]);
	}
	if (flushFn) flushFn();
	full = true;
	OWX_UNLOCK();
}

void OwxRenderer::update() {
	if (!set || !scr) return;
	calcGeo();
	OWX_LOCK();
	bool force = full;
	if (full) {
		memset(cache, 0, sizeof(cache));
		for (int i = 0; i < OWX_MAXITEMS; i++) cache[i].v = INT32_MIN;
		for (int i = 0; i < scr->n; i++) drawStatic(&scr->items[i]);
		full = false;
	}
	for (int i = 0; i < scr->n && i < OWX_MAXITEMS; i++) drawDynamic(i, &scr->items[i], force);
	if (flushFn) flushFn();
	OWX_UNLOCK();
}
