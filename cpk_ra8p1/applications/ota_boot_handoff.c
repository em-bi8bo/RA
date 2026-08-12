#include "ota_boot_handoff.h"
#include <stddef.h>
#include <stdio.h>

ota_handoff_result_t ota_boot_handoff_check(ota_metadata_record_t const * record)
{
    if (NULL == record)
    {
        return OTA_HANDOFF_NO_METADATA;
    }
    if (record->image_size > OTA_MCUBOOT_SECONDARY_SIZE)
    {
        printf("[OTA] image %lu exceeds MCUboot secondary %lu bytes\r\n",
               (unsigned long) record->image_size,
               (unsigned long) OTA_MCUBOOT_SECONDARY_SIZE);
        return OTA_HANDOFF_TOO_LARGE;
    }
    printf("[OTA] image fits MCUboot secondary; handoff writer not configured\r\n");
    return OTA_HANDOFF_UNSUPPORTED;
}
