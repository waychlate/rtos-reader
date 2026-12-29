# rtos-reader: specification and implementation tasks

Specification and implementation status, 2026-10-22. The software for T01–T12
is implemented and verified by host tests and firmware builds. Hardware-dependent
acceptance remains open; parent tasks stay unchecked until that evidence exists.
Product requirements reflect the interview; engineering defaults below may be adjusted after measurement
without changing the agreed reading experience.

## Goal and working style

Build a personal e-reader from scratch with raw ESP-IDF and FreeRTOS, while learning
embedded C/C++, scheduling, queues, interrupts, mutexes, ownership, and debugging.
Explain these concepts as they enter the implementation. Use C for drivers, ISRs,
and RTOS-facing code; C++ for books, layout, and scoped resource ownership.
Do not use PlatformIO or copy crosspoint-reader.

First complete reading milestone: open an EPUB from microSD, turn pages, adjust
font size, and resume the saved position after restarting. Initial release also
includes illustrations, a book list, chapter navigation, and manual sleep.
The user will supply pin assignments in a later session.

## Hardware and repository facts

- Seeed Studio XIAO ESP32-C3: single-core RISC-V, nominal 400 KB SRAM, 4 MB flash.
  Application heap is smaller than total SRAM. Do not assume PSRAM or an S3.
- Waveshare 5inch e-Paper HAT: 960 x 552 pixels, black/white, SPI mode 0.
  Logical reading orientation is always portrait: width 552, height 960.
- One packed full framebuffer is 66,240 bytes (64.7 KiB). Start with one full
  framebuffer plus bounded transfer/decode scratch space, not double buffering.
- Advertised refresh: 0.7 s partial / 1.8 s full; panel datasheet also lists 5 s
  typical image update. Measure hardware timing; do not guarantee those latencies.
- Display and microSD share SPI2 signals with separate chip selects. Configure
  each device's mode/clock independently. All pin assignments remain open.
- The HAT also has an active-high PWR control. An optional eleventh GPIO setting
  defaults to -1; if unused, PWR must be held high externally, never floating.
- Two physical buttons, no touch. Preserve GPIO18/19 for USB debugging. Final
  wiring must account for boot strapping and wake capability; C3 deep-sleep GPIO
  wake is restricted to GPIO0–5, not all exposed pins.
- USB power for the prototype; battery operation and current optimization later.
- Actual project: root CMakeLists.txt, main/main.c, main/CMakeLists.txt and
  components/reader_*/. Hello World has been replaced with startup diagnostics
  and safe board validation.
- Preserve existing unrelated edits. Select target esp32c3 and pin/document the
  installed ESP-IDF version when implementation starts.

## Confirmed product requirements

### EPUBs and library

- Copy ordinary .epub files to microSD without required desktop preprocessing.
- Read English, DRM-free, reflowable novels. Target basic EPUB 2/3 packages.
- Book list, previous/next page, chapter navigation, adjustable font size, and
  independent automatic resume for each book.
- Support headings, paragraphs, emphasis, common English punctuation, and
  JPEG/PNG illustrations. Use package spine order, not filenames or ZIP order.
- Fixed-layout books, DRM, scripts, SVG, embedded publisher fonts, complex layouts,
  and exact publisher CSS are outside initial scope.
- Unsupported/corrupt/oversized images get visible placeholders; continue reading
  when possible. Invalid books or unreadable required chapters get clear errors
  with a way back to the library.

### Fonts and portrait layout

- Preferred font: supplied Bookerly. Verified archive: bookerly.zip at repo root.
- Inspected archive contains Bookerly.ttf (450,048 bytes), Bookerly Italic.ttf
  (452,208), Bookerly Bold.ttf (446,684), Bookerly Bold Italic.ttf (451,448),
  plus Light, LCD, and Display variants. Start with the four standard faces.
- Runtime fonts live on SD. Never load the whole TTF or all faces into RAM.
  Prove seekable font reads and bounded glyph caching on the actual C3 first.
