// FLARM cone display: TEST FIRMWARE with simulated traffic. Not for use in flight.
// BOOT button: skip to the next scene. Swipe sideways: cone, compass, settings.
#include <Arduino.h>
#include <lvgl.h>
#include "cone.h"
#include "flarm.h"
#include "ground.h"
#include "panel.h"
#include "port.h"
#include "sender.h"
#include "settings.h"
#include "sim.h"
#include "sound.h"
#include "touch.h"
#include "traffic.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static const int BOOT_BTN = 0;
// Longest wait, in ms, when a computer is connected but not reading. NEVER 0: the USB library counts down
// from it, so 0 wraps round and freezes the whole display, alarms included.
static const uint32_t USB_WAIT_MS = 1;
static const uint32_t DATA_TIMEOUT_MS = 3500;  // PFLAU arrives every second, 1.8 s at most
static const uint32_t GPS_GRACE_MS = 5000;

static const uint32_t ALARM_HOLD_MS = 5000;     // stay on the cone this long after an alarm or fault
static const float MIN_TRACK_KT = 8;            // slower than this, GPS track is mostly noise
static const uint32_t SETTINGS_IDLE_MS = 30000;  // settings close by themselves

static lv_img_dsc_t coneFull, coneDim, drum;
static lv_obj_t *view;
static FlarmParser parser;
static Sim sim;
static Traffic traffic;
static Touch touch;
static Sound sound;
static Settings settings;
enum Screen { CONE, COMPASS, SETTINGS, SCREENS };
static int page = CONE, pageBefore = CONE;        // screen the pilot chose, and the one before the settings
static Screen screen = CONE;                      // screen shown: an alarm overrides the choice
static float speedKt = 0, altM = 0, shownKt = 0, shownAlt = 0;
static uint32_t speedAt = 0, altAt = 0, coneUntil = 0, alarmUntil = 0;
static Port port;
static FlarmParser portParser;                    // its own, so noise on the pin cannot spoil USB data
static Ground ground;                            // ground level at the take-off point, in GPS altitude
static Ground groundP;                           // the same in pressure altitude, if the device has a sensor
static float pressM = 0, shownPress = 0;
static uint32_t pressAt = 0;
static Sender device;                            // what is sending the live data
static uint32_t portAt = 0;                       // last sentence received on the data port
static uint32_t usbAt = 0;                        // last sentence received over USB
static uint32_t settingsAt = 0, tappedAt = 0;
static int tapped = -1;
static bool saveFailed = false;
static bool fresh(uint32_t at) { return at && millis() - at < 5000; }
static const int SHOW_MAX = 8;                    // more than this is clutter on a 44 mm screen

static Pflau fix;                                 // latest sentence
static bool haveFix = false;
static uint32_t fixAt = 0, gpsOkAt = 0;
static Motion target;                             // the PFLAU target, north-referenced when own track is known
static bool targetNorth = false;
static float sb, sd, sv;                          // what is drawn: bearing, distance, height
static bool overhead = false;
static bool inCone = false, readoutLow = true;
static uint32_t frames = 0;
static volatile uint32_t sendUs = 0;              // time the second core spends sending pixels
static uint32_t frameUs = 0;                      // time per frame on this core, including any waiting
static uint8_t *shot = nullptr;                   // screen copy for the USB capture command
static volatile bool shooting = false;

static const uint32_t LEVEL[4] = {0xb9c4c8, 0xffe14a, 0xff9a1f, 0xff3b30};

// ---------- drawing helpers ----------
static lv_draw_ctx_t *ctx;

// Copies a full-screen picture straight into LVGL's buffer, which is much faster than lv_draw_img.
static void background(const lv_img_dsc_t &img) {
  const lv_area_t *c = ctx->clip_area, *b = ctx->buf_area;
  const int stride = lv_area_get_width(b), n = lv_area_get_width(c) * 2;
  for (int y = c->y1; y <= c->y2; y++)
    memcpy((lv_color_t *)ctx->buf + (y - b->y1) * stride + (c->x1 - b->x1), img.data + (y * SZ + c->x1) * 2, n);
}
// The full outer alarm ring, drawn row by row with soft edges. LVGL's arc is slow at this size.
static void alarmRing(uint32_t col) {
  const float RO = 232, RI = 220;
  const lv_color_t full = lv_color_hex(col);
  const lv_area_t *c = ctx->clip_area, *b = ctx->buf_area;
  const int stride = lv_area_get_width(b);
  for (int y = c->y1; y <= c->y2; y++) {
    lv_color_t *row = (lv_color_t *)ctx->buf + (y - b->y1) * stride - b->x1;
    float dy = y - CC, o2 = (RO + 1) * (RO + 1) - dy * dy, i2 = (RI - 1) * (RI - 1) - dy * dy;
    if (o2 <= 0) continue;
    int out = (int)sqrtf(o2), in = i2 > 0 ? (int)sqrtf(i2) : -1;
    for (int dx = max(in, 0); dx <= out; dx++) {
      float r = sqrtf((dx + 0.5f) * (dx + 0.5f) + dy * dy);
      float a = min(constrain(RO - r + 0.5f, 0.0f, 1.0f), constrain(r - RI + 0.5f, 0.0f, 1.0f));
      if (a <= 0) continue;
      const int xs[2] = {233 + dx, 232 - dx};
      for (int x : xs)
        if (x >= c->x1 && x <= c->x2) row[x] = a >= 1 ? full : lv_color_mix(full, row[x], (uint8_t)(a * 255));
    }
  }
}

