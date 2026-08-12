#include "ota_staging.h"
#include "external_memory.h"
#include <stddef.h>
#include <stdio.h>

ota_staging_result_t ota_staging_store(const uint8_t *image,
                                       uint32_t image_size,
                                       uint32_t expected_crc)
{
    if ((NULL == image) || (0U == image_size) ||
        (image_size > OTA_STAGING_SIZE))
    {
        printf("[OTA] image size invalid: %lu\r\n", (unsigned long) image_size);
        return OTA_STAGING_INVALID_IMAGE;
    }

    uint32_t erase_size = (image_size + OTA_STAGING_SECTOR - 1U) &
                          ~(uint32_t) (OTA_STAGING_SECTOR - 1U);
    for (uint32_t offset = 0U; offset < erase_size; offset += OTA_STAGING_SECTOR)
    {
        if (EXTERNAL_MEMORY_SUCCESS !=
            external_memory_erase_sector(OTA_STAGING_BASE + offset))
        {
            printf("[OTA] erase failed at +0x%06lX\r\n", (unsigned long) offset);
            return OTA_STAGING_ERASE_FAILED;
        }
    }

    for (uint32_t offset = 0U; offset < image_size; offset += 256U)
    {
        uint32_t count = image_size - offset;
        if (count > 256U)
        {
            count = 256U;
        }
        if (EXTERNAL_MEMORY_SUCCESS !=
            external_memory_program(OTA_STAGING_BASE + offset, image + offset, count))
        {
            printf("[OTA] program failed at +0x%06lX\r\n", (unsigned long) offset);
            return OTA_STAGING_WRITE_FAILED;
        }
    }

    uint8_t verify[256];
    for (uint32_t offset = 0U; offset < image_size; offset += sizeof(verify))
    {
        uint32_t count = image_size - offset;
        if (count > sizeof(verify))
        {
            count = sizeof(verify);
        }
        if (EXTERNAL_MEMORY_SUCCESS !=
            external_memory_read(OTA_STAGING_BASE + offset, verify, count))
        {
            return OTA_STAGING_VERIFY_FAILED;
        }
    }

    uint32_t crc = external_memory_crc32((const uint8_t *) OTA_STAGING_BASE, image_size);
    if (crc != expected_crc)
    {
        printf("[OTA] verify CRC fail: got=%08lX want=%08lX\r\n",
               (unsigned long) crc, (unsigned long) expected_crc);
        return OTA_STAGING_VERIFY_FAILED;
    }

    printf("[OTA] staging PASS: %lu bytes at 0x%08lX, crc=%08lX\r\n",
           (unsigned long) image_size,
           (unsigned long) OTA_STAGING_BASE,
           (unsigned long) crc);
    return OTA_STAGING_OK;
}
