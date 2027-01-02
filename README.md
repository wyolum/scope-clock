# Scope clock

An analog clock drawn on an oscilloscope in XY mode by a Raspberry Pi Pico 2 W. It gets the time over Wi-Fi, so it can run from the scope's own USB port with no computer. It can also show a turning globe or a turning tesseract, picked from a web page.

![The clock running on a Rigol DS1054Z](images/2026-12-31_scope_clock_photo.jpg)

![Screen capture of the clock](images/2026-12-31_clock_running.png)

*A screen capture from the same scope, at 11:40:48. This snap is from the first version; the Wi-Fi version draws the same face.*

## Parts

| Part | Quantity |
|---|---|
| Raspberry Pi Pico 2 W | 1 |
| 220 ohm resistor | 4 |
| 100 nF film capacitor (63 V used here) | 4 |
| Breadboard and jumper wires, or perfboard | 1 set |
| Oscilloscope with XY mode, and two probes | 1 |
| Micro USB data cable | 1 |

## Wiring

![Wiring](2026-12-31_scope_clock/2026-12-31_wiring.png)

| Signal | From | Through | To |
|---|---|---|---|
| X | GP16, pin 21 | two filter stages | CH1 probe tip |
| Y | GP17, pin 22 | two filter stages | CH2 probe tip |
| Ground | GND, pins 23 and 18 | | capacitors and both probe ground clips |

<img src="images/2026-12-31_breadboard_photo.jpg" alt="The Pico 2 W and both filters on a breadboard, with the probes on" width="400">

*The same circuit on a breadboard. Here the ground wire comes from a GND pin nearer the USB end; any GND pin works, since they are joined on the Pico.*

Each filter stage is 220 ohm in series, then 100 nF to ground. The picture says "USB to the Mac", but once the program is loaded any USB power will do, including the scope's front port.

If the lines look thick or doubled, check the capacitors and their ground wires first. A loose jumper there split every line in two on the first build.

## Load the program

1. Hold BOOTSEL on the Pico while plugging it into a computer. A USB drive appears.
2. Copy [2026-12-31_scope_clock_wifi.uf2](2026-12-31_scope_clock_wifi/2026-12-31_scope_clock_wifi.uf2) onto it. The Pico restarts and runs the clock.