static void text(const char *s, float cy, const lv_font_t *f, uint32_t col, float cx = CC) {
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.font = f;
  d.color = lv_color_hex(col);
  d.align = LV_TEXT_ALIGN_CENTER;
  lv_coord_t h = lv_font_get_line_height(f);
  lv_area_t a = {(lv_coord_t)(cx - 200), (lv_coord_t)(cy - h / 2), (lv_coord_t)(cx + 200), (lv_coord_t)(cy + h / 2)};
  lv_draw_label(ctx, &d, &a, s, nullptr);
}
static void line(float x1, float y1, float x2, float y2, float w, uint32_t col) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.width = w;
  d.color = lv_color_hex(col);
  d.round_start = d.round_end = 1;
  lv_point_t a = {(lv_coord_t)lroundf(x1), (lv_coord_t)lroundf(y1)}, b = {(lv_coord_t)lroundf(x2), (lv_coord_t)lroundf(y2)};
  lv_draw_line(ctx, &d, &a, &b);
}
static void box(float x1, float y1, float x2, float y2, int radius, uint32_t bg, lv_opa_t opa, int bw = 0, uint32_t bcol = 0) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = radius;
  d.bg_color = lv_color_hex(bg);
  d.bg_opa = opa;
  d.border_width = bw;
  d.border_color = lv_color_hex(bcol);
  d.border_opa = bw ? LV_OPA_COVER : LV_OPA_TRANSP;
  lv_area_t a = {(lv_coord_t)x1, (lv_coord_t)y1, (lv_coord_t)x2, (lv_coord_t)y2};
  lv_draw_rect(ctx, &d, &a);
}
static void disc(float x, float y, float r, uint32_t bg, lv_opa_t opa, int bw = 0, uint32_t bcol = 0) {
  box(x - r, y - r, x + r, y + r, LV_RADIUS_CIRCLE, bg, opa, bw, bcol);
}
static void tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t col) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = lv_color_hex(col);
  d.bg_opa = LV_OPA_COVER;
  lv_point_t p[3] = {{(lv_coord_t)x1, (lv_coord_t)y1}, {(lv_coord_t)x2, (lv_coord_t)y2}, {(lv_coord_t)x3, (lv_coord_t)y3}};
  lv_draw_triangle(ctx, &d, p);
}
static void arc(float r, float from, float to, int w, uint32_t col) {
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.width = w;
  d.color = lv_color_hex(col);
  lv_point_t c = {(lv_coord_t)CC, (lv_coord_t)CC};
  auto norm = [](float a) { int i = (int)lroundf(a) % 360; return (uint16_t)(i < 0 ? i + 360 : i); };
  if (to - from >= 360) lv_draw_arc(ctx, &d, &c, r, 0, 360);
  else lv_draw_arc(ctx, &d, &c, r, norm(from), norm(to));
}
static void glider(float x, float y, float s, uint32_t col) {
  float w = max(3.0f, s * 0.11f);
  line(x - s, y - s * .16f, x - s * .45f, y - s * .03f, w, col);
  line(x - s * .45f, y - s * .03f, x + s * .45f, y - s * .03f, w, col);
  line(x + s * .45f, y - s * .03f, x + s, y - s * .16f, w, col);
  line(x, y, x, y - s * .42f, w, col);
  line(x - s * .26f, y - s * .42f, x + s * .26f, y - s * .42f, w, col);
  disc(x, y, s * .17f, col, LV_OPA_COVER);
}
static void heightText(float v, float cy, const lv_font_t *f, uint32_t col) {
  const bool feet = settings.v[HEIGHT] == 1;
  int m = feet ? lroundf(fabsf(v) * 3.28084f / 50) * 50 : lroundf(fabsf(v) / 10) * 10;
  if (m == 0) { text("Same height", cy, &lv_font_montserrat_20, col); return; }
  char s[16];
  snprintf(s, sizeof(s), feet ? "%d ft" : "%d m", m);
  lv_point_t sz;
  lv_txt_get_size(&sz, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  text(s, cy, f, col, CC + 16);
  float x = CC + 16 - sz.x / 2 - 20, k = v > 0 ? -1 : 1;  // up when the target is higher
  tri(x, cy + k * 11, x - 12, cy - k * 9, x + 12, cy - k * 9, col);
}
static void distText(char *s, size_t n, float d) {
  if (d >= 1000) snprintf(s, n, "%.1f km", d / 1000);
  else snprintf(s, n, "%d m", (int)lroundf(d / 10) * 10);
}
// Where to draw a target: bearing across, height angle up. Height angle is doubled on purpose.
static void place(float b, float d, float v, float &x, float &y) {
  float el = atan2f(v, max(d, 1.0f)) * RAD_TO_DEG * 2;
  float a = max(hypotf(b, el), 0.001f), r = ringR(a);
  x = CC + r * b / a;
  y = CC - r * el / a;
}
static const char *sideName(float b) {
  float a = fabsf(b);
  if (a > 165) return "Behind";
  if (a > 120) return b < 0 ? "Behind left" : "Behind right";
  return b < 0 ? "Left" : "Right";
}

// Grey aircraft: a glider inside the cone, a dot on the rim outside it. Closer is larger.
static void drawNearby(float b, float d, float v) {
  float near = constrain((4000 - d) / 3500, 0.0f, 1.0f);
  if (fabsf(b) <= CONE_DEG) {
    float x, y;
    place(b, d, v, x, y);
    glider(x, y, 14 + 12 * near, LEVEL[0]);
  } else {
    float a = b * DEG_TO_RAD;
    disc(CC + sinf(a) * (CONE_R + 40), CC - cosf(a) * (CONE_R + 40), 6 + 4 * near, LEVEL[0], LV_OPA_COVER);
  }
}

static void setBrightness(uint8_t v);
static uint32_t boostAt = 0;
static const uint32_t BOOST_MS = 5 * 60 * 1000;  // how long the panel can safely stay in this mode is not published

// ---------- the screen ----------
enum Mode { LOST, NO_GPS, CLEAR, MESSAGE, AHEAD, OUTSIDE, PASSING };

static Mode mode() {
  uint32_t now = millis();
  if (!haveFix || now - fixAt > DATA_TIMEOUT_MS) return LOST;
  if (now - gpsOkAt > GPS_GRACE_MS) return NO_GPS;
  if (fix.level == 0) return CLEAR;
  if (fix.type == 3 || fix.type >= 0x10 || !fix.hasBearing) return MESSAGE;
  if (overhead) return PASSING;
  return inCone ? AHEAD : OUTSIDE;
}

// Decided once per frame. LVGL draws in bands, so deciding while drawing could split a frame in two.
static Mode shownMode = LOST;
static bool flash = false;

static bool trackUsable() { return traffic.track.ok() && fresh(speedAt) && speedKt >= MIN_TRACK_KT; }
static uint32_t shade(uint32_t col, float k) {  // fades a colour towards the drum's dark edge
  Rgb c = mix(hex(0x07161e), hex(col), k);
  return (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | (uint32_t)c.b;
}
// Ticks and labels on a drum of radius r, seen from the front. top = where the ticks hang from.
static void tape(float r, float maxDeg, float top, float tick, float labelY, bool big) {
  const float trk = traffic.track.shown;
  for (int deg = 0; deg < 360; deg += 5) {
    if (!big && deg % 10) continue;
    float off = wrap180(deg - trk);
    if (fabsf(off) > maxDeg) continue;
    float x = CC + r * sinf(off * DEG_TO_RAD), k = big ? cosf(off * DEG_TO_RAD) : 1;
    line(x, top, x, top + tick * (deg % 30 == 0 ? 1 : deg % 10 == 0 ? 0.75f : 0.45f), deg % 30 == 0 ? 4 : 2, shade(0xdcebf0, k));
    if (deg % 30 || fabsf(off) > maxDeg - (big ? 12 : 7)) continue;
    char s[8];
    if (deg % 90 == 0) snprintf(s, sizeof(s), "%c", "NESW"[deg / 90]);
    else snprintf(s, sizeof(s), "%d", deg);
    text(s, labelY, !big ? &lv_font_montserrat_20 : deg % 90 ? &lv_font_montserrat_28 : &lv_font_montserrat_44, shade(deg % 90 ? 0xffffff : 0xffe14a, k), x);
  }
}
static void smallTape() {
  if (!trackUsable()) return;
  box(CC - 114, 364, CC + 114, 412, 12, 0x04121a, LV_OPA_90, 2, 0x3f93b3);
  tape(146, 46, 369, 12, 396, false);
  tri(CC, 378, CC - 9, 362, CC + 9, 362, 0xffffff);
}
static void drawCompass() {
  char s[32];
  background(drum);
  snprintf(s, sizeof(s), "GROUND SPEED  %s", settings.name(SPEED));
  text(s, 62, &lv_font_montserrat_20, 0xb9c4c8);
  if (fresh(speedAt)) snprintf(s, sizeof(s), "%d", (int)lroundf(shownKt * settings.speedPerKt()));
  else strcpy(s, "---");
  text(s, 106, &lv_font_montserrat_48, 0xffffff);

  const bool ok = trackUsable();
  if (ok) tape(DRUM_R, 74, DRUM_TOP + 4, 34, 233, true);
  tri(CC, DRUM_TOP + 14, CC - 16, DRUM_TOP - 14, CC + 16, DRUM_TOP - 14, 0xff9a1f);
  box(CC - 92, 284, CC + 92, 330, 12, 0x04121a, LV_OPA_COVER, 2, 0x3f93b3);
  if (ok) snprintf(s, sizeof(s), "TRK %03d\xC2\xB0", ((int)lroundf(traffic.track.shown) + 360) % 360);
  else strcpy(s, "TRK ---");
  text(s, 308, &lv_font_montserrat_28, 0xffffff);

  // Two heights that must not be confused, so they differ in colour as well as in label.
  // QFE is taken from pressure, which is steadier, and from GPS when there is none. The label says which.
  const bool qfe = settings.qfe, byPressure = qfe && fresh(pressAt) && groundP.ok(), known = !qfe || byPressure || ground.ok();
  const uint32_t heightCol = qfe ? 0x7fe3a1 : 0xffffff;
  const float h = byPressure ? groundP.above(shownPress) : qfe ? ground.above(shownAlt) : shownAlt;
  const int left = (fresh(pressAt) ? groundP : ground).left(millis());
  if ((byPressure || fresh(altAt)) && known) snprintf(s, sizeof(s), "%d", (int)lroundf(h * settings.altPerM() / 10) * 10);
  else strcpy(s, "---");
  text(s, 366, &lv_font_montserrat_48, heightCol);
  if (known) snprintf(s, sizeof(s), byPressure ? "QFE PRESSURE  %s" : qfe ? "QFE GPS  %s" : "GPS ALTITUDE  %s", settings.name(ALTITUDE));
  else if (left > 0) snprintf(s, sizeof(s), "QFE SETTING  %d s", left);
  else strcpy(s, "QFE NOT SET");
  text(s, 408, &lv_font_montserrat_20, qfe ? heightCol : 0xb9c4c8);
}
// The device recognised, or else the one chosen in the settings, or else FLARM.
static const char *deviceName() {
  int k = device.kind() ? device.kind() : settings.v[SOURCE];
  return CHOICE[SOURCE].names[k ? k : Sender::FLARM];
}
// Settings: eight tiles, two across. A tap moves to the next value.
static const int TILE_W = 158, TILE_H = 74, TILE_GAP = 6, TILE_TOP = 78;
static void tileAt(int i, int &x, int &y, int &w, int &h) {
  w = TILE_W;
  h = TILE_H;
  x = i % 2 ? 233 + TILE_GAP / 2 : 233 - TILE_GAP / 2 - TILE_W;
  y = TILE_TOP + i / 2 * (TILE_H + TILE_GAP);
}
static void drawSettings(uint32_t now) {
  box(0, 0, SZ - 1, SZ - 1, 0, 0, LV_OPA_COVER);
  text("Settings", 58, &lv_font_montserrat_28, 0xdcebf0);
  for (int i = 0; i < CHOICES; i++) {
    int x, y, w, h;
    tileAt(i, x, y, w, h);
    bool lit = i == tapped && now - tappedAt < 200;
    box(x, y, x + w, y + h, 14, lit ? 0x2b6d88 : 0x0d2a38, LV_OPA_COVER, 2, 0x3f93b3);
    const char *label = CHOICE[i].label, *value = settings.name(i);
    uint32_t labelCol = 0xb9c4c8;
    if (i == SOURCE && device.kind() && !settings.demo()) {
      if (!settings.v[i]) { label = "Input (auto)"; value = deviceName(); }
      else if (settings.v[i] != device.kind()) {   // the data is used all the same
        label = device.kind() == Sender::SOFTRF ? "Found SoftRF" : "Found FLARM";
        labelCol = LEVEL[2];
      }
    }
    text(label, y + 20, &lv_font_montserrat_20, labelCol, x + TILE_W / 2);
    text(value, y + 50, &lv_font_montserrat_28, i == VOLUME && !settings.v[i] ? LEVEL[2] : 0xffffff, x + TILE_W / 2);
  }
  if (saveFailed) text("Could not save", 422, &lv_font_montserrat_20, LEVEL[2]);
  else text("Swipe to close", 422, &lv_font_montserrat_20, 0xb9c4c8);
}
static void startDemo() { sim.begin(); ground.set(sim.altitude(0) - 300); }  // as if launched to 300 m
// Drops the old data at once, so nothing simulated is left on screen without the SIM label, or the other way round.
static void switchDemo() {
  haveFix = false;
  speedAt = altAt = pressAt = 0;
  usbAt = 0;
  device = Sender();
  traffic = Traffic();
  ground = groundP = Ground();
  if (settings.demo()) { startDemo(); return; }
  page = CONE;                                     // straight to what is left to show
}
static void onGesture(Gesture g, int x, int y, uint32_t now) {
  if ((int32_t)(now - alarmUntil) < 0) return;    // ignored during an alarm and just after it
  if (g == TAP) {
    if (screen == COMPASS && y >= 336 && x >= 113 && x <= 353) {  // the height and its label
      settings.toggleQfe();
      Serial.printf("# height %s\n", settings.qfe ? "QFE" : "altitude");
    }
    if (screen != SETTINGS) return;
    settingsAt = now;
    for (int i = 0; i < CHOICES; i++) {
      int tx, ty, w, h;
      tileAt(i, tx, ty, w, h);
      if (x < tx || x > tx + w || y < ty || y > ty + h) continue;
      saveFailed = !settings.next(i);
      tapped = i;
      tappedAt = now;
      if (i == VOLUME) { sound.setVolume(settings.v[VOLUME]); sound.sample(); }
      if (i == BRIGHTNESS) setBrightness(settings.brightness());
      if (i == SOURCE && settings.v[i]) port.prefer(settings.firstSpeed());
      if (i == DEMO) switchDemo();
      Serial.printf("# set %s %s%s\n", CHOICE[i].key, settings.name(i), saveFailed ? " NOT SAVED" : "");
    }
    return;
  }
  const bool fault = (int32_t)(now - coneUntil) < 0;
  if (page == SETTINGS) page = g == SWIPE_RIGHT ? COMPASS : CONE;
  else {
    int to = (page + (g == SWIPE_LEFT ? 1 : SCREENS - 1)) % SCREENS;
    if (fault) to = SETTINGS;                      // the compass has nothing to show without data
    if (to == SETTINGS) { pageBefore = page; settingsAt = now; saveFailed = false; }
    page = to;
  }
  Serial.printf("# page %d\n", page);
}
// Decide what this frame shows and sounds. An alarm or a new fault always wins over the chosen screen.
static void prepareFrame(uint32_t now) {
  const Mode before = shownMode;
  static bool hadData = false;
  shownMode = mode();
  const bool isFault = shownMode == LOST || shownMode == NO_GPS;
  const bool alarm = !isFault && shownMode != CLEAR;
  if (alarm) alarmUntil = now + ALARM_HOLD_MS;
  sound.level = alarm ? fix.level : 0;
  if (isFault && before != LOST && before != NO_GPS && hadData) sound.fault();
  if (!isFault) hadData = true;
  flash = now % 700 < 420;
  if (shownMode != CLEAR || !fix.gps) coneUntil = now + ALARM_HOLD_MS;
  if (page == SETTINGS && (alarm || (isFault && before == CLEAR) || (int32_t)(now - settingsAt) > (int32_t)SETTINGS_IDLE_MS)) page = pageBefore;
  screen = page == SETTINGS ? SETTINGS : page == COMPASS && (int32_t)(now - coneUntil) >= 0 ? COMPASS : CONE;
  sim.hold = screen == SETTINGS;
}

static void drawView(lv_event_t *e) {
  ctx = lv_event_get_draw_ctx(e);
  const Mode m = shownMode;
  if (screen == SETTINGS) drawSettings(millis());
  else if (screen == COMPASS) drawCompass();
  else background(m == CLEAR || m == AHEAD ? coneFull : coneDim);

  const bool muted = settings.v[VOLUME] == 0;
  const char *source = settings.demo() ? "SIM" : fresh(usbAt) ? "USB" : nullptr;
  if (muted) text("MUTED", 25, &lv_font_montserrat_20, LEVEL[2], source ? CC + 27 : CC);
  if (source) text(source, 25, &lv_font_montserrat_20, 0xffffff, muted ? CC - 38 : CC);  // simulated traffic must never pass for real
  if (screen != CONE) return;
  char s[32];
  const uint32_t col = LEVEL[fix.level];
  distText(s, sizeof(s), sd);

  if (m == LOST || m == NO_GPS) {
    line(105, 105, 361, 361, 12, 0xff3b30);
    line(361, 105, 105, 361, 12, 0xff3b30);
    box(66, 184, 400, 282, 0, 0, LV_OPA_COVER);
    snprintf(s, sizeof(s), "No %s data", deviceName());
    text(m == LOST ? s : "No GPS fix", 216, &lv_font_montserrat_40, 0xffffff);
    snprintf(s, sizeof(s), "%s cannot warn", deviceName());
    // Whole sentences, but never PFLAU: the sender is connected and its traffic output is off.
    const uint32_t heardAt = max(portAt, usbAt);
    const bool noTraffic = !settings.demo() && heardAt && millis() - heardAt < 2500;
    text(m == NO_GPS ? s : port.unreadable() ? "Signal found, not readable" : noTraffic ? "Data found, but no traffic" : "Check cable and power", 260, &lv_font_montserrat_20, 0xffffff);
    return;
  }
  if (m == CLEAR) {
    const bool all = traffic.track.ok();
    if (all) {
      const Aircraft *a[SHOW_MAX];
      for (int i = traffic.nearest(a, SHOW_MAX, settings.rangeM()) - 1; i >= 0; i--) drawNearby(traffic.bearing(*a[i]), a[i]->m.dist(), a[i]->m.s[2]);
    }
    // PFLAU repeats one of them; draw it only if it wasn't in the list above
    if (fix.hasBearing && fix.hasDist && !(all && traffic.lists(fix.id, target))) drawNearby(sb, sd, sv);
    // Never say "No alarm" while FLARM is without GPS: it cannot warn then.
    if (fix.gps) smallTape();
    if (fix.gps) text("No alarm", CC + 104, &lv_font_montserrat_28, 0xdcebf0);
    else text("GPS lost", CC + 112, &lv_font_montserrat_28, LEVEL[2]);
    return;
  }
  if (fix.level == 3) alarmRing(flash ? col : 0x5a0f0b);

  if (m == MESSAGE) {
    text(fix.type == 3 ? "Obstacle" : fix.type >= 0x10 ? "Alert zone" : "Traffic", CC - 50, &lv_font_montserrat_44, col);
    if (fix.type == 2 || fix.type == 4) text("Direction unknown", CC - 6, &lv_font_montserrat_28, 0xffffff);
    if (fix.type < 0x10 && fix.hasDist) text(s, CC + 40, &lv_font_montserrat_44, 0xffffff);
    if (fix.type == 2 && fix.hasVert) heightText(sv, CC + 86, &lv_font_montserrat_28, col);
  } else if (m == PASSING) {  // nearly straight above or below, where a clock position means nothing
    float k = sv > 0 ? -1 : 1;
    tri(CC, CC - 60 + k * 46, CC - 52, CC - 60 - k * 34, CC + 52, CC - 60 - k * 34, col);
    text(sv > 0 ? "Above" : "Below", CC + 16, &lv_font_montserrat_44, 0xffffff);
    char h[16];
    if (settings.v[HEIGHT] == 1) snprintf(h, sizeof(h), "%d ft", (int)lroundf(fabsf(sv) * 3.28084f / 50) * 50);
    else snprintf(h, sizeof(h), "%d m", (int)lroundf(fabsf(sv) / 10) * 10);
    text(h, CC + 66, &lv_font_montserrat_44, col);
  } else if (m == AHEAD) {
    float x, y, size = constrain(56 - sd * 0.036f, 24.0f, 50.0f);
    place(sb, sd, sv, x, y);
    float off = hypotf(x - CC, y - CC), lim = 191 - size;  // keep the marker clear of the rim and the SIM label
    if (off > lim) { x = CC + (x - CC) * lim / off; y = CC + (y - CC) * lim / off; }
    line(CC, CC, x, y, 4, col);
    disc(x, y, size + 4, 0, LV_OPA_80, fix.level == 3 ? 9 : 6, col);
    glider(x, y + size * .1f, size * .78f, fix.level == 3 ? 0xffffff : col);
    if (y < CC) readoutLow = true;             // keep the numbers away from the target,
    else if (y > CC + 24) readoutLow = false;  // without flickering between the two places
    float Y = readoutLow ? CC + 112 : CC - 112;
    box(CC - 90, Y - 46, CC + 90, Y + 44, 16, 0, LV_OPA_90);
    text(s, Y - 18, &lv_font_montserrat_40, 0xffffff);
    if (fix.hasVert) heightText(sv, Y + 22, &lv_font_montserrat_28, col);
  } else {
    arc(CONE_R + 15, sb - 114, sb - 66, 9, col);
    float c = cosf(sb * DEG_TO_RAD), n = sinf(sb * DEG_TO_RAD);
    auto X = [&](float x, float y) { return CC + x * c - y * n; };
    auto Y = [&](float x, float y) { return CC + x * n + y * c; };
    tri(X(0, -229), Y(0, -229), X(-40, -187), Y(-40, -187), X(40, -187), Y(40, -187), fix.level == 3 && !flash ? 0xff8a82 : col);
    int clk = ((int)lroundf(sb / 30) + 12) % 12;
    char o[16];
    snprintf(o, sizeof(o), "%d o'clock", clk ? clk : 12);
    text(o, CC - 64, &lv_font_montserrat_44, col);
    text(sideName(sb), CC - 20, &lv_font_montserrat_28, 0xffffff);
    text(s, CC + 32, &lv_font_montserrat_44, 0xffffff);
    if (fix.hasVert) heightText(sv, CC + 80, &lv_font_montserrat_28, col);
  }
}

// ---------- data ----------
static void updateShown() {
  sb = wrap180(target.bearing() - (targetNorth ? traffic.track.shown : 0));
  sd = target.dist();
  sv = target.s[2];
}
static void ease(float &shown, float want, float k, bool jump) { shown = jump ? want : shown + (want - shown) * k; }
static void onFix(const Pflau &p) {
  // Storing the target north-referenced lets it stay put on the ground while the own aircraft turns.
  bool north = traffic.track.ok() && p.hasBearing;
  bool fresh = !haveFix || millis() - fixAt > DATA_TIMEOUT_MS || strcmp(p.id, fix.id) || north != targetNorth;
  if (fresh) target.reset();
  targetNorth = north;
  fix = p;
  haveFix = true;
  fixAt = millis();
  if (p.gps) gpsOkAt = fixAt;
  float a = (p.bearing + (north ? traffic.track.raw : 0)) * DEG_TO_RAD;
  target.report(p.dist * cosf(a), p.dist * sinf(a), p.vert);
  if (fresh) { updateShown(); inCone = fabsf(sb) <= CONE_DEG; overhead = false; }
}
static void smooth() {
  static uint32_t last = millis();
  uint32_t now = millis();
  float dt = (now - last) / 1000.0f;
  float k = 1 - expf(-dt / TAU);
  last = now;
  traffic.step(k);
  const float slow = 1 - expf(-dt / 0.5f);
  static bool had = false;                        // first value, or first after a gap: show it at once
  ease(shownKt, speedKt, slow, !had);
  ease(shownAlt, altM, slow, !had || fabsf(altM - shownAlt) > 100);
  had = fresh(speedAt) && fresh(altAt);
  static bool hadP = false;
  ease(shownPress, pressM, slow, !hadP || fabsf(pressM - shownPress) > 100);
  hadP = fresh(pressAt);
  target.step(k);
  updateShown();
  inCone = fabsf(sb) <= (inCone ? CONE_DEG + 4 : CONE_DEG);
  overhead = fix.hasVert && fix.hasDist && fabsf(sv) > 15 && fabsf(sv) > sd * (overhead ? 0.8f : 1.0f);
}

// ---------- LVGL plumbing ----------
// Pixels are sent by a task on the other core, so the next band can be drawn meanwhile.
struct Band { lv_disp_drv_t *drv; lv_area_t a; const uint8_t *px; uint8_t brightness; };  // px empty: brightness
static QueueHandle_t bands;

static void sender(void *) {
  Band b;
  for (;;) {
    xQueueReceive(bands, &b, portMAX_DELAY);
    if (!b.px) {
      panel::brightness(b.brightness);
      panel::sunlight(b.a.x1, b.a.x2);
      continue;
    }
    uint32_t t = micros();
    panel::push(b.a.x1, b.a.y1, lv_area_get_width(&b.a), lv_area_get_height(&b.a), b.px);
    sendUs += micros() - t;
    lv_disp_flush_ready(b.drv);
  }
}
static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *px) {
  if (shooting)
    for (int y = a->y1; y <= a->y2; y++)
      memcpy(shot + (y * SZ + a->x1) * 2, px + (y - a->y1) * (a->x2 - a->x1 + 1), (a->x2 - a->x1 + 1) * 2);
  if (lv_disp_flush_is_last(d)) frames++;
  Band b = {d, *a, (const uint8_t *)px, 0};
  xQueueSend(bands, &b, portMAX_DELAY);
}
static void setBrightness(uint8_t v) {  // goes through the sender, as only one core may talk to the panel
  Band b = {nullptr, {}, nullptr, v};
  b.a.x1 = settings.sun();
  b.a.x2 = settings.boost();
  boostAt = millis();
  xQueueSend(bands, &b, portMAX_DELAY);
}
static void rounder(lv_disp_drv_t *, lv_area_t *a) {  // the panel needs even start, odd end
  a->x1 &= ~1; a->y1 &= ~1;
  a->x2 |= 1;  a->y2 |= 1;
}
static void halt(const char *why) {
  for (;;) { Serial.printf("# FATAL: %s\n", why); delay(2000); }
}

// Start-up check that bypasses LVGL: red, green, blue, white from top to bottom, for 3 seconds.
static void colourBars(uint16_t *buf) {
  static const uint16_t BAR[4] = {0x00F8, 0xE007, 0x1F00, 0xFFFF};  // byte-swapped RGB565
  for (int y = 0; y < SZ; y += 2) {
    for (int i = 0; i < SZ * 2; i++) buf[i] = BAR[min(3, y / 117)];
    panel::push(0, y, SZ, 2, (const uint8_t *)buf);
  }
  Serial.println("# colour bars");
  delay(3000);
}

// Test commands over USB: "g <scene> <seconds>" jumps to a moment, "s" sends the current screen.
static void capture() {
  if (!shot) shot = (uint8_t *)ps_malloc(SZ * SZ * 2);
  if (!shot) return;
  shooting = true;
  lv_obj_invalidate(view);
  lv_refr_now(nullptr);
  shooting = false;
  const Aircraft *a[SHOW_MAX];
  int c = traffic.nearest(a, SHOW_MAX, settings.rangeM());
  static const char *M[] = {"LOST", "NO_GPS", "CLEAR", "MESSAGE", "AHEAD", "OUTSIDE", "PASSING"};
  Serial.setTxTimeoutMs(1000);
  Serial.printf("\n# SHOT page %d %s level %d fix %.0f %.0f %.0f shown %.1f %.0f %.0f |", screen, M[mode()], fix.level, fix.bearing, fix.dist, fix.vert, sb, sd, sv);
  for (int i = 0; i < c; i++) Serial.printf(" %s %.0f %.0f %.0f", a[i]->id + 5, traffic.bearing(*a[i]), a[i]->m.dist(), a[i]->m.s[2]);
  Serial.println();
  for (size_t i = 0; i < SZ * SZ * 2;) {
    size_t n = Serial.write(shot + i, min((size_t)1024, SZ * SZ * 2 - i));
    if (!n) break;
    i += n;
  }
  Serial.setTxTimeoutMs(USB_WAIT_MS);
}
// Compares what is drawn with where the simulated aircraft really are at this moment.
static void telemetry() {
  float t = sim.time(), n, e, h, tr = sim.track(t);
  Sim::State q = sim.threat(t);
  sim.other(0, n, e, h);
  float want = atan2f(e, n) * RAD_TO_DEG - tr, got = NAN;
  for (auto &a : traffic.list) if (a.used && !strcmp(a.id, "DD0001")) got = traffic.bearing(a);
  Serial.printf("# T %d %.2f mode %d lvl %d threat %.1f %.0f %.0f shown %.1f %.0f %.0f near %.2f screen %d trk %.1f %.1f kt %.0f %.0f alt %.0f %.0f snd %d beeps %u %u %u faults %u\n", sim.current(), t, mode(), fix.level, q.b, q.d, q.v, sb, sd, sv, wrap180(got - want),
                screen, wrap180(tr), traffic.track.shown, sim.speed(t), shownKt, sim.altitude(t), shownAlt,
                sound.level, sound.beeps[1], sound.beeps[2], sound.beeps[3], sound.faults);
}
static void printSettings() {
  Serial.printf("# up %lu s, settings:", (unsigned long)millis() / 1000);
  for (int i = 0; i < CHOICES; i++) Serial.printf(" %s=%s", CHOICE[i].key, settings.name(i));
  Serial.printf(" height=%s\n", settings.qfe ? "QFE" : "altitude");
  if (ground.ok()) Serial.printf("# ground level %.0f m\n", altM - ground.above(altM));
  else Serial.printf("# ground level not known, %d s left\n", ground.left(millis()));
  if (!fresh(pressAt)) Serial.println("# no pressure altitude");
  else if (groundP.ok()) Serial.printf("# pressure altitude %.0f m, ground level %.0f m\n", pressM, pressM - groundP.above(pressM));
  else Serial.printf("# pressure altitude %.0f m, ground level not known, %d s left\n", pressM, groundP.left(millis()));
  bool gps = false;                                // the GPS version of the board has an LC76G here
  for (int a : {0x50, 0x54, 0x58}) { Wire.beginTransmission(a); gps |= Wire.endTransmission() == 0; }
  Serial.printf("# GPS module on the board: %s\n", gps ? "found" : "no answer");
}
static bool onGround() { return haveFix && millis() - fixAt < DATA_TIMEOUT_MS && fix.gps == 1; }
// One character of FLARM data, from any source.
static void take(FlarmParser &p, char c) {
  const uint32_t good = p.good, softrf = p.softrf;
  const Msg msg = p.feed(c);
  if (p.good != good && !settings.demo()) device.heard(p.softrf != softrf, msg == GOT_PFLAU, millis());
  switch (msg) {
    case GOT_PFLAU: onFix(p.alarm); break;
    case GOT_PFLAA: traffic.report(p.traffic); break;
    case GOT_GPRMC:
      speedKt = p.speed;
      speedAt = millis();
      if (p.hasTrack) traffic.track.report(p.track);
      break;
    case GOT_ALT:
      altM = p.altitude;
      altAt = millis();
      if (!settings.demo()) ground.report(altM, onGround(), fresh(speedAt) ? speedKt : 99, altAt);
      break;
    case GOT_PRESSURE:
      pressM = p.pressure;
      pressAt = millis();
      if (!settings.demo()) groundP.report(pressM, onGround(), fresh(speedAt) ? speedKt : 99, pressAt);
      break;
    case NONE: break;
  }
}
static void receive(char c) { take(parser, c); }
// The data port always wins. The demo is switched off for good, not paused: if FLARM then fails,
// the display must show that and not go back to made-up traffic.
static uint32_t rawUntil = 0;                     // USB command "r": copy the data port to USB until then
static void readPort() {
  port.poll(portParser.good, [](char c) {
    if ((int32_t)(rawUntil - millis()) > 0) Serial.write(c);
    if (c == '\n' || c == '\r') {
      FlarmParser trial = portParser;             // is this a whole sentence?
      trial.feed(c);
      if (trial.good != portParser.good) {
        if (settings.demo()) { settings.demoOff(); switchDemo(); Serial.println("# FLARM on RX: demo off"); }
        else if (!fresh(portAt)) switchDemo();     // drop what USB sent before
        portAt = millis();
        usbAt = 0;
      }
    }
    take(portParser, c);
  });
}
#ifdef RX_SELFTEST
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
static void testSpeed(uint32_t baud) {
  Serial2.end();
  Serial2.setTxBufferSize(8192);
  Serial2.begin(baud, SERIAL_8N1, -1, Port::RX_PIN);
  gpio_set_direction((gpio_num_t)Port::RX_PIN, GPIO_MODE_INPUT_OUTPUT);
  esp_rom_gpio_connect_out_signal(Port::RX_PIN, U2TXD_OUT_IDX, false, false);
}
#endif
// USB carries both FLARM sentences, which start with $, and the test commands.
static void readUsb() {
  static bool sentence = false;
  static char b[24];
  static size_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '$') sentence = true;
    if (sentence) {
#ifdef RX_SELFTEST
      Serial2.write(c);
      if (c == '\n') sentence = false;
      continue;
#endif
      if (!settings.demo() && !fresh(portAt)) {    // never mixed with the demo or the data port
        const uint32_t before = parser.good;
        receive(c);
        if (parser.good != before) usbAt = millis();
      }
      if (c == '\n') sentence = false;
      continue;
    }
    if (c == '\r') continue;
    if (c != '\n') { if (n < sizeof(b) - 1) b[n++] = c; continue; }
    b[n] = 0;
    n = 0;
    int scene, tx, ty; float sec;
    if (!strcmp(b, "s")) capture();
    else if (!strcmp(b, "t")) telemetry();
#ifdef RX_SELFTEST
    else if (b[0] == 'b') testSpeed(atoi(b + 1));
#endif
    else if (!strcmp(b, "v")) { printSettings(); touch.report(); }
    else if (!strcmp(b, "n")) Serial.printf("# sentences: %lu good, %lu damaged. RX: %lu good, %lu damaged, speed %lu, sender %s\n", (unsigned long)parser.good, (unsigned long)parser.bad,
                                               (unsigned long)portParser.good, (unsigned long)portParser.bad, (unsigned long)port.speed(),
                                               device.kind() ? CHOICE[SOURCE].names[device.kind()] : "not known");
    else if (!strcmp(b, "r")) rawUntil = millis() + 12000;
    else if (!strcmp(b, "left")) onGesture(SWIPE_LEFT, 0, 0, millis());
    else if (!strcmp(b, "right")) onGesture(SWIPE_RIGHT, 0, 0, millis());
    else if (sscanf(b, "tap %d %d", &tx, &ty) == 2) onGesture(TAP, tx, ty, millis());
    else if (sscanf(b, "g %d %f", &scene, &sec) == 2 && scene >= 0 && scene < Sim::COUNT) sim.start(scene, sec);
  }
}

