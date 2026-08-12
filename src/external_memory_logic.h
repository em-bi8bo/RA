#ifndef EXTERNAL_MEMORY_LOGIC_H
#define EXTERNAL_MEMORY_LOGIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EXTERNAL_MEMORY_SDRAM_BASE              ((uintptr_t) 0x68000000UL)
#define EXTERNAL_MEMORY_SDRAM_SIZE              ((size_t) 0x01000000UL)
#define EXTERNAL_MEMORY_SDRAM_END               (EXTERNAL_MEMORY_SDRAM_BASE + EXTERNAL_MEMORY_SDRAM_SIZE)

#define EXTERNAL_MEMORY_OSPI_BASE               ((uintptr_t) 0x80000000UL)
#define EXTERNAL_MEMORY_OSPI_SIZE               ((size_t) 0x02000000UL)
#define EXTERNAL_MEMORY_OSPI_END                (EXTERNAL_MEMORY_OSPI_BASE + EXTERNAL_MEMORY_OSPI_SIZE)
#define EXTERNAL_MEMORY_OSPI_SECTOR_SIZE        ((size_t) 0x00001000UL)
#define EXTERNAL_MEMORY_OSPI_PROGRAM_SIZE       ((size_t) 64U)
#define EXTERNAL_MEMORY_OSPI_TEST_SECTOR        ((uintptr_t) 0x81FEF000UL)

bool external_memory_ospi_range_valid(uintptr_t address, size_t length);
bool external_memory_ospi_test_range_valid(uintptr_t address, size_t length);
uint32_t external_memory_crc32(const uint8_t *data, size_t length);
uint8_t external_memory_test_pattern_byte(size_t offset);
uint32_t external_memory_sdram_pattern(uintptr_t address);

#endif
