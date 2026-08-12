#include "external_memory.h"

#include "hal_data.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define EXTERNAL_MEMORY_READY_TIMEOUT_MS    (30000U)
#define EXTERNAL_MEMORY_CACHE_LINE_SIZE     ((uintptr_t) 32U)

static bool g_ospi_opened = false;

static void external_memory_ospi_flush(void)
{
    R_XSPI0->BMCTL1 = (1UL << R_XSPI0_BMCTL1_PBUFCLRCH_Pos);
    __DSB();
    __ISB();
}

static void external_memory_cache_invalidate(uintptr_t address, size_t length)
{
#if BSP_CFG_DCACHE_ENABLED
    uintptr_t const start = address & ~(EXTERNAL_MEMORY_CACHE_LINE_SIZE - 1U);
    uintptr_t const end = (address + length + EXTERNAL_MEMORY_CACHE_LINE_SIZE - 1U) &
                          ~(EXTERNAL_MEMORY_CACHE_LINE_SIZE - 1U);
    SCB_InvalidateDCache_by_Addr((void *) start, (int32_t) (end - start));
#else
    FSP_PARAMETER_NOT_USED(address);
    FSP_PARAMETER_NOT_USED(length);
#endif
    __DSB();
    __ISB();
}

static void external_memory_cache_clean_invalidate(uintptr_t address, size_t length)
{
#if BSP_CFG_DCACHE_ENABLED
    uintptr_t const start = address & ~(EXTERNAL_MEMORY_CACHE_LINE_SIZE - 1U);
    uintptr_t const end = (address + length + EXTERNAL_MEMORY_CACHE_LINE_SIZE - 1U) &
                          ~(EXTERNAL_MEMORY_CACHE_LINE_SIZE - 1U);
    SCB_CleanDCache_by_Addr((void *) start, (int32_t) (end - start));
    SCB_InvalidateDCache_by_Addr((void *) start, (int32_t) (end - start));
#else
    FSP_PARAMETER_NOT_USED(address);
    FSP_PARAMETER_NOT_USED(length);
#endif
    __DSB();
    __ISB();
}

static external_memory_result_t external_memory_wait_ready(const char *stage)
{
    for (uint32_t elapsed_ms = 0U; elapsed_ms < EXTERNAL_MEMORY_READY_TIMEOUT_MS; elapsed_ms++)
    {
        spi_flash_status_t status = {0};
        fsp_err_t const err = g_ospi0.p_api->statusGet(g_ospi0.p_ctrl, &status);
        if (FSP_SUCCESS != err)
        {
            printf("[EXTMEM] OSPI %s status failed, fsp=%d\r\n", stage, (int) err);
            return EXTERNAL_MEMORY_ERR_STATUS;
        }
        if (!status.write_in_progress)
        {
            return EXTERNAL_MEMORY_SUCCESS;
        }

        R_BSP_SoftwareDelay(1U, BSP_DELAY_UNITS_MILLISECONDS);
    }

    printf("[EXTMEM] OSPI %s timeout after %lu ms\r\n",
           stage,
           (unsigned long) EXTERNAL_MEMORY_READY_TIMEOUT_MS);
    return EXTERNAL_MEMORY_ERR_TIMEOUT;
}

external_memory_result_t external_memory_init(void)
{
    if (g_ospi_opened)
    {
        return EXTERNAL_MEMORY_SUCCESS;
    }

    fsp_err_t const err = g_ospi0.p_api->open(g_ospi0.p_ctrl, g_ospi0.p_cfg);
    if ((FSP_SUCCESS != err) && (FSP_ERR_ALREADY_OPEN != err))
    {
        printf("[EXTMEM] OSPI open failed, fsp=%d\r\n", (int) err);
        return EXTERNAL_MEMORY_ERR_OPEN;
    }

    g_ospi_opened = true;
    return external_memory_wait_ready("open");
}

