// Looping demo of every situation, sent once a second in the order a FLARM unit uses:
// GPRMC, GPGGA, PFLAA..., PFLAU. The display code cannot tell it from the real thing.
#pragma once
#include <Arduino.h>

class Sim {
 public:
  enum Scene { GLIDE, COMPASS, HEAD_ON, CROSSING, FROM_LEFT, OVERTAKING, THERMAL, OBSTACLE, UNKNOWN_DIR, ZONE, GPS_LOST, DATA_LOST, COUNT };
  struct State { float b, d, v; int level; };  // bearing from own track, distance, height

  const char *name() const {
    static const char *N[COUNT] = {"normal glide", "compass screen", "head-on, passes over the top", "crossing from right", "from left and below", "overtaking from behind",
                                   "turning in a thermal", "obstacle", "traffic, direction unknown", "alert zone", "GPS lost", "data lost"};
    return N[scene];
  }
  bool hold = false;  // set while the settings are open: a calm scene then repeats, not moving on to an alarm
  int wantPage = -1;  // screen the demo asks for at the start of some scenes: 0 cone, 1 compass
  int current() const { return scene; }
  float time() const { return (millis() - t0) / 1000.0f; }
  void begin() { t0 = millis(); base = 40; altBase = 1000; start(GLIDE); }  // from the top, also after a pause
  void next() {
    // Seconds into each scene to begin at: skips most of the wait before an alarm.
    static const uint8_t FROM[COUNT] = {0, 0, 3, 7, 7, 7, 7, 0, 0, 0, 0, 0};
    int i = (scene + 1) % COUNT;
    start(i, FROM[i]);
  }
  void start(int i, float sec = 0) {
    base = track(time());              // keep own track and altitude continuous from scene to scene
    altBase = altitude(time());
    scene = i;
    t0 = millis() - (uint32_t)(sec * 1000);
    base -= track(sec) - base;
    climb = (1000 - altBase) / 14;     // the thermal takes you back to 1000 m
    altBase -= altitude(sec) - altBase;
    if (i == COMPASS) wantPage = 1;
    if (i == GLIDE || i == CROSSING) wantPage = 0;
    world = base + 170;
    Serial.printf("# scene: %s\n", name());
  }

  // Own ground track. The turns are what make bearings swing.
  float track(float t) const {
    if (scene == GLIDE) return base + max(0.0f, t - 6) * 5;
    if (scene == COMPASS) return base + 25 * sinf(t * TWO_PI / 12);
    if (scene == THERMAL) return base + t * 10;
    return base;
  }
  float altitude(float t) const {  // metres
    if (scene == HEAD_ON) return altBase - constrain(t - 15, 0.0f, 11.0f) * 7.5f;
    if (scene == THERMAL) return altBase + climb * t;
    return altBase - 0.8f * t;
  }
  float speed(float t) const {     // knots over the ground
    float dive = (t - 22) / 4;
    if (scene == HEAD_ON) return 54 + 25 * expf(-dive * dive);
    if (scene == THERMAL) return 48;
    return 54 + 6 * sinf(t * TWO_PI / 16);
  }

  // The threat at time t into the scene. s = seconds to closest approach.
  State threat(float t) const {
    float s = 24 - t;
    State r = {0, 0, 0, s > 20 ? 0 : s > 15 ? 1 : s > 10 ? 2 : s > -1 ? 3 : 0};
    switch (scene) {
      case HEAD_ON:  // from 9 s out you descend, so it rises up the cone and goes over the top
        xy(4, 52 * s, r);
        r.v = 5 + constrain(9 - s, 0.0f, 11.0f) * 7.5f;
        break;
      case CROSSING: xy(27 * s, 20 * s + 60, r); r.v = 25 + s * 2; break;
      case FROM_LEFT: xy(-26 * s, 2 * s, r); r.v = -30 - s * 2; break;  // passes underneath
      case OVERTAKING: xy(-45 - s * 2, -16 * s, r); r.v = -20 - s; break;
      case THERMAL:
        r.b = remainderf(world - track(t), 360);
        r.d = 150 + 22 * s;
        r.v = 30 + s;
        if (s < 5) r.level = 0;  // turned clear of it
        break;
      default: break;
    }
    return r;
  }
  // Five other aircraft, each circling slowly at its own spot: north, east, height.
  void other(int i, float &n, float &e, float &h) const {
    static const float O[5][3] = {{1500, 500, 150}, {1800, 1900, -120}, {-1200, 700, 60}, {500, -1600, -200}, {700, 2800, 300}};
    float a = millis() * 0.00006f + i * 1.3f;
    n = O[i][0] + 250 * sinf(a);
    e = O[i][1] + 250 * cosf(a);
    h = O[i][2];
  }