void setup() {
  Serial.setRxBufferSize(4096);  // a busy second of FLARM data is well over the default 256 bytes
  Serial.begin(115200);
  Serial.setTxTimeoutMs(USB_WAIT_MS);
  pinMode(BOOT_BTN, INPUT_PULLUP);
  delay(300);
  if (!panel::begin()) halt("display did not start");
  if (!psramFound()) halt("no PSRAM");
  if (!renderCone(coneFull, 1.0f) || !renderCone(coneDim, 0.28f) || !renderDrum(drum)) halt("out of PSRAM");

  lv_init();
  static lv_disp_draw_buf_t db;
  static lv_disp_drv_t drv;
  const size_t n = SZ * 60;
  lv_color_t *buf = (lv_color_t *)heap_caps_malloc(n * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  lv_color_t *buf2 = (lv_color_t *)heap_caps_malloc(n * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!buf || !buf2) halt("out of internal RAM");
  colourBars((uint16_t *)buf);
  bands = xQueueCreate(2, sizeof(Band));
  xTaskCreatePinnedToCore(sender, "sender", 4096, nullptr, 2, nullptr, 0);
  lv_disp_draw_buf_init(&db, buf, buf2, n);
  lv_disp_drv_init(&drv);
  drv.hor_res = drv.ver_res = SZ;
  drv.flush_cb = flush;
  drv.rounder_cb = rounder;
  drv.draw_buf = &db;
  lv_disp_drv_register(&drv);

  view = lv_obj_create(lv_scr_act());
  lv_obj_remove_style_all(view);
  lv_obj_set_size(view, SZ, SZ);
  lv_obj_add_event_cb(view, drawView, LV_EVENT_DRAW_MAIN, nullptr);
  settings.load();
  setBrightness(settings.brightness());
  Wire.begin(15, 14, 400000);
  Wire.setTimeOut(10);
  Serial.println(touch.begin() ? "# touch ready" : "# touch controller not found yet, still looking");
  Serial.println(sound.begin(settings.v[VOLUME]) ? "# sound ready" : "# no audio chip: sound is off");
  printSettings();
  port.begin();
  port.prefer(settings.firstSpeed());
  startDemo();
  if (!settings.demo()) ground = Ground();
  Serial.println("# ready");
}

void loop() {
  static uint32_t lastDraw = 0, lastStat = 0, pressedAt = 0;
  static bool wasDown = false;
  uint32_t now = millis();

  bool down = digitalRead(BOOT_BTN) == LOW;
  if (down && !wasDown && now - pressedAt > 250) { pressedAt = now; if (settings.demo()) sim.next(); }
  if (settings.boost() && (int32_t)(now - boostAt) > (int32_t)BOOST_MS) {
    settings.endBoost();
    setBrightness(settings.brightness());
    Serial.printf("# boost ended: %s\n", settings.name(BRIGHTNESS));
  }
  wasDown = down;

  readPort();
  readUsb();
  if (sim.wantPage >= 0) { if (page != SETTINGS) page = sim.wantPage; sim.wantPage = -1; }
  Gesture g = touch.poll();
  if (g != NO_GESTURE) {
    Serial.printf("# touch %s at %d %d\n", g == TAP ? "tap" : g == SWIPE_LEFT ? "swipe left" : "swipe right", touch.x, touch.y);
    onGesture(g, touch.x, touch.y, now);
  }
  if (settings.demo()) sim.run(receive);

  if (now - lastDraw >= 16) {
    lastDraw = now;
    uint32_t t = micros();
    smooth();
    prepareFrame(now);
    lv_obj_invalidate(view);
    lv_refr_now(nullptr);
    frameUs += micros() - t;
  }
  lv_timer_handler();
  if (now - lastStat >= 5000) {
    Serial.printf("# %.1f fps, frame %.1f ms, send %.1f ms, free RAM %u, free PSRAM %u\n", frames * 1000.0f / (now - lastStat),
                  frameUs / 1000.0f / max(frames, (uint32_t)1), sendUs / 1000.0f / max(frames, (uint32_t)1), ESP.getFreeHeap(), ESP.getFreePsram());
    frames = frameUs = 0;
    sendUs = 0;
    lastStat = now;
  }
  delay(1);
}
