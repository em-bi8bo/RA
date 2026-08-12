# RA8P1 external SDRAM and OSPI migration design

## 1. Goal

Port the proven external SDRAM and OSPI Flash foundation from `D:\blinky_edited`
into the current `blinky` project without replacing the existing SPI0-to-ESP32,
IIC1 pressure sensor, LCD, camera, UART, or NPU configuration.

This stage prepares for ESP32-assisted remote updates. It does not implement the
complete OTA state machine, model A/B switching, firmware bootloader update, or
cloud protocol.

## 2. Verified hardware map

- External SDRAM physical range: `0x68000000` through `0x68FFFFFF` (16 MiB).
- External OSPI Flash: Winbond W25Q256JV, 32 MiB.
- OSPI Flash physical range: `0x80000000` through `0x81FFFFFF`.
- OSPI0 test sector: `0x81FEF000` through `0x81FEFFFF` (4 KiB).

The current project storage layout is defined by
`dual_firmware_and_cloud_model_deployment.md` and supersedes the earlier generic
12 MiB model-slot proposal in `CLOUD_ACTIVE_LEARNING_OTA_DESIGN.md`:

| Region | Start | Size | End | Status |
|---|---:|---:|---:|---|
| Model A / current nut model | `0x80000000` | erase span `0x270000` | `0x8026FFFF` | In use |
| Capture firmware repository | `0x80400000` | `0x68000` | `0x80467FFF` | In use |
| Blinky firmware repository | `0x80480000` | `0x68000` | `0x804E7FFF` | In use |
| Model B / inactive staging | `0x80500000` | `0x270000` | `0x8076FFFF` | Planned |
| Model metadata | `0x80770000` | Separate erase block(s) | Not fixed in this stage | Planned |
| Protected test sector | `0x81FEF000` | `0x1000` | `0x81FEFFFF` | Test only |

The current model image payload is `0x261000` bytes, while its reserved erase
span is `0x270000`. The test sector is outside every current and planned region
listed above, but its all-`0xFF` precondition remains mandatory because the
address-window file cannot prove what has previously been programmed on a
specific board.

The supplied `memory_regions.ld` is byte-for-byte identical to the current
generated `Debug/memory_regions.ld`. Its 128 MiB SDRAM and 256 MiB OSPI lengths
describe CPU address apertures, not the capacities fitted to the board. Runtime
drivers must enforce the physical limits above.

Do not edit or copy over generated `Debug/memory_regions.ld`. Add persistent
link-time assertions to the source-controlled linker wrapper instead:

```ld
ASSERT(__ddsc_SDRAM_END <= 0x69000000,
       "SDRAM physical capacity exceeded")
ASSERT(__ddsc_OSPI0_CS0_END <= 0x82000000,
       "OSPI0 CS0 physical capacity exceeded")
```

The runtime bounds checks remain necessary because OTA writes use addresses
passed to the driver rather than statically linked OSPI sections.

The related internal MRAM layout is recorded for the later firmware-OTA stage:
MCUboot starts at `0x02000000` with size `0x20000`, primary starts at
`0x02020000` with size `0x68000`, the application payload starts at
`0x02020200`, and secondary starts at `0x02088000` with size `0x68000`. This
external-memory migration does not change the current application link address,
install MCUboot, or implement firmware switching.

## 3. Configuration migration

### 3.1 SDRAM

Merge these settings from the reference project:

- Enable BSP SDRAM initialization.
- Use the reference timing values: TRAS 6, TRCD 3, TRP 3, TWR 2, TCL 3,
  TRFC 937, TREFW 8, ARFI 10, ARFC 8, and PRC 3.
- Use address multiplex shift `.8`, which generates
  `BSP_CFG_SDRAM_MULTIPLEX_ADDR_SHIFT = 0`.
- Use little endian, continuous access, and a 32-bit bus.
- Before `R_BSP_SdramInit(true)`, apply the reference board-specific high-drive
  settings to SDRAM address, data, and control pins and high-speed/high-drive to
  SDCLK.

The existing P511/P512 IIC1 pins are outside the SDRAM pin set and remain
unchanged.

### 3.2 OSPI0

Add the FSP `r_ospi_b` module as `g_ospi0`, unit 0, channel 0, without DMAC,
XIP, DOTF, or auto-calibration. Use the reference W25Q256JV settings:

- Initial protocol: `1S-1S-1S`.
- Four-byte addressing.
- Read `0x13`, page program `0x12`, write enable `0x06`, status `0x05`.
- 4 KiB erase `0x21`, 64 KiB erase `0xDC`, chip erase `0x60`.
- Page/combination size retained from the proven configuration: 64 bytes.
- Prefetch enabled.

Add these OSPI0 pins only:

