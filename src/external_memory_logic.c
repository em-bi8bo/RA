#include "external_memory_logic.h"

static bool range_valid(uintptr_t address, size_t length, uintptr_t begin, uintptr_t end)
{
    if ((0U == length) || (address < begin))
    {
        return false;
    }

    uintptr_t const last = address + length - 1U;
    return (last >= address) && (last < end);
}

bool external_memory_ospi_range_valid(uintptr_t address, size_t length)
{
    return range_valid(address, length, EXTERNAL_MEMORY_OSPI_BASE, EXTERNAL_MEMORY_OSPI_END);
}

bool external_memory_ospi_test_range_valid(uintptr_t address, size_t length)
{
    return range_valid(address,
                       length,
                       EXTERNAL_MEMORY_OSPI_TEST_SECTOR,
                       EXTERNAL_MEMORY_OSPI_TEST_SECTOR + EXTERNAL_MEMORY_OSPI_SECTOR_SIZE);
}

uint32_t external_memory_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFU;

    for (size_t i = 0U; i < length; i++)
    {
        crc ^= data[i];
        for (uint32_t bit = 0U; bit < 8U; bit++)
        {
            uint32_t const mask = (uint32_t) (-(int32_t) (crc & 1U));
            crc = (crc >> 1U) ^ (0xEDB88320U & mask);
        }
    }

    return ~crc;
}

uint8_t external_memory_test_pattern_byte(size_t offset)
{
    return (uint8_t) (0x5AU + ((uint32_t) offset * 0x11U));
}

uint32_t external_memory_sdram_pattern(uintptr_t address)
{
    uint32_t const word_index = (uint32_t) ((address - EXTERNAL_MEMORY_SDRAM_BASE) / sizeof(uint32_t));
    return 0xA5A50000U ^ (word_index * 0x9E3779B9U);
}
