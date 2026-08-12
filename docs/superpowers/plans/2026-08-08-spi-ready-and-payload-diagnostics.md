# SPI READY And Payload Diagnostics Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Detect an invalid READY transition and make the ESP transmit bytes directly comparable with RA received bytes.

**Architecture:** The RA receiver validates its existing post-transfer READY-low wait and emits a bounded payload dump only when CRC validation fails. The ESP sender emits the matching bounded transmit-buffer dump before each blocking slave transaction. No protocol fields or SPI configuration change.

**Tech Stack:** Renesas FSP C, ESP32 Arduino/ESP-IDF SPI slave APIs.

---

### Task 1: RA8P1 Receiver Diagnostics

**Files:**
- Modify: `cpk_ra8p1/drivers/drv_spi_esp.c`
- Test: manual on-target SPI transfer of `test.txt`

- [ ] **Step 1: Build the current firmware and reproduce the CRC mismatch.**

Expected serial output contains `esp crc fail: got ... want ...` for a deliberately unstable SPI speed.

- [ ] **Step 2: Reject a missing READY-low transition.**

Replace the unchecked wait after the SPI completion callback with:

```c
if (!esp_wait_ready(false, ESP_READY_TIMEOUT))
{
    printf("esp READY did not go low after chunk\\r\\n");
    return false;
}
```

- [ ] **Step 3: Emit the first 32 payload bytes on CRC failure.**

Insert this before returning `ESP_PULL_CRC_ERR`:

```c
printf("esp rx[0..31]:");
for (uint32_t i = 0; i < got && i < 32U; i++)
{
    printf(" %02X", buf[i]);
}
printf("\\r\\n");
```

- [ ] **Step 4: Rebuild and run an on-target transfer.**

Expected: CRC failures include either the READY-low error or one `esp rx[0..31]` line.

### Task 2: ESP32-S3 Sender Diagnostics

**Files:**
- Modify: `G:/ESP32-S3开发板N16R8焊接/esp32s3蓝牙wifi代码/esp32s3蓝牙wifi代码/esp32s3_wifi/spi_slave.h`
- Test: ESP serial output during one file push

- [ ] **Step 1: Print the prepared TX buffer before queueing it.**

Insert after copying into `txbuf`:

```cpp
  Serial.print("ESP tx[0..31]:");
  for (size_t i = 0; i < 32U; i++) {
    Serial.printf(" %02X", txbuf[i]);
  }
  Serial.println();
```

- [ ] **Step 2: Compile and flash the ESP sketch.**

Expected: each header or data chunk prints one 32-byte `ESP tx[0..31]` line before `spi_slave_transmit` blocks.

- [ ] **Step 3: Compare the ESP data-chunk line with the RA failure line.**

Expected: identical bytes indicate a higher-level length/checksum issue; different bytes identify a transport or synchronization fault.