- Preserve emphasis using bold/italic where available. Provide a small fallback
  font for menus, missing fonts, errors, and unsupported characters. Missing fonts
  must not make the UI inaccessible.
- Layout at 552 x 960 with an explicit transform to physical display addressing.
  Changing font size reflows text while preserving the passage being read.
- Illustrations appear on their own pages, keep aspect ratio, fit the reading
  area, and use black/white dithering for shading. Composite transparency onto
  white. Handle memory limits and unsupported decoder variants explicitly.

### Two-button interface

| Gesture | Reading | Menus |
| --- | --- | --- |
| Tap left | Previous page | Previous item |
| Tap right | Next page | Next item |
| Hold left | Open reading menu | Back |
| Hold right | Open chapter list | Select |
| Hold both | Sleep | Sleep |

- Reading menu exposes library, chapter list, font size, and return to reading.
- Debounce buttons. Holds do not also emit taps. Both-button sleep takes priority
  over individual holds. Clamp first/last page and menu boundaries; no book wrap.
- While rendering/refreshing, retain at most one pending page turn. Engineering
  default: a new direction replaces the pending direction. No unbounded backlog.
- Wake press only wakes; suppress gestures until the buttons have been released.

### Progress and sleep

- Save progress after every successfully completed page turn, on book close, and
  before orderly sleep. Failed display updates do not advance saved progress.
- Resume the last successfully saved passage and font size after restarting.
  Saved positions are content anchors, not page numbers or framebuffers.
- Hold both buttons to sleep. Keep the current page visible; no wallpaper or
  blanking on sleep in this release. Defer automatic idle sleep during USB work.
- Sleep the panel controller between updates as its documented sequence requires.
- Prototype engineering default: application sleep pauses reading work and sleeps
  the panel while leaving USB debugging available. Real CPU light/deep sleep is a
  later power task after wake pins and hardware behavior have been verified.
- Before sleeping, finish any display operation, flush progress, quiesce storage,
  and wait for held buttons to release to prevent immediate wake.

## Engineering design defaults

### Tasks, ownership, shared SPI

- Input task: receives minimal GPIO ISR edge events, debounces, recognizes
  gestures, and posts semantic events. ISRs use FromISR APIs, never filesystem,
  rendering, SPI transfers, blocking locks, or application sleep decisions.
- Reader/UI task: owns navigation, book/font/image I/O, layout, caches, progress,
  and framebuffer mutation while that buffer belongs to it.
- Display task: exclusively owns the panel driver/SPI handle; accepts a completed
  framebuffer, transfers/refreshes with bounded BUSY waits, then returns buffer
  ownership and success/failure. Do not enqueue pointers to task-local objects.
- With one buffer, the reader cannot overwrite/free it until display completion.
  It can process lightweight input during refresh but must defer the next render.
- ESP-IDF already arbitrates transactions between separate SPI devices. Keep a
  documented application mutex for bus sequences where needed and as a learning
  exercise; do not confuse it with filesystem synchronization. Do not hold it
  while decoding, laying out text, waiting on queues, or waiting for display BUSY.
  Never read fonts/SD recursively while holding this mutex.
- Reader initially owns filesystem access. Serialize startup/mounting; keep other
  chip selects inactive while SD is initialized into SPI mode, before display
  traffic. Do not hold the bus throughout the panel's long refresh interval.
- Bounded queues, timeouts and explicit overflow handling. Input should outrank
  heavy layout work; measure stack sizes/priorities. Block/yield instead of spin.
  Record stack high-water marks, minimum heap, and largest free block.
- Start with full refresh. Add partial refresh only after proving controller
  history, ghosting behavior, old/new image requirements, periodic full refresh,
  and panel sleep compatibility. Do not silently add a second framebuffer.

### EPUB processing, memory, and storage

- Stream ZIP entries and chapter decompression; support stored/deflated entries,
  container.xml, package metadata, manifest, spine, EPUB 2 NCX/EPUB 3 navigation.
  Resolve relative paths/fragments safely; never extract arbitrary archive paths.
