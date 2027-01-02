# FLARM cone display

A round glider instrument that shows where to look when FLARM raises an alarm. It reads a FLARM or a [SoftRF](https://github.com/moshe-braner/SoftRF) device, such as a LilyGo T-Beam, and works out which one is connected. It runs on the [[Waveshare ESP32-S3-Touch-AMOLED-1.75](https://thepihut.com/products/esp32-s3-1-75-amoled-round-touch-display-dev-board-466x466?srsltid=AY6E9624M0IZ4i0MiGLW5bCnG6CHLdVBzYa4zRQyfJSATQu0O1bKdLc4) (466 × 466 pixels) and is drawn with LVGL.

> **Test firmware. Do not use in flight.**
> It plays simulated traffic, with "SIM" on screen, or data sent from a computer, with "USB" on screen. It can also listen on its RXD pin. That has been tried on the bench with a SoftRF T-Beam, but not with a real FLARM, and not in flight. It is not certified and does not replace an approved FLARM display or a proper lookout.

![Screens captured from the device](screens/demo-all-scenes.png)

## How to read it

You look along the axis of a cone, with your direction of flight over the ground at its centre.

- **Rings** mark 15, 30, 45 and 60 degrees off your track.
- **Target inside the cone:** drawn in the direction to look, with a line from the centre, its distance and its height difference. Height angles are drawn at twice their true size, because real ones are often only a few degrees.
- **Target to the side or behind:** the cone fades, an arrow on the rim points to it, and the clock position is written in the middle.
- **Nearly straight above or below:** a large "Above" or "Below" replaces the clock position.
- **Colour** follows FLARM's alarm level: yellow (1), orange (2), red with a flashing outer ring (3).
- **No alarm:** up to 8 nearby aircraft within the chosen range (5 km unless changed), in grey. Gliders are in the cone; dots on the rim are outside it.

"No alarm" does not mean that nobody is near. Aircraft without a known direction are not drawn on that screen, and FLARM only sees suitably equipped aircraft.

## Compass

![Compass views captured from the device](screens/compass.png)

- **Small tape:** at the bottom of the cone screen when there is no alarm.
- **Compass screen:** swipe left from the cone. It shows ground speed above a large tape, with your track and height below. Tap the height to change between two:
  - **GPS altitude** (white): above mean sea level, close to an altimeter set to QNH.
  - **Height QFE** (green): above the take-off point. See below.
- **An alarm or fault always switches to the cone.** The compass comes back five seconds after it clears. Touch is ignored during an alarm and for five seconds after it.

These come from GPS, so they are not what your panel instruments show:

- **TRK** is your true track over the ground, not a magnetic heading. It is hidden below 8 knots, where it is mostly noise.
- **Ground speed** is not airspeed. Never use it to judge your margin above the stall.
- **GPS altitude and height** will not match an altimeter exactly.

**How QFE is set:** by itself, while the glider stands still on the ground with a GPS fix. The display averages the altitude over 20 seconds and repeats this until you move off. Meanwhile the screen counts down "QFE SETTING". The countdown starts again when the GPS height or speed jumps, which is common indoors. "QFE NOT SET" means that it is not being set: there is no fix, or you are in flight. Once you have flown, zero stays at the take-off point, even if you land somewhere else. Restart the display on the ground to set it again.

**Pressure or GPS:** if the connected device sends pressure altitude (`PGRMZ`), QFE is taken from that, as it is much steadier. If not, or if it stops, GPS altitude is used. The label shows which: "QFE PRESSURE" or "QFE GPS". The height can jump a little when it changes from one to the other. A FLARM normally sends it. A T-Beam needs a BMP280 sensor; this has been tried on the ground and works. **Not yet tried with a FLARM, or in flight.**

## Settings

![Settings with the demo on and off, and the no-data screen, captured from the device](screens/settings.png)

Swipe right from the cone, or left from the compass. Tap a tile to change it. Choices are saved on the board.

| Setting | Choices (default in bold) |
|---|---|
| Alarm sound | Off, Low, **Medium**, High |
| Brightness | Low, Medium, High, **Max**, Sun, Boost, Both. See below |
| Speed | **kt**, km/h, mph |
| Altitude (compass screen) | **ft**, m |
| Target height (above or below you) | **m**, ft |
| Traffic range (grey aircraft only) | 2 km, **5 km**, 10 km |
| Input | **Auto**, FLARM, SoftRF |
| Demo | **On**, Off |

**For bright sunlight** there are three more levels after Max. They look brighter indoors but have not been compared outdoors yet.

- **Sun:** the panel's sunlight enhancement, at full brightness.
- **Boost:** the panel's high brightness mode. Its safe limit is not published, so it goes back to Max after five minutes, and at start-up.
- **Both:** the two together. It goes back to Sun in the same way.

With the demo off the display waits for data on RXD or USB and shows "No FLARM data" until some arrives, also after a restart. Swipe to get back to the settings.

**Input** is only a hint. Data from either device is always read, whatever is chosen.

- **Auto** recognises SoftRF by a sentence that only it sends, within about 10 seconds. A sender that has not sent it after 25 seconds is taken to be a FLARM. The tile then shows "Input (auto)" and the device found.
- **FLARM** or **SoftRF** sets the port speed tried first (19200 or 38400 baud) and the name used in messages. If the other device is found, the tile says so in orange.

An alarm closes the settings straight away, and they close by themselves after 30 seconds without a tap. Traffic range never hides an alarm. Distances to targets are always metric.

## Alarm sounds

These need a speaker on the board's speaker connector. The links play the same tones on a computer.

| Event | Sound |
|---|---|
| [Level 1](sounds/level-1.wav) | Two low beeps every 1.5 seconds |
| [Level 2](sounds/level-2.wav) | Three quicker, higher beeps every second |
| [Level 3](sounds/level-3.wav) | Rapid high beeps without a break |
| [GPS or data lost](sounds/data-lost.wav) | One falling two-tone, once per outage |

With the sound off, "MUTED" stays at the top of every screen. The display cannot tell whether a speaker is connected.

## The demo

The firmware loops through 12 scenes in just over 2½ minutes: normal glide, compass screen, head-on passing over the top, crossing from the right, from the left and below, overtaking from behind, turning in a thermal, obstacle, traffic with unknown direction, alert zone, GPS lost and data lost. The BOOT button skips to the next scene. Turn the demo off in the settings. The demo changes screens by itself at the start of some scenes.

![Head-on sequence](screens/demo-head-on-pass.png)

At power-up, red, green, blue and white bars show for three seconds as a check of the display driver.

## Send FLARM data over USB

With the demo off, the display reads standard FLARM sentences from its USB cable. This tries out live data without any wiring. On Windows, from the project folder:

```
powershell -ExecutionPolicy Bypass -File tools\send-flarm.ps1
```

This finds the board and plays `tools/sample-flight.nmea`, an invented flight of 100 seconds: nearby traffic, a glider converging from the left and passing overhead, traffic with unknown direction, and a loss of GPS.

- `-File tools\sample-softrf.nmea` plays the same flight as SoftRF would send it.
- `-File <path>` plays another log of FLARM sentences, such as one recorded in flight.
- `-Loop` repeats until you press Ctrl+C.
- `-Port COM8` chooses the port yourself.

Close any serial monitor first, as only one program can use the port. "USB" at the top of the screen shows where the data comes from. While the demo is on, data over USB is ignored. Sentences with a wrong checksum are thrown away.

## Build and load

You need [PlatformIO](https://platformio.org/), either the VS Code extension or the command line, and a USB-C cable. LVGL 8.4.0 is fetched automatically.

```
pio run --target upload
pio device monitor
```

In VS Code, open this folder and use the PlatformIO Upload button. Build output goes to `flarm-cone-build` in your temp folder, because LVGL's long paths can exceed the Windows limit. That setting uses the Windows `TEMP` variable; on macOS or Linux, change or remove `workspace_dir` in `platformio.ini`.

Loading this replaces whatever firmware is on the board, so back that up first if you need it.

## How it works

| File | Purpose |
|---|---|
| `src/main.cpp` | Screens, drawing and main loop |
| `src/cone.h` | Renders the shaded cone and compass drum once at start-up |
| `src/flarm.h` | Parses `PFLAU`, `PFLAA`, `GPRMC` and `GPGGA`, with checksum checks |
| `src/motion.h` | Predicts positions between FLARM's once-a-second updates |
| `src/traffic.h` | Keeps the list of nearby aircraft |
| `src/sim.h` | Simulated scenes, produced as FLARM sentences |
| `src/port.h` | Listens on the RXD pin and finds the port speed |
| `src/sender.h` | Recognises whether a FLARM or SoftRF is sending |
| `src/settings.h` | The settings and their saved values |
| `src/sound.h` | Alarm tones through the ES8311 audio chip |
| `src/touch.h` | Detects swipes and taps on the touch controller (CST9217) |
| `tools/send-flarm.ps1` | Sends a log of FLARM sentences to the display |
| `src/panel.h` | Display driver (CO5300 over QSPI at 40 MHz) |

One processor core draws while the other sends the previous part of the picture to the screen.

The simulator, USB and RXD all use the same parser. Only drawn positions are predicted. Alarm levels always come from FLARM.

### Test commands over USB

Send these as text lines at 115200 baud:

| Command | Effect |
|---|---|
| `g <scene> <seconds>` | Jump to a moment in a scene, e.g. `g 2 20` |
| `left`, `right` | Act as a swipe |
| `tap <x> <y>` | Act as a tap |
| `v` | Print the settings and the state of the touch controller |
| `n` | Print how many sentences arrived whole or damaged, the speed found on RXD and the device recognised |
| `r` | Copy what arrives on RXD to USB for 12 seconds. This includes your position |
| `$...` | A FLARM sentence, used when the demo is off |
| `t` | Print the true and the drawn position of the threat |
| `s` | Send the current screen as raw big-endian RGB565, after a `# SHOT` line |

Frame rate and timing are printed every five seconds.

## Connecting a FLARM

**Not yet tried with a real FLARM.** The input was tested by sending sentences to the pin from inside the board. Test on the bench first.

The display listens on the **RXD** pin (GPIO44) of the 8-pin header. The pins are labelled on the back of the board.

| From | To |
|---|---|
| FLARM transmit (RS-232) | RS-232 input of the level converter |
| Converter 3.3 V output | **RXD** |
| Converter supply | **3V3** |
| Ground of FLARM and converter | **GND** |

- **Never connect FLARM straight to RXD.** FLARM ports use RS-232 voltages, which can damage the board. Use a converter with a 3.3 V output, such as a MAX3232 module.
- **Leave TXD unconnected.** The display only listens. FLARM warns that receiving commands in flight can interrupt its warnings.
- **Power:** the board needs 5 V, on USB or on **VBUS**. Do not feed both at once, as they are the same connection. The glider's 12 V needs a converter and a fuse.
- **Speed:** found automatically, from 4800 to 230400 baud, normally within 10 seconds. FLARM needs 19200 or faster to send nearby traffic (`PFLAA`).
- **Sources:** data on RXD takes over from USB and switches the demo off for good. If FLARM then fails, you see that, and not made-up traffic. Data on RXD has no label at the top of the screen.
- **"Data found, but no traffic":** the device sends sentences, but its traffic output is off.
- **"Signal found, not readable":** something arrives, but not FLARM sentences. Check the converter and the FLARM port's settings.
- Bearings are relative to your ground track, not your heading, so in a crosswind they differ by the drift angle.

### Connecting a SoftRF T-Beam

**Works on the bench** with a T-Beam running SoftRF MB215. Not yet tried in flight.

Use a plain T-Beam (not the "Supreme") with [Moshe Braner's SoftRF](https://github.com/moshe-braner/SoftRF/blob/master/software/firmware/documentation/SoftRF_MB_user_guide.txt). Its port already uses 3.3 V, so no level converter is needed. Wire it with both boards switched off, and leave the display's TXD unconnected.

| From | To |
|---|---|
| T-Beam **TX** | **RXD** |
| T-Beam **GND** | **GND** |

In SoftRF set the NMEA output to Serial, with GNSS and Traffic sentences on, and Sensors too if it has a BMP280 (3.3V, GND, SDA to pin 21, SCL to pin 22). Any speed from 19200 baud works; 38400 is SoftRF's default.

SoftRF adds a callsign to an aircraft's ID in `PFLAA`, but not in `PFLAU`. The display uses only the ID, so SoftRF's `pflaa_cs` setting can stay on.

To check the connection, open the settings: the Input tile should show "Input (auto)" and "SoftRF". A short press of the T-Beam's middle button then runs SoftRF's 9-second alarm demo, which should show a level 3 alarm straight ahead at 500 m.

`pio run -e rxtest` builds a bench test that drives the RXD pin itself. Never load it with anything connected to RXD.

## Known limits

- About 25 to 37 frames per second, slowest while a close alarm is showing.
- When a turn starts or stops, bearings can be a few degrees out for about a second.
- Alarm sounds have not been checked against cockpit noise.
- Readability in direct sunlight has not been tested.

- An aircraft in stealth mode has no lasting ID in SoftRF's data. With two or more of them nearby, their grey markers can jump for a second or two. Alarms are not affected.
- One aircraft received by two systems, such as FLARM and ADS-B, is drawn twice if it uses a different ID in each.

## References

- [FLARM Data Port Interface Control Document (FTD-012)](https://www.flarm.com/wp-content/uploads/2024/04/FTD-012-Data-Port-Interface-Control-Document-ICD.pdf)
- [Waveshare board documentation](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75) and [circuit diagram](https://files.waveshare.net/wiki/ESP32-S3-Touch-AMOLED-1.75/ESP32-S3-Touch-AMOLED-1.75-schematic.pdf)

FLARM is a registered trademark of FLARM Technology. This project is independent and not affiliated with or endorsed by them.