| Signal | Pin |
|---|---|
| SIO0 | P100 |
| SIO1 | P803 |
| SIO2 | P103 |
| SIO3 | P101 |
| CS0 | P107 |
| SCLK | P808 |

These pins do not overlap the current ESP32 SPI0 or pressure sensor IIC1 pins.
The current `configuration.xml` and pin configuration must be merged, not
replaced wholesale with the reference files.

## 4. Software boundaries

### 4.1 SDRAM support

Add a small external-memory self-test module. SDRAM initialization remains a
BSP warm-start responsibility; the module only verifies access after startup.

The test writes deterministic address-dependent patterns at representative
locations across the physical 16 MiB range, reads them back, then repeats with
the inverse pattern. Because SDRAM is volatile and the current project has no
runtime objects in that range, this test does not affect persistent data.

All future external buffers must use `.sdram`, `.sdram_noinit`, or another
explicit FSP SDRAM section and must remain below `0x69000000`.

### 4.2 Generic OSPI Flash driver

Do not copy the model-specific debugger programmer as the OTA storage API.
Create a generic driver with these responsibilities:

- Open `g_ospi0` and verify the device can be accessed.
- Read through the memory-mapped OSPI window.
- Query status with a finite timeout.
- Check address, length, erase alignment, and physical 32 MiB bounds.
- Erase one 4 KiB sector.
- Program data in 64-byte operations without crossing a configured page.
- Invalidate affected D-cache/prefetch state before verification reads.
- Return error codes; never stop permanently inside the driver.

Quad-read support from the reference project may be retained behind a verified
fallback to `1S-1S-1S`, but the first write/read test does not depend on Quad
mode.

## 5. Protected OSPI test

The destructive test is allowed only for sector `0x81FEF000`.

1. Read all 4096 bytes before issuing any erase command.
2. If any byte is not `0xFF`, print the first nonblank offset and abort the
   destructive test. Do not erase or write anything.
3. If the sector is entirely blank, erase exactly 4096 bytes at `0x81FEF000`.
4. Wait for completion with a finite timeout.
5. Program a deterministic pattern in 64-byte operations.
6. Invalidate cache/prefetch state and read back all 4096 bytes.
7. Verify both byte equality and CRC-32.
8. Erase the same sector again and confirm all bytes returned to `0xFF`.

No chip erase and no 64 KiB block erase are permitted in the test path. The
driver must reject test addresses outside this exact sector.

If reset or power loss occurs after the blank-sector check, only this confirmed
blank scratch sector can contain partial test data; existing model and firmware
data remain untouched.

## 6. Startup integration

The external-memory test runs once during development startup after UART
initialization and before the current infinite pressure-sensor test loop. It
prints a concise PASS/FAIL result and then returns, allowing the existing
pressure-sensor business path to continue.

The destructive OSPI portion is controlled by an explicit build-time switch.
After board validation it defaults to disabled so ordinary resets do not consume
Flash erase cycles. Read-only OSPI initialization remains available for later
OTA integration.

## 7. Diagnostics and errors

Logs must identify the failing stage and address without dumping large buffers:

- SDRAM pattern mismatch with address, expected value, and actual value.
- OSPI open/status/erase/write/read failure with FSP error value.
- Nonblank test-sector refusal with first non-`0xFF` address.
- Timeout while waiting for write or erase completion.
- Readback mismatch with offset, expected byte, actual byte, and CRC values.

## 8. Verification criteria

The migration is accepted only when all of the following are true:

- The complete firmware builds with the existing SPI0, IIC1, LCD, camera, UART,
  and NPU modules still present.
- The link map contains no SDRAM allocation at or above `0x69000000`.
- SDRAM representative-address pattern tests pass.
- OSPI opens and reads within `0x80000000` through `0x81FFFFFF`.
- A nonblank scratch sector causes a refusal with no erase command.
- A blank scratch sector passes erase, program, byte comparison, CRC-32, final
  erase, and blank verification.
- Existing OSPI data outside `0x81FEF000` through `0x81FEFFFF` is never written
  by the test code.
- Model A and the capture/blinky firmware repositories retain their pre-test
  contents and are never used as erase or program targets.
- The pressure-sensor test resumes after external-memory testing.

## 9. OTA follow-up

Once this foundation passes on hardware, the ESP32 transfer protocol can stream
4 KiB chunks into Model B at `0x80500000` while Model A remains active. The next
design will add download offsets, per-chunk acknowledgement, resumable metadata
starting at `0x80770000`, SHA-256, signature verification, A/B model selection,
and power-loss recovery. Firmware OTA remains a separate channel through the
existing OSPI firmware repositories and the internal MCUboot secondary slot.
Those features are intentionally outside this migration stage.
