#include "ota_metadata.h"
#include "ota_staging.h"
#include "external_memory.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

int ota_metadata_commit(uint32_t image_type, uint32_t image_version,
                        uint32_t image_address, uint32_t image_size,
                        uint32_t image_crc32)
{
    ota_metadata_record_t record;
    ota_metadata_record_t verify;
    memset(&record, 0xFF, sizeof(record));
    record.magic = OTA_METADATA_MAGIC;
    record.sequence = 1U;
    record.image_type = image_type;
    record.image_version = image_version;
    record.image_address = image_address;
    record.image_size = image_size;
    record.image_crc32 = image_crc32;
    record.commit = OTA_METADATA_COMMIT;
    record.record_crc32 = external_memory_crc32((const uint8_t *) &record,
                                                offsetof(ota_metadata_record_t, record_crc32));

    if ((EXTERNAL_MEMORY_SUCCESS != external_memory_erase_sector(OTA_METADATA_ADDRESS)) ||
        (EXTERNAL_MEMORY_SUCCESS != external_memory_program(OTA_METADATA_ADDRESS, &record, sizeof(record))) ||
        (EXTERNAL_MEMORY_SUCCESS != external_memory_read(OTA_METADATA_ADDRESS, &verify, sizeof(verify))))
    {
        printf("[OTA] metadata write failed\r\n");
        return -1;
    }
    if (0 != memcmp(&record, &verify, sizeof(record)))
    {
        printf("[OTA] metadata verify failed\r\n");
        return -1;
    }
    printf("[OTA] metadata committed: type=%lu version=%lu size=%lu\r\n",
           (unsigned long) image_type, (unsigned long) image_version,
           (unsigned long) image_size);
    return 0;
}

int ota_metadata_load(ota_metadata_record_t *record)
{
    if (NULL == record)
    {
        return -1;
    }
    if (EXTERNAL_MEMORY_SUCCESS != external_memory_read(OTA_METADATA_ADDRESS,
                                                        record,
                                                        sizeof(*record)))
    {
        return -1;
    }
    if ((OTA_METADATA_MAGIC != record->magic) ||
        (OTA_METADATA_COMMIT != record->commit) ||
        (record->image_address < OTA_STAGING_BASE) ||
        (record->image_size > OTA_STAGING_SIZE) ||
        (record->image_address + record->image_size > OTA_STAGING_BASE + OTA_STAGING_SIZE))
    {
        return -1;
    }
    uint32_t saved_crc = record->record_crc32;
    record->record_crc32 = 0xFFFFFFFFU;
    uint32_t actual_crc = external_memory_crc32((const uint8_t *) record,
                                                offsetof(ota_metadata_record_t, record_crc32));
    record->record_crc32 = saved_crc;
    return (actual_crc == saved_crc) ? 0 : -1;
}