  // Calls emit(char) for every character of a new set of sentences.
  template <class F> void run(F emit) {
    static const uint8_t LEN[COUNT] = {12, 12, 27, 26, 26, 26, 21, 11, 6, 6, 8, 7};  // when each scene ends
    if (time() > LEN[scene]) { if (hold && scene <= COMPASS) start(scene); else next(); }
    uint32_t now = millis();
    if (now - last < 1000) return;
    last = now;
    if (scene == DATA_LOST) return;  // silence: the display has to notice by itself

    const float t = time();
    char b[100];
    if (scene == GPS_LOST) {
      send("GPRMC,120000.00,V,,,,,,,261226,,,N", emit);
      send("PFLAU,0,1,0,1,0,,0,,,", emit);
      return;
    }
    const float tr = track(t), shownTr = fmodf(fmodf(tr, 360) + 360, 360);
    snprintf(b, sizeof(b), "GPRMC,120000.00,A,,,,,%.1f,%.1f,261226,,,A", speed(t), shownTr);
    send(b, emit);
    snprintf(b, sizeof(b), "GPGGA,120000.00,,,,,1,09,1.0,%.1f,M,47.0,M,,", altitude(t));
    send(b, emit);
    float n, e, h;
    for (int i = 0; i < 5; i++) {
      other(i, n, e, h);
      snprintf(b, sizeof(b), "PFLAA,0,%ld,%ld,%ld,2,DD000%d,,,,,1", lroundf(n), lroundf(e), lroundf(h), i + 1);
      send(b, emit);
    }
    if (scene >= HEAD_ON && scene <= THERMAL) {
      State r = threat(t);
      float a = (r.b + tr) * DEG_TO_RAD;
      snprintf(b, sizeof(b), "PFLAA,%d,%ld,%ld,%ld,2,1A30%02d,,,,,1", r.level, lroundf(r.d * cosf(a)), lroundf(r.d * sinf(a)), lroundf(r.v), scene);
      send(b, emit);
      snprintf(b, sizeof(b), "PFLAU,6,1,2,1,%d,%ld,%d,%ld,%ld,1A30%02d", r.level, lroundf(r.b), r.level ? 2 : 0, lroundf(r.v), lroundf(r.d), scene);
    } else if (scene == OBSTACLE && t < 10) {
      float s = 19 - t * 1.8f;
      snprintf(b, sizeof(b), "PFLAU,5,1,2,1,%d,0,3,0,%ld,FFFFFF", s > 15 ? 1 : s > 10 ? 2 : 3, lroundf(max(s, 0.0f) * 30));
    } else if (scene == UNKNOWN_DIR && t < 5) {
      long d = lroundf(900 - t * 50);
      snprintf(b, sizeof(b), "PFLAA,1,%ld,,60,1,4B1234,,,,,8", d);  // no east value: direction unknown
      send(b, emit);
      snprintf(b, sizeof(b), "PFLAU,6,1,2,1,1,,2,60,%ld,4B1234", d);
    } else if (scene == ZONE && t < 5) {
      strcpy(b, "PFLAU,5,1,2,1,1,0,41,0,0,A25703");
    } else {  // nothing alarming: the nearest of the others
      other(2, n, e, h);
      snprintf(b, sizeof(b), "PFLAU,5,1,2,1,0,%ld,0,%ld,%ld,DD0003", lroundf(remainderf(atan2f(e, n) * RAD_TO_DEG - tr, 360)), lroundf(h), lroundf(hypotf(n, e)));
    }
    send(b, emit);
  }

 private:
  int scene = GLIDE;
  uint32_t t0 = 0, last = 0;
  float base = 40, world = 0, altBase = 1000, climb = 0;

  static void xy(float right, float fwd, State &r) {
    r.b = atan2f(right, fwd) * RAD_TO_DEG;
    r.d = hypotf(right, fwd);
  }
  template <class F> static void send(const char *body, F emit) {
    uint8_t sum = 0;
    for (const char *p = body; *p; p++) sum ^= (uint8_t)*p;
    char line[110];
    snprintf(line, sizeof(line), "$%s*%02X\r\n", body, sum);
    for (char *p = line; *p; p++) emit(*p);
  }
};
