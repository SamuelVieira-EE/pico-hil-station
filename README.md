# Pico HIL validation station

RP2040 captures UART, I2C and SPI from an Arduino Mega with PIO + DMA.
Python decodes and checks it. Own preemptive scheduler, A/B bootloader.

## Status
Firmware builds and decoder unit tests pass (synthetic waveforms).
**Not yet run on hardware.** No measured numbers yet.

## Wiring (unplug first)
Common GND between boards. Each board on its own USB.

Divider, used on every row marked (D):

    Mega pin --[10k]--+-- Pico pin
                      |
                    [15k]
                      |
                     GND

| Mega           | Pico   | Note |
|----------------|--------|------|
| 18 (TX1)       | GPIO2  | (D)  |
| 20 (SDA)       | GPIO3  | direct, 4.7k pull-up to Pico 3V3 |
| 21 (SCL)       | GPIO4  | direct, 4.7k pull-up to Pico 3V3 |
| 51 (MOSI)      | GPIO5  | (D)  |
| 52 (SCK)       | GPIO6  | (D)  |
| 53 (CS)        | GPIO7  | (D)  |
| 22 (latency)   | GPIO8  | (D)  |
| (none)         | GPIO9  | latency response, leave unconnected |

**I2C: flash `mega_stim` to the Mega BEFORE connecting SDA/SCL.**
Another sketch could drive those pins at 5V straight into the Pico.
The sketch turns off the Mega's 5V pull-ups.

## Run
1. Upload `mega/mega_stim` with the Arduino IDE.
2. Build:
   `cmake -S firmware -B build && cmake --build build` (set PICO_SDK_PATH)
3. Hold BOOTSEL, plug in the Pico, copy `build/boot.uf2` to it.
4. In `host/`: `pip install -r requirements.txt`
5. Install the app: `python update.py ../build`
6. `python station.py smoke` then `python station.py demo`
7. All tests (PowerShell: use `$env:NAME="value"`):

       MEGA_PORT=/dev/ttyACM1 BUILD_DIR=../build LAT_TRIALS=1000 \
         pytest --html=report.html --self-contained-html -rs -s

Step 1 on its own: copy `build/blink.uf2`, then reinstall `boot.uf2`.

## Requirements
- REQ-001 UART 9600 and 115200, 10 captures each, zero errors
- REQ-002 I2C write decode including ACK
- REQ-003 SPI mode 0 at 1 MHz
- REQ-004 Catch bit flip, dropped ACK, glitch, wrong baud
- REQ-005 No false failures over 100 clean runs
- REQ-006 Interrupt latency under 10 us worst case
- REQ-007 Heartbeat keeps running across captures
- REQ-008 Corrupted update rejected, old image still runs

## CI vs bench
CI: lint, decoder unit tests, firmware build. Bench: everything else.

## Limits
- Updates go over USB serial, not the UART pins.
- Rollback happens if a new image hangs or resets before `CONFIRM`.
- CRC detects corruption. It does not authenticate the sender.
- Priority inheritance assumes one mutex held at a time.
- Latency includes the SDK GPIO callback dispatch.