- Incremental XHTML parsing, not a full document DOM or browser engine. Preserve
  paragraph/heading/emphasis/entity/image ordering; use consistent basic styling.
- FAT32 first. Never format the user's card after a mount failure. Default layout:
  /books, /fonts, /reader/cache, /reader/state. Scan /books with bounded recursion;
  show an empty-library hint when needed.
- SD caches are disposable. Keys include book content identity, font identity,
  layout settings and cache format version. Rebuild stale/corrupt caches.
- Stable anchor: book identity, spine item, deterministic content offset/token,
  including illustration position. Keep it separate from layout-specific page
  indices. Cache page starts on SD for correct backward/cross-chapter navigation.
- Lazy pagination; do not paginate the entire book before showing its first page.
  Exact total page counts are not an initial requirement.
- Journal per-book progress on SD with version/checksum and a recoverable previous
  record. Flush before declaring a save complete. FAT rename alone does not prove
  power-loss safety. On save failure, warn and retain the last good state where
  possible; do not claim the current passage was saved.
- Bound ZIP entries, path lengths, decompressed chapter bytes, image dimensions,
  parser nesting, glyph caches, open handles, and queues. Set numeric caps from
  the feasibility measurements and document them; fail gracefully at limits.
- No whole-book allocation, full RGB image, or whole-font allocation. Prefer
  row/tile image decoding with bounded scratch space.
- Wi-Fi/Bluetooth remain disabled. The future importer consumes no initial RAM.

### Recovery

- Missing SD: readable recovery screen with retry. Empty library: copy instructions.
- Missing font: fallback and notice. Unsupported image: placeholder. Invalid book:
  useful error and return to library.
- BUSY timeout: release resources, don't commit unseen progress, allow controlled
  panel reinitialization/retry. Never wait forever.
- SD removal/I/O failure: stop affected operations, avoid crash/deadlock, offer
  retry/reopen. Hot removal during writes is not guaranteed safe.
- Allocation and queue failures are checked. Repeated open/close/reflow must not
  leak. A corrupt cache must never make a valid book permanently unreadable.

## Ordered implementation tasks

Each task should produce a demonstrable increment. Do not skip the feasibility
gate and discover memory limitations only during final integration.

- [x] **T01 — Project/board setup.** Pin ESP-IDF version, select esp32c3, centralize
  board config, reject unset required pins clearly, preserve USB pins, maintain
  CMake dependencies. **Acceptance:** clean build; remove Hello World's restart
  loop; document build/flash/monitor; no invented pin assignments.
  **Completed 2026-10-21:** ESP-IDF v6.1 pinned in .idf-version (installed commit
  fff9895c82d744c7237be8847347bdd1b07c6643); ESP32-C3 build passed, application
  binary 126,816 bytes. Defaults select 4 MB flash and USB Serial/JTAG console.
  Reader board menuconfig keeps all ten GPIOs unset (-1). Validator rejects
  missing, duplicate, unavailable, and USB-reserved pins. Host CTest passed;
  README documents activation/build/configure/flash/monitor. No hardware flashed.
- [ ] **T02 — Display bring-up.** C driver for reset/init/transfer/refresh/sleep;
  one display task and portrait test pattern. **Acceptance:** corners, polarity,
  row addressing and orientation correct; measured refresh; bounded BUSY fault.
  **Learn:** task lifecycle, blocking, stack sizing.
  **Software completed 2026-10-21; parent task remains open for panel acceptance.**
  - [x] T02a: hardware-independent C protocol with verified SE8350 register data,
    16-bit address windows, bounded BUSY high/low waits, full refresh and sleep.
  - [x] T02b: one 66,240-byte framebuffer, portrait transform and asymmetric
    UP/corner/polarity pattern; host geometry/bounds checks and visual preview.
  - [x] T02c: ESP-IDF GPIO/SPI/DMA transport and single display task; checked
    allocations, cleanup, task deletion, elapsed-time and heap/stack diagnostics.
  - [x] T02d: opt-in boot test (off by default), optional PWR configuration,
    documented SD-card-removal prerequisite, protocol provenance and hardware guide.
  - [x] T02e: three host CTest suites pass; fault injection covers init/frame/sleep
    writes and BUSY failures. ESP32-C3 default and display-enabled builds pass
    without compiler warnings/errors; binaries 126,864 / 173,648 bytes respectively.
    All ten required pins plus optional PWR remain -1 in both builds. Enabled
    build contains the real display task/protocol symbols, not just the off path.
  - [ ] T02f: physical panel orientation, polarity, addressing, retained image,
    actual refresh/heap/stack measurements and BUSY fault behavior. No device
    flashed; see docs/display-bringup.md for the acceptance checklist.
