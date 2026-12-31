// FLARM parser for PFLAU (alarms), PFLAA (nearby aircraft), GPRMC (own track and ground
// speed), GPGGA (GPS altitude) and PGRMZ (pressure altitude), following FTD-012. Receive only: never sends anything to FLARM.
#pragma once
#include <Arduino.h>

struct Pflau {
  int gps = 0;              // 0 = no fix, 1 = on ground, 2 = airborne
  int level = 0;            // 0..3
  int type = 0;             // hex: 2 aircraft, 3 obstacle, 4 advisory, 10..FF alert zone
  bool hasBearing = false;  // empty for non-directional (transponder) targets
  bool hasDist = false;
  bool hasVert = false;
  float bearing = 0;        // degrees from own ground track, clockwise positive
  float vert = 0;           // metres, positive = target is higher
  float dist = 0;           // metres, horizontal
  char id[12] = "";
};

struct Pflaa {
  int level = 0;
  bool hasPos = false;      // false for non-directional (transponder) targets
  float north = 0, east = 0, vert = 0;  // metres from own position, true north
  char id[12] = "";
};

enum Msg { NONE, GOT_PFLAU, GOT_PFLAA, GOT_GPRMC, GOT_ALT, GOT_PRESSURE };

class FlarmParser {
 public:
  Pflau alarm;
  Pflaa traffic;
  uint32_t good = 0, bad = 0;            // sentences received whole, and damaged ones thrown away
  uint32_t softrf = 0;                   // sentences that only SoftRF sends, such as its PSRFH heartbeat
  bool hasTrack = false;                 // empty when too slow to have one
  float track = 0, speed = 0, altitude = 0;  // true ground track in degrees, knots, metres above sea level
  float pressure = 0;                    // pressure altitude in metres: always at 1013.25 hPa, so not QNH

  // Feed one character. Returns which of the fields above a valid sentence has just updated.
  Msg feed(char c) {
    if (c == '$') { if (on) bad++; n = 0; on = true; return NONE; }
    if (!on) return NONE;
    if (c == '\r' || c == '\n') { on = false; buf[n] = 0; return parse(); }
    if (n >= sizeof(buf) - 1) { on = false; bad++; return NONE; }
    buf[n++] = c;
    return NONE;
  }

 private:
  char buf[128];
  size_t n = 0;
  bool on = false;

  // SoftRF adds a callsign to the ID in PFLAA ("A8B031!FLR_A8B031") but not in PFLAU. Only the part
  // before the ! is the ID, and it must be the same in both to recognise one aircraft.
  template <size_t N> static void copyId(char (&to)[N], const char *from) {
    strlcpy(to, from, min(N, strcspn(from, "!") + 1));
  }

  Msg parse() {
    char *star = strchr(buf, '*');
    if (!star || strlen(star) != 3 || !isxdigit(star[1]) || !isxdigit(star[2])) { bad++; return NONE; }
    uint8_t sum = 0;
    for (char *p = buf; p < star; p++) sum ^= (uint8_t)*p;
    if (sum != strtoul(star + 1, nullptr, 16)) { bad++; return NONE; }
    good++;
    *star = 0;

    // Split by hand: strtok would swallow empty fields, and empty fields have meaning here.
    const char *f[16];
    int k = 0;
    f[k++] = buf;
    for (char *p = buf; *p && k < 16; p++)
      if (*p == ',') { *p = 0; f[k++] = p + 1; }

    if (!strncmp(f[0], "PSR", 3)) { softrf++; return NONE; }
    const bool gnss = f[0][0] == 'G' && strlen(f[0]) == 5;  // GP, or GN from multi-system receivers
    if (gnss && !strcmp(f[0] + 2, "RMC")) {
      if (k < 9 || f[2][0] != 'A') return NONE;  // no fix
      hasTrack = *f[8];
      track = atof(f[8]);
      speed = atof(f[7]);
      return GOT_GPRMC;
    }
    if (gnss && !strcmp(f[0] + 2, "GGA")) {
      if (k < 10 || f[6][0] == '0' || !*f[6] || !*f[9]) return NONE;
      altitude = atof(f[9]);
      return GOT_ALT;
    }
    if (!strcmp(f[0], "PGRMZ")) {                   // only sent when the device has a pressure sensor
      if (k < 3 || !*f[1] || (f[2][0] | 32) != 'f') return NONE;  // always feet; SoftRF writes a small f
      const float ft = atof(f[1]);
      if (ft < -1500 || ft > 60000) return NONE;
      pressure = ft * 0.3048f;
      return GOT_PRESSURE;
    }
    if (!strcmp(f[0], "PFLAA")) {
      if (k < 7) return NONE;
      Pflaa a;
      a.level = constrain(atoi(f[1]), 0, 3);
      a.hasPos = *f[2] && *f[3];
      a.north = atof(f[2]);
      a.east = atof(f[3]);
      a.vert = atof(f[4]);
      copyId(a.id, f[6]);
      traffic = a;
      return GOT_PFLAA;
    }
    if (strcmp(f[0], "PFLAU") || k < 10) return NONE;  // ID (field 10) is optional

    Pflau r;
    r.gps = atoi(f[3]);
    r.level = constrain(atoi(f[5]), 0, 3);
    r.hasBearing = *f[6];
    r.bearing = atof(f[6]);
    r.type = strtol(f[7], nullptr, 16);
    r.hasVert = *f[8];
    r.vert = atof(f[8]);
    r.hasDist = *f[9];
    r.dist = fabsf(atof(f[9]));
    if (k > 10) copyId(r.id, f[10]);
    alarm = r;
    return GOT_PFLAU;
  }
};
