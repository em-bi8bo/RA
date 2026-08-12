#ifndef OTA_STAGING_H
#define OTA_STAGING_H

#include <stddef.h>
#include <stdint.h>

/* Planned inactive OSPI model/firmware staging slot. */
#define OTA_STAGING_BASE       ((uintptr_t) 0x80500000UL)
#define OTA_STAGING_SIZE       ((size_t)    0x00270000UL)
#define OTA_STAGING_SECTOR     ((size_t)    0x00001000UL)

typedef enum
{
    OTA_STAGING_OK = 0,
    OTA_STAGING_INVALID_IMAGE,
    OTA_STAGING_ERASE_FAILED,
    OTA_STAGING_WRITE_FAILED,
    OTA_STAGING_VERIFY_FAILED
} ota_staging_result_t;

ota_staging_result_t ota_staging_store(const uint8_t *image,
                                       uint32_t image_size,
                                       uint32_t expected_crc);

#endif