- [ ] **T03 — Input.** GPIO ISR -> queue -> input task; debounce, taps, holds,
  sleep chord. Initial tunable defaults: 30 ms debounce, 600 ms individual hold,
  1.2 s both-button hold. **Acceptance:** no duplicate taps; chord suppresses
  individual holds; overflow handled. **Learn:** ISR constraints, FromISR, queues,
  preemption, priorities.
  - [x] T03a (2026-10-22): gesture engine and GPIO ISR/queue/task implemented;
    host tap, hold, bounce, chord precedence and consumed wake tests pass.
  - [ ] T03b: on-device GPIO/queue overflow verification after pins are supplied.
- [ ] **T04 — Shared SPI/SD.** FAT32 mount, file reads, mutex scope, serialized
  SD/display initialization. **Acceptance:** repeated reads/refreshes coexist;
  SD access works during BUSY; missing card recovers. **Learn:** mutex/semaphore,
  priority inheritance, lock scope, deadlock prevention.
  - [x] T04a (2026-10-22): shared SPI service, serialized FAT32 mount before display, task-owned handles and bounded mutex scope; firmware build passed.
  - [ ] T04b: physical device acceptance/measurements.
- [ ] **T05 — Memory feasibility gate.** Reserve framebuffer and realistic task
  stacks. Evaluate minimally configured FreeType custom SD streams or equivalent,
  using actual Bookerly; streaming ZIP/XHTML and JPEG/PNG decoders. Pin dependencies
  and record tradeoffs. **Acceptance:** render at two sizes; decode representative
  images; process compressed chapter; measure combined peak memory. Establish
  numeric resource caps and a heap margin (target at least 32 KiB free at peak).
  If budget fails, reduce caches/dependencies/scratch first. Explain any remaining
  scope tradeoff before changing hardware or requiring desktop preparation.
  **Learn:** heap vs stacks, fragmentation, profiling.
  - [x] T05a (2026-10-22): pinned codec sources; SD-backed, capped FreeType
    and streaming ZIP/PNG/JPEG integration passes host tests using supplied fonts.
  - [ ] T05b: combined C3 peak heap/stack and >=32 KiB free-margin measurement.
- [ ] **T06 — Display queue/ownership.** Request/completion protocol for one
  framebuffer. **Acceptance:** no races under rapid input; one pending turn;
  failures don't advance saved state; no queue waits while holding SPI mutex.
  **Learn:** producer/consumer protocols and resource ownership.
  - [x] T06a (2026-10-22): single-pointer request/completion queue and cookie acknowledgement; host ownership, coalescing and failed-frame rollback tests pass.
  - [ ] T06b: physical device acceptance/measurements.
- [ ] **T07 — EPUB/library.** Discovery, metadata, package/spine, safe paths,
  chapter navigation. **Acceptance:** one EPUB 2 and one EPUB 3 novel list/open
  in correct order; invalid ZIP/package, missing chapters, unsupported layout,
  and exceeded limits report recoverable errors.
  - [x] T07a (2026-10-22): EPUB 2/3 spine/metadata/navigation and bounded streaming chapter cache host checks pass.
  - [ ] T07b: integrated device acceptance and failure/recovery checks.
