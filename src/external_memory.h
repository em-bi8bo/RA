#ifndef EXTERNAL_MEMORY_H
#define EXTERNAL_MEMORY_H

#include "external_memory_logic.h"

#include <stddef.h>
#include <stdint.h>

/* Enable for the first protected-sector validation boot, then return to 0. */
#ifndef EXTERNAL_MEMORY_OSPI_DESTRUCTIVE_TEST
#define EXTERNAL_MEMORY_OSPI_DESTRUCTIVE_TEST    (0)
#endif

typedef enum e_external_memory_result
{
    EXTERNAL_MEMORY_SUCCESS = 0,
    EXTERNAL_MEMORY_ERR_ARGUMENT,
    EXTERNAL_MEMORY_ERR_RANGE,
    EXTERNAL_MEMORY_ERR_ALIGNMENT,
    EXTERNAL_MEMORY_ERR_NOT_OPEN,
    EXTERNAL_MEMORY_ERR_OPEN,
    EXTERNAL_MEMORY_ERR_STATUS,
    EXTERNAL_MEMORY_ERR_TIMEOUT,
    EXTERNAL_MEMORY_ERR_ERASE,
    EXTERNAL_MEMORY_ERR_PROGRAM,
    EXTERNAL_MEMORY_ERR_NOT_BLANK,
    EXTERNAL_MEMORY_ERR_VERIFY,
    EXTERNAL_MEMORY_ERR_SDRAM
} external_memory_result_t;

external_memory_result_t external_memory_init(void);
external_memory_result_t external_memory_read(uintptr_t address, void *destination, size_t length);
external_memory_result_t external_memory_erase_sector(uintptr_t address);
external_memory_result_t external_memory_program(uintptr_t address, const void *source, size_t length);
external_memory_result_t external_memory_sdram_self_test(void);
external_memory_result_t external_memory_ospi_self_test(void);
void external_memory_startup_self_test(void);

#endif
