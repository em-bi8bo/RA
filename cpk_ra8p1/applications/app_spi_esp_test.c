/* SPI从ESP32-S3拉取文件的测试: RA8P1当主机 */
#include "drv_spi_esp.h"
#include "ota_staging.h"
#include "ota_metadata.h"
#include "external_memory.h"
#include <stdio.h>
#include <string.h>

#define ESP_RX_BUF_SIZE       (512U * 1024U)
#define ESP_RX_GUARD_SIZE     (32U)
#define ESP_RX_GUARD_VALUE    (0xA5U)
#define ESP_TEXT_PRINT_LIMIT  (1024U)
#define ESP_TEST_BLOCK_SIZE   (256U)

typedef struct
{
    uint8_t before[ESP_RX_GUARD_SIZE];
    uint8_t data[ESP_RX_BUF_SIZE];
    uint8_t after[ESP_RX_GUARD_SIZE];
} esp_rx_storage_t;

/* data 也保持 32 字节对齐，避免 DMA cache 维护碰到前后哨兵。 */
static esp_rx_storage_t g_esp_rx BSP_ALIGN_VARIABLE(32);

static void print_hex(const char *label, const uint8_t *data, uint32_t len)
{
    printf("%s", label);
    for (uint32_t i = 0; i < len; i++)
    {
        printf(" %02X", data[i]);
    }
    printf("\r\n");
}

static bool guards_ok(void)
{
    for (uint32_t i = 0; i < ESP_RX_GUARD_SIZE; i++)
    {
        if ((ESP_RX_GUARD_VALUE != g_esp_rx.before[i]) ||
            (ESP_RX_GUARD_VALUE != g_esp_rx.after[i]))
        {
            return false;
        }
    }
    return true;
}

static uint8_t expected_pattern_byte(uint32_t absolute_offset)
{
    uint32_t block_index = absolute_offset / ESP_TEST_BLOCK_SIZE;
    uint32_t byte_offset = absolute_offset % ESP_TEST_BLOCK_SIZE;

    if (byte_offset < sizeof(uint32_t))
    {
        return (uint8_t) ((block_index >> (byte_offset * 8U)) & 0xFFU);
    }

    return (uint8_t) ((block_index * 31U + byte_offset * 17U + 0x5AU) & 0xFFU);
}

static bool verify_test_pattern(const uint8_t *data, uint32_t len)
{
    for (uint32_t offset = 0; offset < len; offset++)
    {
        uint8_t expected = expected_pattern_byte(offset);
        if (data[offset] != expected)
        {
            printf("pattern FAIL offset=%lu block=%lu expected=%02X actual=%02X\r\n",
                   (unsigned long) offset,
                   (unsigned long) (offset / ESP_TEST_BLOCK_SIZE),
                   expected,
                   data[offset]);
            return false;
        }
    }

    printf("pattern PASS, %lu bytes\r\n", (unsigned long) len);
    return true;
}

void app_spi_esp_test(void)
{
    if (FSP_SUCCESS != drv_spi_esp_init())
    {
        printf("spi esp init fail\r\n");
        return;
    }
    printf("等ESP推数据...\r\n");

    while (1)
    {
        uint32_t len = 0;
        memset(g_esp_rx.before, ESP_RX_GUARD_VALUE, sizeof(g_esp_rx.before));
        memset(g_esp_rx.after, ESP_RX_GUARD_VALUE, sizeof(g_esp_rx.after));

        esp_pull_result_t r = drv_spi_esp_pull_file(g_esp_rx.data,
                                                    sizeof(g_esp_rx.data),
                                                    &len);

        if (ESP_PULL_OK == r)
        {
            uint32_t dump_len = (len < 32U) ? len : 32U;
            printf("拉取成功 %lu 字节\r\n", (unsigned long) len);
            print_hex("前32字节:", g_esp_rx.data, dump_len);
            if (len > 32U)
            {
                print_hex("后32字节:", g_esp_rx.data + len - 32U, 32U);
            }

            printf("guards %s\r\n", guards_ok() ? "PASS" : "FAIL");

            if (len <= ESP_TEXT_PRINT_LIMIT)
            {
                printf("完整内容(%lu字节):\r\n", (unsigned long) len);
                for (uint32_t i = 0; i < len; i++)
                {
                    putchar((int) g_esp_rx.data[i]);
                }
                printf("\r\n");
            }
            else
            {
                (void) verify_test_pattern(g_esp_rx.data, len);
            }

            uint32_t image_crc = external_memory_crc32(g_esp_rx.data, len);
            if (OTA_STAGING_OK == ota_staging_store(g_esp_rx.data, len, image_crc))
            {
                (void) ota_metadata_commit(1U, 1U,
                                           (uint32_t) OTA_STAGING_BASE,
                                           len, image_crc);
            }
        }
        else if (ESP_PULL_NO_DATA != r)
        {
            printf("guards %s\r\n", guards_ok() ? "PASS" : "FAIL");
            if (len > 0U)
            {
                uint32_t dump_len = (len < 32U) ? len : 32U;
                print_hex("失败数据前32字节:", g_esp_rx.data, dump_len);
            }
            printf("拉取失败 code=%d\r\n", r);
        }

        R_BSP_SoftwareDelay(200, BSP_DELAY_UNITS_MILLISECONDS);
    }
}
