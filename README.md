# FLARM cone display

A round glider instrument that shows where to look when FLARM raises an alarm. It runs on the Waveshare ESP32-S3-Touch-AMOLED-1.75 (466 × 466 pixels) and is drawn with LVGL.

> **Test firmware. Do not use in flight.**
> It only plays simulated traffic, and "SIM" is always on screen. It has not been connected to a real FLARM. It is not certified and does not replace an approved FLARM display or a proper lookout.

![Screens captured from the device](screens/demo-all-scenes.png)

## How to read it

You look along the axis of a cone, with your direction of flight over the ground at its centre.

- **Rings** mark 15, 30, 45 and 60 degrees off your track.
- **Target inside the cone:** drawn in the direction to look, with a line from the centre, its distance and its height difference. Height angles are drawn at twice their true size, because real ones are often only a few degrees.
- **Target to the side or behind:** the cone fades, an arrow on the rim points to it, and the clock position is written in the middle.
- **Nearly straight above or below:** a large "Above" or "Below" replaces the clock position.
- **Colour** follows FLARM's alarm level: yellow (1), orange (2), red with a flashing outer ring (3).
- **No alarm:** up to 8 nearby aircraft within 5 km, in grey. Gliders are in the cone; dots on the rim are outside it.

"No alarm" does not mean that nobody is near. Aircraft without a known direction are not drawn on that screen, and FLARM only sees suitably equipped aircraft.

## The demo

The firmware loops through 11 scenes in about 3½ minutes: normal glide, head-on passing over the top, crossing from the right, from the left and below, overtaking from behind, turning in a thermal, obstacle, traffic with unknown direction, alert zone, GPS lost and data lost. The BOOT button skips to the next scene.

![Head-on sequence](screens/demo-head-on-pass.png)

At power-up, red, green, blue and white bars show for three seconds as a check of the display driver.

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
| `src/cone.h` | Renders the shaded cone once at start-up |
| `src/flarm.h` | Parses `PFLAU`, `PFLAA` and `GPRMC`, with checksum checks |
| `src/motion.h` | Predicts positions between FLARM's once-a-second updates |
| `src/traffic.h` | Keeps the list of nearby aircraft |
| `src/sim.h` | Simulated scenes, produced as FLARM sentences |
| `src/panel.h` | Display driver (CO5300 over QSPI at 40 MHz) |

The simulator feeds the same parser that live data would use. Only drawn positions are predicted. Alarm levels always come from FLARM.

### Test commands over USB

Send these as text lines at 115200 baud:

| Command | Effect |
|---|---|
| `g <scene> <seconds>` | Jump to a moment in a scene, e.g. `g 1 20` |
| `t` | Print the true and the drawn position of the threat |
| `s` | Send the current screen as raw big-endian RGB565, after a `# SHOT` line |

Frame rate and timing are printed every five seconds.

## Before it can use live data

- FLARM data ports are RS-232. They need a level converter to 3.3 V; a direct connection could damage the board.
- The glider's 12 V supply needs converting to 5 V.
- Connect only FLARM's transmit line. FLARM warns that receiving commands in flight can interrupt its warnings.
- The port must run at 19200 baud or faster for nearby traffic (`PFLAA`) to be sent.
- Bearings are relative to your ground track, not your heading, so in a crosswind they differ by the drift angle.

## Known limits

- About 15 to 21 frames per second.
- When a turn starts or stops, bearings can be a few degrees out for about a second.
- Readability in direct sunlight has not been tested.

## References

- [FLARM Data Port Interface Control Document (FTD-012)](https://www.flarm.com/wp-content/uploads/2024/04/FTD-012-Data-Port-Interface-Control-Document-ICD.pdf)
- [Waveshare board documentation](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75)

FLARM is a registered trademark of FLARM Technology. This project is independent and not affiliated with or endorsed by them.