To build it yourself, install the [arduino-pico](https://github.com/earlephilhower/arduino-pico) core (5.6.1 was used), then:

```
arduino-cli compile -b rp2040:rp2040:rpipico2w:freq=150 2026-12-31_scope_clock_wifi
```

The `freq=150` matters: the program refuses to run at another clock speed.

## Scope setup

These are the settings used on a Rigol DS1054Z. Other scopes need the same things under other names.

| Setting | CH1 and CH2 |
|---|---|
| Probe | 10X, on the probe's switch and in the channel menu |
| Scale | 400 mV per division (needs fine adjust, called Vernier) |
| Offset | -1.65 V, which centers the face |
| Coupling | DC |
| Bandwidth limit | 20 MHz |
| Invert | off |

Then:

1. Set the time base to XY.
2. Set the horizontal scale to 2 ms per division. Do this after switching to XY, which resets it.
3. Set the display type to Dots, so no lines are drawn across the jumps.
4. Turn the waveform brightness all the way up.

### Or let a Mac do it

With the DS1054Z on the Mac's USB, `scope_xy.py` makes all these settings, and saves yours first:

```
brew install libusb
python3 2026-12-31_scope_clock/scope_xy.py setup
python3 2026-12-31_scope_clock/scope_xy.py restore
```

`restore` puts your settings back. If a probe's switch is at 1X, add `ch1=1x` or `ch2=1x` to `setup`. It is written for an Apple silicon Mac with Homebrew in `/opt/homebrew`.

## Phone setup

![The setup screen on the scope](images/2026-12-31_setup_screen_photo.jpg)

![Screen capture of the setup screen](images/2026-12-31_setup_screen.png)

1. Power the Pico. With no saved Wi-Fi, the scope shows SETUP / JOIN / CLOCK.
2. On your phone, join the Wi-Fi network `CLOCK`. It has no password. If the phone warns that there is no internet, stay connected.
3. The setup page may open by itself. If not, go to `http://192.168.42.1`. The scope shows that address once a phone has joined.
4. Pick your Wi-Fi network (2.4 GHz only) and type its password.
5. Check the time zone, which is read from your phone, and press **Save and connect**.
6. The `CLOCK` hotspot goes away, and the scope should show the time within a minute. If the setup screen comes back, the password was probably wrong.

Later, `http://scopeclock.local` on the same Wi-Fi lets you pick the picture, change the time zone or forget the Wi-Fi.

## Pick a picture

![The three views, simulated](2026-12-31_scope_clock_wifi/2027-01-02_three_views_simulated.png)

Open `http://scopeclock.local` and press **Clock**, **Globe**, **Tesseract** or **Draw from CSV**. The scope changes at once, and the choice is kept when the power goes off. The time keeps running and syncing behind the other pictures.

- **Globe:** one turn in 48 seconds, seen from 15 degrees north.
- **Tesseract:** a cube in four dimensions, one turn in 12 seconds. All 32 edges are one closed line.

Over USB serial, `SHOW CLOCK`, `SHOW GLOBE`, `SHOW TESSERACT` and `SHOW CSV` do the same.

## Draw from CSV

![The four samples on the scope](2026-12-31_scope_clock_wifi/2027-01-02_csv_samples_on_scope.png)

*The samples below, captured from the scope: heart, cube, knot and tesseract.*

On the same page, choose a CSV file of points and press **Draw this file**.

<img src="2026-12-31_scope_clock_wifi/2027-01-02_csv_web_page.png" width="260" alt="The web page with the Draw from CSV button">

| Sample | Pictures | Points | Size |
|---|---|---|---|
| [heart.csv](2026-12-31_scope_clock_wifi/examples/heart.csv) | 1 | 61 | 1 KB |
| [cube.csv](2026-12-31_scope_clock_wifi/examples/cube.csv) | 120 | 1,920 | 39 KB |
| [knot.csv](2026-12-31_scope_clock_wifi/examples/knot.csv) | 120 | 36,120 | 653 KB |
| [tesseract.csv](2026-12-31_scope_clock_wifi/examples/tesseract.csv) | 360 | 11,880 | 222 KB |

| Columns | What it draws |
|---|---|
| `x,y` | One still picture |
| `frame,x,y` | An animation. A new picture starts whenever `frame` changes |
| `frame,x,y,draw` | The same, but `draw` 0 travels to that point without drawing |

```
x,y
0,0.8
0.8,-0.6
-0.8,-0.6
```

- **Size:** x and y run from -1 to 1, with y up. Anything larger is scaled to fit, with its shape kept.
- **Path:** points are joined in order, and the last is joined to the first. The beam can't be switched off, so travel moves leave a faint line.
- **Header row:** optional. With one, the columns can be in any order and extra ones are ignored. Blank lines and lines starting with `#` are skipped.
- **Speed:** up to 80 pictures a second, set on the page. Pictures with thousands of points may skip some to keep time.
- **Limits:** 150,000 points and 2,000 pictures. A file that full takes about a minute to send.

If something is wrong with the file, the page names the line and the scope keeps its picture. The last good drawing stays in the Pico's flash when the power goes off.

![Drawings and refused files, simulated](2026-12-31_scope_clock_wifi/2027-01-02_csv_tests.png)

*Test files and the message each bad one gets, simulated.*

**About the password:** the hotspot is open and the page is not encrypted, so the password crosses the air in the clear for that one moment. It is then kept unencrypted in the Pico's flash. It is never printed or shown. Press **Forget the saved Wi-Fi** before giving the Pico away.

## What the scope shows

| Screen | Meaning |
|---|---|
| Clock face | The time is set |
| Globe, tesseract or your drawing | Picked on the web page |
| Circle with an X | The time isn't set yet, and it is trying the Wi-Fi |
| SETUP / JOIN / CLOCK | Join the hotspot from a phone |
| SETUP / 192.168 / .42.1 | A phone has joined: open this address |

If it already has the time but loses the Wi-Fi, the picture keeps running and it shows the setup words for 5 seconds in every 30.

## How it works

- Two PWM outputs at 293 kHz, smoothed by the filters, steer the beam. DMA sends 5,860 points per frame, 50 frames a second, so the picture doesn't stutter. The other pictures use 3,500 points, 84 frames a second.
- The beam can't be switched off, so the face is drawn as nearly one continuous path.
- One core draws. The other handles Wi-Fi and asks for network time (NTP) every hour.

## Without Wi-Fi

`set_time.py` sets the clock from a Mac over USB. Give it the Pico's serial port:

```
python3 2026-12-31_scope_clock_wifi/set_time.py /dev/cu.usbmodemXXXX
```

## Globe and tesseract

![A globe turning on the scope](images/2027-01-02_globe_on_scope_steady.gif)

*A globe with coastlines and a grid, turning on the scope.*

![A tesseract rotating on the scope](images/2027-01-02_tesseract_on_scope_steady.gif)

*A tesseract, the four-dimensional version of a cube, rotating.*

Both were filmed from the same scope with a phone, then stabilized and cleaned up. They use the same Pico, filters and XY settings as the clock. The Wi-Fi clock draws both: see [Pick a picture](#pick-a-picture).

## Saturn in wiggly lines

![Saturn drawn with 50 stacked lines on the scope](images/2027-01-02_saturn_scope.png)

*A screen capture from the same scope. The planet's shadow hides part of the ring on the right.*

This is an experiment with the same Pico and filters, but on the normal time base instead of XY. Channel 1 draws the picture as 50 sweeps, each at its own height, and bigger wiggles make brighter areas. Channel 2 carries a pulse at the start of each sweep, and the scope triggers on it. The picture is drawn once. Then the pulses stop, and infinite persistence holds it on the screen.

The Pico doesn't control the scope: these settings were made over USB from a computer. The program that draws Saturn isn't in this repo.

| Setting | CH1, the picture | CH2, the trigger |
|---|---|---|
| Shown | on | off |
| Probe | 10X | 1X |
| Scale | 322 mV per division (Vernier on) | 400 mV per division (Vernier on) |
| Offset | -1.65 V | -1.65 V |
| Coupling | DC | DC |
| Bandwidth limit | 20 MHz | 20 MHz |
| Invert | off | off |

Each probe setting matches the switch on that probe.

| Setting | Value |
|---|---|
| Time base | YT (MAIN), 1 ms per division |
| Horizontal delay | 7.2 ms, which puts the trigger 1.2 ms before the left edge |
| Trigger | Edge, CH2, rising, 1.65 V, DC coupling |
| Trigger sweep | Normal |
| Acquisition | High Resolution, 6,000 points of memory |
| Display type | Vectors |
| Persistence | Infinite |
| Waveform brightness | 100% |
| Lines | 50, from one pass |
| Wiggles | 100 per line |
| Sweep time | 12 ms per line |

## What's here

| Folder | Contents |
|---|---|
| `2026-12-31_scope_clock_wifi` | **The current version.** Program, scope snaps, and tests in `sim/` |
| `2026-12-31_scope_clock` | The first version, set over USB only. Also the wiring picture, `scope_xy.py`, scope snaps and the filter simulation |
| `2026-12-31_scope` | `scope_read.py`, which the other scripts use to talk to the scope |

The folders sit side by side because the scripts look for each other there. To run the tests on a Mac (needs clang, NumPy and matplotlib):

```
python3 2026-12-31_scope_clock_wifi/sim/test_all.py
```

The globe's coastlines are from [Natural Earth](https://www.naturalearthdata.com) 1:110m land, which is public domain.

The date formula in `timekeeping.h` closely follows the one published by Howard Hinnant.

## License

MIT, see [LICENSE](LICENSE). The prebuilt `.uf2` files also contain the arduino-pico core and its libraries, which have their own licenses.
