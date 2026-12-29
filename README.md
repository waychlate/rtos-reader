# rtos-reader

ESP-IDF/FreeRTOS firmware for a Seeed Studio XIAO ESP32-C3, Waveshare 5inch
960×552 black/white e-Paper HAT, shared-SPI microSD, and two buttons or serial-monitor keys.
Reading is portrait, 552×960. Breadboard pins are set in sdkconfig.defaults.

The software now includes direct EPUB 2/3 novel reading, Bookerly regular/bold/
italic, font-size changes, chapter navigation, separate JPEG/PNG illustration
pages, durable per-book resume, last-book reopening, and manual application sleep.
Unsupported illustrations become placeholders. A host simulator uses the same core.
**Physical display, shared-bus operation, and combined C3 peak memory are still
unverified. Nothing has been flashed.** Task evidence is in [CONTEXT.md](CONTEXT.md).

## Build the firmware

The SDK is pinned to **ESP-IDF v6.1** in [.idf-version](.idf-version). Development
uses SDK commit `fff9895c82d744c7237be8847347bdd1b07c6643`. No PlatformIO is used.
On this machine:

```sh
source /home/doa/.espressif/tools/activate_idf_v6.1.sh
idf.py -B build/reader-full -D SDKCONFIG=build/reader-full/sdkconfig build
idf.py -B build/reader-full menuconfig
```

On another machine, install/activate ESP-IDF v6.1 first. Use the repository root.
The separate build directory keeps its own sdkconfig, generated from sdkconfig.defaults.
Fresh defaults select ESP32-C3, 4 MB flash, USB Serial/JTAG console, heap long
filenames, C++ exception recovery, and the single-app layout in partitions.csv.
Existing configurations must enable heap long filenames and C++ exceptions;
CMake rejects configurations missing these requirements.

In **Reader board**, supply ESP32 GPIO numbers, not XIAO D-labels, for SPI clock/
MOSI/MISO, display CS/DC/reset/BUSY, SD CS, and left/right buttons. The breadboard's
pins come from sdkconfig.defaults; an existing sdkconfig overrides them. Leave both
buttons at -1 to use serial keys (see Controls). An optional active-high HAT PWR GPIO also defaults to -1;
when not driven by a GPIO, hold PWR high externally. Never leave it floating.
The validator rejects missing/duplicate pins, GPIO18/19 (USB), and unexposed GPIOs.
Check actual wiring/boot behavior for GPIO2/8/9. Buttons are active-low with internal
pull-ups: press connects the configured button pin to ground.

Normal startup runs the reader after validation. Keep **Reader display → Run one
display-only pattern** disabled for normal use. That opt-in T02 test requires SD
removal; see [display bring-up](docs/display-bringup.md).

After configuring pins, rebuild and flash an attached board (replace PORT):

```sh
idf.py -B build/reader-full build
idf.py -B build/reader-full -p PORT flash monitor
```

Exit the monitor with Ctrl+]. With unset pins, hardware startup stops cleanly,
without a restart loop or GPIO/SPI initialization.

## Prepare the SD card

Use FAT32. The firmware never formats a card automatically. With the card mounted
at an existing directory, deploy the supplied font archive:

```sh
python3 tools/prepare_sd.py /path/to/mounted/card
```

The helper keeps existing font files. Copy ordinary DRM-free reflowable EPUBs
into `/books`; no desktop book conversion is required.

```text
/books/novel.epub
/fonts/Bookerly.ttf
/fonts/Bookerly Bold.ttf
/fonts/Bookerly Italic.ttf
/fonts/Bookerly Bold Italic.ttf
/reader/cache/       generated, disposable
/reader/state/       two-slot progress journals; keep these for resume
```

Missing/corrupt fonts fall back to a small readable font. Missing style faces can
use regular Bookerly. First opening builds chapter caches as needed; total page
counts are not required. Caches are keyed by book content and parser version;
page-history caches also include font identity and size. Delete cache files while
the reader is stopped to force rebuilding, keeping `/reader/state` for progress.

## Controls

| Gesture | Reading | Menus |
| --- | --- | --- |
| Tap left/right | Previous/next page | Previous/next item |
| Hold left | Reading menu | Back (library: rescan) |
| Hold right | Chapters | Select (empty library: rescan) |
| Hold both | Sleep | Sleep |

Without buttons, type in `idf.py monitor`: `a`/`d` tap left/right, `A`/`D` hold
left/right, `s` sleep, `w` wake. Keys post events directly, bypassing the timings below.

Individual hold is 600 ms; both-button hold is 1.2 seconds; debounce is 30 ms.
Hold gestures suppress taps. Overlapping buttons before an individual hold has
fired form a chord. A later second press cannot retract an already emitted hold.
At most one turn is pending while rendering/refreshing; the newest direction wins.
Wake presses only wake, with release required before another gesture.

Sleep pauses the application, leaves the image visible, and keeps USB debugging
available. The panel sleeps after each update; CPU deep sleep and battery-current
optimization are later work. Progress is committed after successful display
completion. A failed update cannot advance it. The next boot reopens the last book.

## Tests and simulator

Host checks require CMake, Ninja, a C/C++ compiler, Python 3, and the supplied
bookerly.zip. Third-party codec sources are vendored; host tests do not need SDK
activation, external system codec libraries, or network downloads.

```sh
cmake -S tests -B build/host -G Ninja
cmake --build build/host
ctest --test-dir build/host --output-on-failure
```

Eight tests cover board pins, panel commands/faults, buffer addressing, gestures,
EPUB 2/3, fonts, PNG/JPEG, layout/reflow, UI/ownership, journals, and invalid input.
Fixtures/images are self-authored. Fonts are read from the supplied archive.

For AddressSanitizer, UBSan (errors are fatal), and leak checks:

```sh
cmake -S tests -B build/host-sanitize -G Ninja -D READER_SANITIZE=ON
cmake --build build/host-sanitize
ctest --test-dir build/host-sanitize --output-on-failure
```

LeakSanitizer needs a normal process environment without ptrace tracing. In the
agent sandbox that check required running the tests outside the sandbox.

Make a simulator card and export a portrait PBM (viewable with image tools):

```sh
python3 tools/make_fixtures.py build/simulator-sd
build/host/reader_sim build/simulator-sd build/library.pbm
build/host/reader_sim build/simulator-sd build/reading.pbm 's'
```

Simulator commands: `<`/`>` taps, `m` hold left, `s` hold right, `z` sleep, `w` wake.
Each acknowledged frame uses the same application/layout/font/image code as the
firmware. Simulator progress persists in its card directory, so later runs resume.

## Implementation and limitations

Read [implementation notes](docs/implementation.md) for task ownership, memory
limits, recovery behavior, and the remaining hardware acceptance checklist.
[Dependency sources and local patches](third_party/README.md) document licensing
and reproducibility. The future web importer, wallpapers, battery power, search,
annotations, rotation and OTA are deferred.
