# T02 display bring-up

## Status

The C driver, ESP-IDF transport/task, and portrait pattern are implemented.
Host checks and both full-reader/diagnostic firmware builds pass. Physical panel validation is
pending pin assignments; T02 remains unchecked in CONTEXT.md until that passes.
This increment does not implement buttons, SD mounting, or reader UI.

## Prepare the hardware test

1. Remove the SD card. Until T04 explicitly initializes SD into SPI mode, its
   chip select being high alone does not guarantee safe shared-bus behavior.
2. In `idf.py menuconfig` -> **Reader board**, configure the ten required GPIOs
   using ESP32 numbers, not XIAO D-labels. Do not use GPIO18/19. Review strapping
   pins against actual wiring. No assignments are supplied by this project.
3. Configure the optional active-high **Display power GPIO** if the HAT PWR line
   is connected to a GPIO. Otherwise leave it at -1 and hold PWR high externally;
   an unconnected/floating PWR is not supported. Confirm wiring before powering.
4. In **Reader display**, enable **Run one display-only pattern on boot**.
   Conservative defaults: SPI mode 0 at 2 MHz, BUSY timeout 10 seconds.
5. Build and flash using the README commands. The main task validates the board
   before creating the display task. Unset/invalid assignments stop startup.

The test is off by default. Valid pins alone do not start it. Restarting with the
option enabled repeats one test; the task never runs an automatic refresh loop.

## What runs

- One display task at priority 3 with a 4096-byte stack owns SPI2 and the driver.
- Allocate one 66,240-byte internal framebuffer and a separate 1024-byte DMA
  transfer buffer. No second framebuffer or full RGB buffer is allocated.
- Render the portrait test, hold CS lines inactive, configure transport, enable
  optional PWR, reset, initialize, transmit both controller planes using the same
  framebuffer, perform one full refresh, and send panel deep sleep.
- Log transfer-plus-refresh elapsed time, stack minimum free bytes, and internal
  heap minimum. Host mocks are not timing or memory evidence for actual hardware.
- Free framebuffer/transport resources and delete the task. Optional PWR is held
  low after shutdown; otherwise a successful panel sleep retains the image.
- Failures stop the test, log a useful error, clean up, and require a fresh
  reset/init. Without PWR control, disconnect panel power if sleep/shutdown fails.

`app_main` runs in a task provided by ESP-IDF. It can return after starting the
display task. A task created with `xTaskCreate` must instead call `vTaskDelete`.
The BUSY poll uses `vTaskDelay`, allowing other tasks to run on the single core.
SPI transfers complete synchronously, so DMA never uses freed/overwritten scratch.
The framebuffer stays owned by this one task for the entire test.

## Protocol and address assumptions to verify on the panel

- BUSY high means busy; low means ready. An internal pull-up makes disconnected
  BUSY fail high rather than immediately reporting success.
- Hardware reset: high 20 ms, low 2 ms, high 20 ms; then software reset 0x12.
- Native width 960, height 552. Address windows use two bytes per coordinate,
  including X: the endpoint is pixel 959, not byte 119.
- Data-entry 0x01 increments X/decrements Y. Explicitly set X 0..959, Y 551..0,
  cursor X=0/Y=551 before each plane. This avoids relying on the vendor example's
  initial Y cursor of 0 while its configured window descends from 551.
- Native scan buffer is row-major, 120 bytes per row, MSB first, white=1/black=0.
  Logical portrait (x,y) maps to native (y,551-x). Native scan row zero is sent
  first starting at controller Y=551. Physical gate/source direction must still
  be checked against the mounted panel.
- Write plane 0x24 and plane 0x26 from the same host buffer, full-refresh control
  0x22=0xF7, activate 0x20. Do not enable partial refresh in this increment.
- Require BUSY to assert within 200 ms after activation, then deassert within the
  configured timeout. These are engineering guards to validate on hardware, not
  measured panel characteristics. Any failure invalidates initialized state.
- Sleep is 0x10=0x01 plus a 100 ms delay. Another image requires reset/init.

## Required physical acceptance checks

- [ ] Black/white polarity is correct; background white and square black.
- [ ] Portrait: corner 1 top-left, 2 top-right, 3 bottom-left, 4 bottom-right.
- [ ] UP reads upright; arrow points up; left bands horizontal/right bands vertical.
- [ ] Border reaches all four edges without wrap, missing rows, or mirrored content.
- [ ] Record actual transfer-plus-refresh duration and stack/heap minima.
- [ ] Pattern remains visible after panel sleep/optional PWR off.
- [ ] Disconnect BUSY: test ends with timeout and task/resources cleaned up.
- [ ] Force/observe stuck-low BUSY: activation assertion timeout is reported.

Use appropriate hardware test methods; software fault injection already verifies
bounded protocol waits but does not prove actual wiring or analog behavior.
Only mark parent T02 complete once these checks have evidence.

## Host tests and preview

Run the host build/CTest commands in README. The protocol fake tests initialization
and 16-bit addressing, use of one buffer for both planes, sleep state, every init/
frame/sleep write failure, reset/read faults, and BUSY high/low timeout paths.
Geometry tests cover four corners, polarity, clipping, coverage and buffer canaries.

Export a portrait PBM preview without hardware:

```sh
build/host/framebuffer_tests build/portrait-test.pbm
```

The preview shows intended logical orientation only; it does not prove panel scan
order. A PNG preview was generated and visually reviewed during implementation.

An enabled-path compile can use an isolated configuration without changing your
normal pins/configuration:

```sh
idf.py -B build/reader-diagnostic -D SDKCONFIG=build/reader-diagnostic/sdkconfig \
  -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;tests/sdkconfig.display-enabled' build
```

This build also keeps required pins unset and therefore cannot start hardware.

## Sources and future integration

Protocol references: Waveshare's official
[panel example](https://github.com/waveshareteam/5inch_e-Paper/blob/main/example/ESP32/EPD_5in0.cpp),
[header](https://github.com/waveshareteam/5inch_e-Paper/blob/main/example/ESP32/EPD_5in0.h),
and [transport](https://github.com/waveshareteam/5inch_e-Paper/blob/main/example/ESP32/DEV_Config.cpp).
The permission notice is preserved in `third_party/Waveshare-NOTICE.txt`.
Downloaded reference file SHA-256 values:

- `EPD_5in0.cpp`: `e5aef5edde7338d378213d3b361413ad52af4682d50603b36c25d776b6ffc4e0`
- `EPD_5in0.h`: `85785b0c81e418ffa96abd6c7248693c29c50675b4062fe648fe8aecbc0a080c`
- `DEV_Config.cpp`: `4659845e5d6769a9353450ae0d61fffbb4dfac42448f860e552ac2058120cf00`

SPI2 is temporarily owned by this bring-up transport. In T04, move bus initialization
and lifetime to the shared-bus owner, initialize/mount SD with other devices
inactive, and attach the display handle to that bus. In T06 add request/completion
queues and explicit framebuffer handoff; do not create a second display owner.
See Espressif's [shared SD/SPI guidance](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/sdspi_share.html).
