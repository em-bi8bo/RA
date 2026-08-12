# RA8P1 External Memory Port Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Port the proven 16 MiB SDRAM and 32 MiB W25Q256JV OSPI0 support into the current project and provide a protected one-sector hardware self-test without changing existing SPI0, IIC1, UART, camera, LCD, or NPU behavior.

**Architecture:** BSP warm start initializes SDRAM with board-specific drive strength. FSP owns the OSPI0 instance, while a small application driver enforces physical bounds and finite ready timeouts; a separate startup self-test exercises SDRAM and, only when explicitly enabled, the reserved blank OSPI sector at `0x81FEF000`.

**Tech Stack:** Renesas RA8P1 FSP 6.4.0, GCC Arm Embedded, `r_ospi_b`, C99, PowerShell contract tests.

---

### Task 1: Add executable migration contract

**Files:**
- Create: `tests/external_memory_contract.ps1`

- [x] **Step 1: Write the failing contract test**

  The script parses `configuration.xml` as XML and checks SDRAM enable/address shift, the `g_ospi0` module, OSPI pins, and preservation of SPI0/IIC1 modules. It also scans application code for the exact physical bounds and protected-sector gate, and rejects chip-erase calls in the self-test.

- [x] **Step 2: Run the contract and verify RED**

  Run: `powershell -NoProfile -ExecutionPolicy Bypass -File tests/external_memory_contract.ps1`

  Expected: nonzero exit because SDRAM and OSPI0 are not configured yet.

### Task 2: Merge FSP and board configuration

**Files:**
- Modify: `configuration.xml`
- Modify: `ra_cfg/fsp_cfg/bsp/bsp_mcu_family_cfg.h`
- Create: `ra_cfg/fsp_cfg/r_ospi_b_cfg.h`
- Modify: `ra_gen/hal_data.c`
- Modify: `ra_gen/hal_data.h`
- Modify: `ra_gen/pin_data.c`
- Create: `ra/fsp/src/r_ospi_b/r_ospi_b.c`
- Create: `ra/fsp/inc/instances/r_ospi_b.h`
- Create: `ra/fsp/inc/api/r_spi_flash_api.h`

- [x] **Step 1: Merge persistent FSP configuration**

  Enable SDRAM and select address shift `.8`. Add the FSP 6.4.0 `r_ospi_b` component, `g_ospi0` module, driver config, HAL stack entry, and P100/P101/P103/P107/P803/P808 pin mappings. Preserve all current module IDs and pins.

- [x] **Step 2: Merge generated artifacts**

  Add the OSPI vendor driver/header/config from the same FSP 6.4.0 reference project, add only the `g_ospi0` declarations/definitions to current `hal_data`, add only six OSPI pins to current `pin_data`, and update BSP SDRAM/security macros without replacing current SPI0/IIC1 settings.

- [x] **Step 3: Validate XML and generated symbols**

  Run XML parsing and `rg` checks for `g_ospi0`, `BSP_CFG_SDRAM_ENABLED`, and all six pins.

### Task 3: Add board SDRAM initialization and capacity assertions

**Files:**
- Modify: `src/hal_warmstart.c`
- Modify: `script/fsp.ld`

- [x] **Step 1: Apply proven SDRAM drive strength before initialization**

  Add the board pin list and call it immediately before `R_BSP_SdramInit(true)`.

- [x] **Step 2: Add physical-capacity linker assertions**

  Assert `__ddsc_SDRAM_END <= 0x69000000` and `__ddsc_OSPI0_CS0_END <= 0x82000000` in the persistent linker wrapper.

### Task 4: Implement bounded external-memory driver and tests

**Files:**
- Create: `src/external_memory.h`
- Create: `src/external_memory.c`
- Modify: `src/hal_entry.c`

- [x] **Step 1: Implement OSPI bounds and ready handling**

  Provide `external_memory_init()`, bounded read/erase/program operations, finite status polling, 64-byte writes, OSPI prefetch flush, D-cache invalidation, and CRC-32. Runtime ranges are limited to `0x80000000..0x81FFFFFF`; destructive self-test operations are additionally limited to `0x81FEF000..0x81FEFFFF`.

- [x] **Step 2: Implement SDRAM representative-address test**

  Exercise deterministic and inverse 32-bit patterns at aligned offsets spanning `0x68000000..0x68FFFFFF`, restore the touched words, and print the first mismatch.

- [x] **Step 3: Implement protected OSPI sector test**

  Read all 4096 bytes first. Refuse if any byte is not `0xFF`. Otherwise erase only 4 KiB, program deterministic data in 64-byte operations, compare bytes and CRC-32, erase the same sector, then verify blank.

- [x] **Step 4: Integrate once after UART startup**

  Call the self-test before the current pressure-test infinite loop. Keep destructive OSPI testing behind `EXTERNAL_MEMORY_OSPI_DESTRUCTIVE_TEST`, enabled for the first authorized validation boot and returned to `0` after hardware PASS; read-only OSPI open and SDRAM testing remain enabled.

### Task 5: Update generated Debug build lists

**Files:**
- Modify: `Debug/sources.mk`
- Modify: `Debug/makefile`
- Modify: `Debug/src/subdir.mk`
- Create: `Debug/ra/fsp/src/r_ospi_b/subdir.mk`

- [x] **Step 1: Register the OSPI driver directory**

  Add `ra/fsp/src/r_ospi_b` to `SUBDIRS` and include its `subdir.mk` from the generated makefile.

- [x] **Step 2: Register the external-memory source**

  Add `external_memory.c/.d/.o` to the existing source build list.

### Task 6: Verify the migration

**Files:**
- Test: `tests/external_memory_contract.ps1`

- [x] **Step 1: Run the contract test and verify GREEN**

  Run: `powershell -NoProfile -ExecutionPolicy Bypass -File tests/external_memory_contract.ps1`

  Expected: all configuration, address, pin, and destructive-operation checks pass.

- [x] **Step 2: Build with the available Arm toolchain**

  Run the current Debug makefile with a compatible `arm-none-eabi-gcc` and GNU make. If the installed toolchain version cannot compile this FSP 6.4.0 project, record that exact limitation and still run direct translation-unit syntax checks where possible.

- [x] **Step 3: Inspect the link map and final source contract**

  Confirm no `.sdram` placement reaches `0x69000000`, OSPI sections stay below `0x82000000`, and only `0x81FEF000` is present as the destructive test address.

- [ ] **Step 4: Hardware acceptance**

  First boot with destructive testing disabled and confirm SDRAM/OSPI open plus pressure output. Then set `EXTERNAL_MEMORY_OSPI_DESTRUCTIVE_TEST` to `1` for one validation boot; accept only blank-check, program/CRC, final erase, and final blank PASS output, then return the switch to `0`.