external_memory_result_t external_memory_read(uintptr_t address, void *destination, size_t length)
{
    if (NULL == destination)
    {
        return EXTERNAL_MEMORY_ERR_ARGUMENT;
    }
    if (!g_ospi_opened)
    {
        return EXTERNAL_MEMORY_ERR_NOT_OPEN;
    }
    if (!external_memory_ospi_range_valid(address, length))
    {
        return EXTERNAL_MEMORY_ERR_RANGE;
    }

    external_memory_ospi_flush();
    external_memory_cache_invalidate(address, length);
    memcpy(destination, (const void *) address, length);
    return EXTERNAL_MEMORY_SUCCESS;
}

external_memory_result_t external_memory_erase_sector(uintptr_t address)
{
    if (!g_ospi_opened)
    {
        return EXTERNAL_MEMORY_ERR_NOT_OPEN;
    }
    if (!external_memory_ospi_range_valid(address, EXTERNAL_MEMORY_OSPI_SECTOR_SIZE))
    {
        return EXTERNAL_MEMORY_ERR_RANGE;
    }
    if (0U != (address & (EXTERNAL_MEMORY_OSPI_SECTOR_SIZE - 1U)))
    {
        return EXTERNAL_MEMORY_ERR_ALIGNMENT;
    }

    fsp_err_t const err = g_ospi0.p_api->erase(g_ospi0.p_ctrl,
                                                (uint8_t *) address,
                                                (uint32_t) EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
    if (FSP_SUCCESS != err)
    {
        printf("[EXTMEM] OSPI sector erase failed at 0x%08lX, fsp=%d\r\n",
               (unsigned long) address,
               (int) err);
        return EXTERNAL_MEMORY_ERR_ERASE;
    }

    external_memory_result_t const result = external_memory_wait_ready("erase");
    external_memory_ospi_flush();
    external_memory_cache_invalidate(address, EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
    return result;
}

external_memory_result_t external_memory_program(uintptr_t address, const void *source, size_t length)
{
    if (NULL == source)
    {
        return EXTERNAL_MEMORY_ERR_ARGUMENT;
    }
    if (!g_ospi_opened)
    {
        return EXTERNAL_MEMORY_ERR_NOT_OPEN;
    }
    if (!external_memory_ospi_range_valid(address, length))
    {
        return EXTERNAL_MEMORY_ERR_RANGE;
    }
    if ((0U != (address & 7U)) || (0U != (length & 7U)))
    {
        return EXTERNAL_MEMORY_ERR_ALIGNMENT;
    }

    uint64_t staging_words[EXTERNAL_MEMORY_OSPI_PROGRAM_SIZE / sizeof(uint64_t)];
    uint8_t * const staging = (uint8_t *) staging_words;
    const uint8_t * const bytes = (const uint8_t *) source;
    size_t offset = 0U;

    while (offset < length)
    {
        uintptr_t const destination = address + offset;
        size_t const page_remaining = EXTERNAL_MEMORY_OSPI_PROGRAM_SIZE -
                                      (destination & (EXTERNAL_MEMORY_OSPI_PROGRAM_SIZE - 1U));
        size_t chunk = length - offset;
        if (chunk > page_remaining)
        {
            chunk = page_remaining;
        }

        memcpy(staging, bytes + offset, chunk);
        fsp_err_t const err = g_ospi0.p_api->write(g_ospi0.p_ctrl,
                                                   staging,
                                                   (uint8_t *) destination,
                                                   (uint32_t) chunk);
        if (FSP_SUCCESS != err)
        {
            printf("[EXTMEM] OSPI program failed at 0x%08lX, fsp=%d\r\n",
                   (unsigned long) destination,
                   (int) err);
            return EXTERNAL_MEMORY_ERR_PROGRAM;
        }

        external_memory_result_t const result = external_memory_wait_ready("program");
        if (EXTERNAL_MEMORY_SUCCESS != result)
        {
            return result;
        }
        offset += chunk;
    }

    external_memory_ospi_flush();
    external_memory_cache_invalidate(address, length);
    return EXTERNAL_MEMORY_SUCCESS;
}

static void external_memory_sdram_store(uintptr_t address, uint32_t value)
{
    *((volatile uint32_t *) address) = value;
    external_memory_cache_clean_invalidate(address, sizeof(uint32_t));
}

static uint32_t external_memory_sdram_load(uintptr_t address)
{
    external_memory_cache_clean_invalidate(address, sizeof(uint32_t));
    return *((volatile uint32_t *) address);
}

external_memory_result_t external_memory_sdram_self_test(void)
{
    static const uint32_t offsets[] =
    {
        0x000000U, 0x000004U, 0x000FFCU, 0x001000U,
        0x00FFFCU, 0x010000U, 0x0FFFFCU, 0x100000U,
        0x3FFFFCU, 0x7FFFFCU, 0xBFFFFCU, 0xFFFFFCU
    };
    uint32_t saved[sizeof(offsets) / sizeof(offsets[0])];
    external_memory_result_t result = EXTERNAL_MEMORY_SUCCESS;

    for (size_t i = 0U; i < (sizeof(offsets) / sizeof(offsets[0])); i++)
    {
        uintptr_t const address = EXTERNAL_MEMORY_SDRAM_BASE + offsets[i];
        saved[i] = external_memory_sdram_load(address);
    }

    for (uint32_t inverse = 0U; inverse < 2U; inverse++)
    {
        for (size_t i = 0U; i < (sizeof(offsets) / sizeof(offsets[0])); i++)
        {
            uintptr_t const address = EXTERNAL_MEMORY_SDRAM_BASE + offsets[i];
            uint32_t value = external_memory_sdram_pattern(address);
            if (0U != inverse)
            {
                value = ~value;
            }
            external_memory_sdram_store(address, value);
        }

        for (size_t i = 0U; i < (sizeof(offsets) / sizeof(offsets[0])); i++)
        {
            uintptr_t const address = EXTERNAL_MEMORY_SDRAM_BASE + offsets[i];
            uint32_t expected = external_memory_sdram_pattern(address);
            if (0U != inverse)
            {
                expected = ~expected;
            }
            uint32_t const actual = external_memory_sdram_load(address);
            if (actual != expected)
            {
                printf("[EXTMEM] SDRAM mismatch at 0x%08lX: got=%08lX want=%08lX\r\n",
                       (unsigned long) address,
                       (unsigned long) actual,
                       (unsigned long) expected);
                result = EXTERNAL_MEMORY_ERR_SDRAM;
                break;
            }
        }
        if (EXTERNAL_MEMORY_SUCCESS != result)
        {
            break;
        }
    }

    for (size_t i = 0U; i < (sizeof(offsets) / sizeof(offsets[0])); i++)
    {
        external_memory_sdram_store(EXTERNAL_MEMORY_SDRAM_BASE + offsets[i], saved[i]);
    }

    return result;
}

external_memory_result_t external_memory_ospi_self_test(void)
{
    static uint64_t pattern_words[EXTERNAL_MEMORY_OSPI_SECTOR_SIZE / sizeof(uint64_t)];
    static uint64_t readback_words[EXTERNAL_MEMORY_OSPI_SECTOR_SIZE / sizeof(uint64_t)];
    uint8_t * const pattern = (uint8_t *) pattern_words;
    uint8_t * const readback = (uint8_t *) readback_words;
    uintptr_t const sector = EXTERNAL_MEMORY_OSPI_TEST_SECTOR;

    if (!external_memory_ospi_test_range_valid(sector, EXTERNAL_MEMORY_OSPI_SECTOR_SIZE))
    {
        return EXTERNAL_MEMORY_ERR_RANGE;
    }

    external_memory_result_t result = external_memory_read(sector,
                                                            readback,
                                                            EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
    if (EXTERNAL_MEMORY_SUCCESS != result)
    {
        return result;
    }

    for (size_t i = 0U; i < EXTERNAL_MEMORY_OSPI_SECTOR_SIZE; i++)
    {
        if (0xFFU != readback[i])
        {
            printf("[EXTMEM] OSPI test refused: first nonblank byte at 0x%08lX is %02X\r\n",
                   (unsigned long) (sector + i),
                   (unsigned int) readback[i]);
            return EXTERNAL_MEMORY_ERR_NOT_BLANK;
        }
        pattern[i] = external_memory_test_pattern_byte(i);
    }

    printf("[EXTMEM] OSPI protected sector blank; testing 0x%08lX only\r\n",
           (unsigned long) sector);
    result = external_memory_erase_sector(sector);
    if (EXTERNAL_MEMORY_SUCCESS == result)
    {
        result = external_memory_program(sector, pattern, EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
    }
    if (EXTERNAL_MEMORY_SUCCESS == result)
    {
        result = external_memory_read(sector, readback, EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
    }

    if (EXTERNAL_MEMORY_SUCCESS == result)
    {
        uint32_t const expected_crc = external_memory_crc32(pattern, EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
        uint32_t const actual_crc = external_memory_crc32(readback, EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
        for (size_t i = 0U; i < EXTERNAL_MEMORY_OSPI_SECTOR_SIZE; i++)
        {
            if (pattern[i] != readback[i])
            {
                printf("[EXTMEM] OSPI verify mismatch +0x%04lX: got=%02X want=%02X\r\n",
                       (unsigned long) i,
                       (unsigned int) readback[i],
                       (unsigned int) pattern[i]);
                result = EXTERNAL_MEMORY_ERR_VERIFY;
                break;
            }
        }
        if ((EXTERNAL_MEMORY_SUCCESS == result) && (expected_crc != actual_crc))
        {
            result = EXTERNAL_MEMORY_ERR_VERIFY;
        }
        printf("[EXTMEM] OSPI CRC got=%08lX want=%08lX\r\n",
               (unsigned long) actual_crc,
               (unsigned long) expected_crc);
    }

    external_memory_result_t const cleanup_result = external_memory_erase_sector(sector);
    if (EXTERNAL_MEMORY_SUCCESS != cleanup_result)
    {
        return cleanup_result;
    }

    external_memory_result_t const blank_read_result = external_memory_read(sector,
                                                                             readback,
                                                                             EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
    if (EXTERNAL_MEMORY_SUCCESS != blank_read_result)
    {
        return blank_read_result;
    }
    for (size_t i = 0U; i < EXTERNAL_MEMORY_OSPI_SECTOR_SIZE; i++)
    {
        if (0xFFU != readback[i])
        {
            printf("[EXTMEM] OSPI final blank verify failed at 0x%08lX\r\n",
                   (unsigned long) (sector + i));
            return EXTERNAL_MEMORY_ERR_VERIFY;
        }
    }

    return result;
}

void external_memory_startup_self_test(void)
{
    printf("\r\n[EXTMEM] SDRAM/OSPI startup test\r\n");

    external_memory_result_t result = external_memory_sdram_self_test();
    printf("[EXTMEM] SDRAM %s, code=%d\r\n",
           (EXTERNAL_MEMORY_SUCCESS == result) ? "PASS" : "FAIL",
           (int) result);

    result = external_memory_init();
    if (EXTERNAL_MEMORY_SUCCESS != result)
    {
        printf("[EXTMEM] OSPI init FAIL, code=%d\r\n", (int) result);
        return;
    }

    uint64_t probe_words[2] = {0U, 0U};
    uint8_t * const probe = (uint8_t *) probe_words;
    result = external_memory_read(EXTERNAL_MEMORY_OSPI_BASE, probe, sizeof(probe_words));
    if (EXTERNAL_MEMORY_SUCCESS != result)
    {
        printf("[EXTMEM] OSPI read probe FAIL, code=%d\r\n", (int) result);
        return;
    }
    printf("[EXTMEM] OSPI read PASS, first4=%02X %02X %02X %02X\r\n",
           (unsigned int) probe[0], (unsigned int) probe[1],
           (unsigned int) probe[2], (unsigned int) probe[3]);

#if EXTERNAL_MEMORY_OSPI_DESTRUCTIVE_TEST
    result = external_memory_ospi_self_test();
    printf("[EXTMEM] OSPI protected-sector test %s, code=%d\r\n",
           (EXTERNAL_MEMORY_SUCCESS == result) ? "PASS" : "FAIL/REFUSED",
           (int) result);
#else
    printf("[EXTMEM] OSPI destructive test disabled\r\n");
#endif
}
