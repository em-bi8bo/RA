#ifndef OTA_METADATA_H
#define OTA_METADATA_H

#include <stdint.h>

#define OTA_METADATA_ADDRESS ((uintptr_t) 0x80770000UL)
#define OTA_METADATA_MAGIC   (0x4F54414DU)
#define OTA_METADATA_COMMIT  (0x434F4D4DU)

typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint32_t sequence;
    uint32_t image_type;
    uint32_t image_version;
    uint32_t image_address;
    uint32_t image_size;
    uint32_t image_crc32;
    uint32_t record_crc32;
    uint32_t commit;
    uint8_t reserved[28];
} ota_metadata_record_t;

int ota_metadata_commit(uint32_t image_type,
                        uint32_t image_version,
                        uint32_t image_address,
                        uint32_t image_size,
                        uint32_t image_crc32);

int ota_metadata_load(ota_metadata_record_t *record);

#endif