- [ ] **T08 — Text reader.** Incremental content parsing, Bookerly styles/fallback,
  portrait wrapping, size menu, lazy page indices, chapter selection, controls.
  **Acceptance:** backward/forward restores identical content across chapters;
  punctuation/emphasis work; reflow retains passage; initial page doesn't wait
  for whole-book pagination; menus work with two buttons.
  - [x] T08a (2026-10-22): Bookerly layout, forward/backward pages and reflow host checks pass.
  - [ ] T08b: integrated device acceptance and failure/recovery checks.
- [ ] **T09 — Illustrations.** JPEG/PNG, scale, alpha-to-white, dithering, separate
  pages. **Acceptance:** correct reading order and backward navigation; bounded
  decode memory; unsupported/corrupt/oversized images become placeholders.
  - [x] T09a (2026-10-22): bounded JPEG/PNG own-page rendering and alpha/dither host checks pass.
  - [ ] T09b: integrated device acceptance and failure/recovery checks.
- [ ] **T10 — Resume.** Journal, stable content anchors, saved size, cache versions.
  **Acceptance:** restart after text/image turns, reflow and chapter jumps resumes
  correctly; corrupt newest state falls back where possible; changed EPUB/font
  invalidates old layout cache; books retain independent positions.
  - [x] T10a (2026-10-22): checksummed two-slot progress journal and corrupt-newest recovery host checks pass.
  - [ ] T10b: integrated device acceptance and failure/recovery checks.
- [ ] **T11 — Manual sleep.** Coordinate panel sleep, flush, button release, wake
  suppression. **Acceptance:** page stays visible; wake doesn't turn it; held
  chord doesn't immediately wake. CPU sleep optional during USB work; hardware
  wake verification belongs to the later power task.
  - [x] T11a (2026-10-22): manual application sleep and consumed wake with latest-state power mailbox; host sleep/wake tests pass.
  - [ ] T11b: physical device acceptance/measurements.
- [ ] **T12 — Integration/docs.** Execute acceptance walkthrough and fault cases;
  record heap/stack peaks and open/turn/refresh times. Document SD layout, font
  deployment from bookerly.zip, resource limits, controls, cache recovery and
  remaining limitations.

  - [x] T12a (2026-10-22): host integration and adversarial-input suite: 8 tests pass; full ESP32-C3 reader firmware builds.
  - [x] T12c (2026-10-22): all 8 host tests also pass under AddressSanitizer,
    UndefinedBehaviorSanitizer and leak detection; repeated open/close/reflow,
    malformed inputs, cache/journal recovery and storage retry are covered.
  - [x] T12d (2026-10-22): full and diagnostic ESP-IDF v6.1 ESP32-C3 builds
    pass; SD preparation repeat-run preservation passes; library/Bookerly page
    previews inspected. README, implementation notes and this handoff updated.
  - [ ] T12b: physical device acceptance/measurements.
## Verification for the coding session

- Host checks: package/path parsing, malformed-input limits, anchors, pagination/
  reflow, image ordering, gestures/chord precedence, progress journal recovery.
  Use small self-authored or suitable public-domain fixtures.
- Device checks: physical addressing, shared SPI, buffer lifetime, combined peak
  memory, BUSY timeout, input/wake behavior. These need actual hardware evidence.
- Walkthrough: SD with two novels and Bookerly -> library -> open -> turn both
  directions across chapters/image -> resize -> restart at saved passage ->
  sleep/wake without turn -> verify independent position in another book.
- Stress rapid alternating taps and repeated open/close/reflow; confirm bounded
  queues and stable heap. Exercise missing SD/font, corrupt EPUB, oversized image,
  interrupted progress write and invalid cache.
- T01 validation: ESP-IDF v6.1 ESP32-C3 firmware build passed; host board validator
  passed valid/unset/USB/unavailable/duplicate/null cases. Generated configuration
  selects esp32c3, 4 MB flash, USB Serial/JTAG, and ten unset required GPIOs. T02
  adds an optional PWR GPIO, also unset. On-device
  behavior remains unverified; no flashing has been performed.
- T02 validation: board, framebuffer and panel-protocol CTest suites pass. Default
  and display-enabled firmware builds pass; the logical portrait preview was
  visually inspected. These do not prove physical scan direction or panel timing.

