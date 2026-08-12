#ifndef OTA_BOOT_HANDOFF_H
#define OTA_BOOT_HANDOFF_H

#include "ota_metadata.h"

#define OTA_MCUBOOT_SECONDARY_ADDRESS ((uintptr_t) 0x02088000UL)
#define OTA_MCUBOOT_SECONDARY_SIZE    (0x00068000UL)

typedef enum
{
    OTA_HANDOFF_READY = 0,
    OTA_HANDOFF_NO_METADATA,
    OTA_HANDOFF_TOO_LARGE,
    OTA_HANDOFF_UNSUPPORTED
} ota_handoff_result_t;

ota_handoff_result_t ota_boot_handoff_check(ota_metadata_record_t const * record);

#endif