## Current handoff

The authorized software work is finished as of 2026-10-22. T01 is complete;
T02–T12 have completed software subtasks and outstanding hardware acceptance.
All ten required GPIOs and optional panel PWR remain intentionally unset. No
firmware has been flashed. Do not infer panel operation or C3 memory feasibility
from host tests or compilation.

Final verification:

- Normal host CTest: 8/8 pass. Sanitized CTest: 8/8 pass with address, undefined
  behavior and leak checks. Evidence: `build/core-tests.log` and
  `build/host-sanitize/Testing/Temporary/LastTest.log` (generated locally).
- Full reader and standalone display diagnostic compile for ESP32-C3 using
  ESP-IDF v6.1. Application binaries are respectively 463,552 and 211,072 bytes;
  both fit the configured factory partition. Incremental final builds report
  no compiler warnings/errors. Logs: `build/reader-full-build.log` and
  `build/reader-diagnostic-build.log`.
- Configuration verified: 4 MB flash, USB Serial/JTAG console, heap-backed long
  FAT filenames, C++ exceptions with a 4 KiB emergency pool; normal build has
  diagnostic mode disabled. No Wi-Fi or Bluetooth feature is implemented.
- Supplied Bookerly faces render in host tests; the core test's FreeType allocator
  peak is 60,704 bytes under its 96 KiB cap. This is one allocator in a host test,
  not total runtime memory or a C3 measurement. Combined minimum free heap and
  stack high-water marks remain mandatory; target at least 32 KiB free at peak.
- SD setup creates folders/deploys four supplied font files and preserves those
  files on a second run. Portrait library and reading previews were inspected.

Start the next session with [README.md](README.md) and
[display bring-up](docs/display-bringup.md). Supply the GPIO assignments, then run
T02f with SD removed before the integrated shared-SPI reader. Normal operation
already uses T04's shared bus service; the standalone diagnostic is a separate,
exclusive boot path. Follow [implementation notes](docs/implementation.md) for
ownership, resource limits, recovery behavior and device acceptance checklist.

Known recovery constraint: SD initialization failure preserves the existing panel
image and reports through USB; button input retries. A new graphical missing-card
screen is deferred until the shared bus can be initialized safely. Application
sleep retains the page and consumes wake input; CPU sleep/battery work is deferred.

When completing any remaining task, immediately update its checkbox and measured
evidence here. Keep hardware-dependent parent tasks unchecked until their device
acceptance criteria pass, especially T05's combined memory gate.

## Deferred work

Battery operation, measured CPU sleep/current optimization, battery monitoring,
automatic idle sleep, Wi-Fi, and a web tool importing EPUBs/fonts/wallpapers and
other assets. Keep storage/book/font interfaces reusable; do not implement the
web tool, wallpapers, wireless services or OTA now. Also defer rotation, search,
annotations, manual bookmarks, exact CSS, fixed-layout books and DRM.

## Glossary

- **Book:** publication supplied as an EPUB.
- **Library:** books on microSD.
- **Page:** one portrait screenful at current settings, or one illustration page.
- **Reading position:** stable place in content independent of page size.
- **Reading font:** typeface selected for book text.
- **Illustration:** image in the book's reading content.
- **Application sleep:** paused reader with retained page, distinct from CPU mode.

## References

- Board: https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/
- Panel: https://docs.waveshare.com/5inch_e-Paper
- Datasheet: https://files.waveshare.com/wiki/5inch_e-Paper/5inch_e-Paper_specification.pdf
- SPI: https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/spi_master.html
- SDSPI: https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/sdspi_host.html
- Shared SD bus: https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/sdspi_share.html
- Sleep: https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/system/sleep_modes.html
- C3 wake GPIOs: https://docs.espressif.com/projects/esp-idf/en/v5.2.3/esp32c3/api-reference/peripherals/gpio.html
- Font streams: https://freetype.org/freetype2/docs/reference/ft2-face_creation.html

Use documentation matching the pinned ESP-IDF version when coding; stable URLs
can move to newer releases.
