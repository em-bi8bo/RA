#include "drv_spi_esp.h"
#include <stdio.h>
#include <string.h>

/* DATA_READY: ESP有数据时拉高 (输入) */
#define ESP_READY_PIN       BSP_IO_PORT_04_PIN_01

/* 等握手/等传输的超时: 以 100us 为单位计次 */
#define ESP_WAIT_UNIT_US    (100)
#define ESP_READY_TIMEOUT   (2000)      /* 200ms 等ESP准备好一块 */
#define ESP_READY_LOW_TIMEOUT (20)      /* 低脉冲只观察2ms, 不阻塞大文件 */
#define ESP_PROGRESS_STEP   (64U * 1024U)
#define ESP_MAX_WIRE_SIZE   (1024U * 1024U)

/* 首块头部布局(小端), 其余填充到 ESP_CHUNK_SIZE */
typedef struct __attribute__((packed))
{
    uint32_t magic;         /* "ESPF" */
    uint32_t file_size;     /* 文件总字节数 */
    uint32_t crc32;         /* 整个文件的CRC32 */
    char     name[64];      /* 文件名, 以0结尾 */
} esp_file_header_t;

/* SPI0 传输完成标志, 由 g_spi0_callback 置位 */
static volatile bool g_master_done = false;
static volatile spi_event_t g_master_event = SPI_EVENT_TRANSFER_ABORTED;
static uint32_t g_ready_low_misses = 0;

/* FSP配置里 SPI0 的 Callback 名要填 g_spi0_callback */
void g_spi0_callback(spi_callback_args_t *p_args)
{
    g_master_event = p_args->event;
    g_master_done = true;
}

/* 与PC端 zlib.crc32 / ESP端算法一致 */
static uint32_t crc32_feed(uint32_t crc, const uint8_t *d, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
    {
        crc ^= d[i];
        for (int k = 0; k < 8; k++)
        {
            crc = (crc >> 1) ^ (0xEDB88320UL & (uint32_t)(-(int32_t)(crc & 1)));
        }
    }
    return crc;
}

fsp_err_t drv_spi_esp_init(void)
{
    fsp_err_t err = g_spi0.p_api->open(&g_spi0_ctrl, &g_spi0_cfg);
    if (FSP_SUCCESS != err)
    {
        printf("%s %d err=%d\r\n", __FUNCTION__, __LINE__, err);
    }
    return err;
}

bool drv_spi_esp_data_ready(void)
{
    bsp_io_level_t lvl = BSP_IO_LEVEL_LOW;
    g_ioport.p_api->pinRead(g_ioport.p_ctrl, ESP_READY_PIN, &lvl);
    return (BSP_IO_LEVEL_HIGH == lvl);
}

/* 等 DATA_READY 变成期望电平; 超时返回false */
static bool esp_wait_ready(bool want_high, uint32_t timeout_cnt)
{
    for (uint32_t i = 0; i < timeout_cnt; i++)
    {
        if (drv_spi_esp_data_ready() == want_high)
        {
            return true;
        }
        R_BSP_SoftwareDelay(ESP_WAIT_UNIT_US, BSP_DELAY_UNITS_MICROSECONDS);
    }
    return false;
}

/* 收一块: 等ESP拉高READY -> SPI读满一块 -> 等READY落下(表示ESP在备下一块) */
static bool esp_recv_chunk(uint8_t *dst)
{
    if (!esp_wait_ready(true, ESP_READY_TIMEOUT))
    {
        return false;
    }

    /* Diagnostic canary: if RX DMA does not write, the dump remains A5. */
    memset(dst, 0xA5, ESP_CHUNK_SIZE);

    /* Ensure no dirty cache line can later overwrite the RX DMA result. */
    SCB_CleanInvalidateDCache_by_Addr(dst, ESP_CHUNK_SIZE);

    g_master_done = false;
    g_master_event = SPI_EVENT_TRANSFER_ABORTED;
    fsp_err_t err = g_spi0.p_api->read(&g_spi0_ctrl, dst, ESP_CHUNK_SIZE,
                                      SPI_BIT_WIDTH_8_BITS);
    if (FSP_SUCCESS != err)
    {
        printf("spi0 read err=%d\r\n", err);
        return false;
    }

    /* 等本块传输完成(回调置位) */
    for (uint32_t i = 0; i < ESP_READY_TIMEOUT; i++)
    {
        if (g_master_done) break;
        R_BSP_SoftwareDelay(ESP_WAIT_UNIT_US, BSP_DELAY_UNITS_MICROSECONDS);
    }
    if (!g_master_done)
    {
        return false;
    }
    if (SPI_EVENT_TRANSFER_COMPLETE != g_master_event)
    {
        printf("spi0 transfer event=%d\r\n", (int)g_master_event);
        return false;
    }

    /* SPI RX DMA bypasses the CM85 D-Cache. Drop a previous chunk cached at
     * this address before the CPU parses or copies the newly received bytes. */
    SCB_InvalidateDCache_by_Addr(dst, ESP_CHUNK_SIZE);

    /*
     * ESP会在完成回调中拉低READY，随后很快挂入下一事务并重新拉高。
     * RA在传输完成回调后才开始轮询，可能错过这个低脉冲；READY为高时
     * 已表示下一事务就绪，因此记录该情况但不丢失当前文件同步。
     */
    if (!esp_wait_ready(false, ESP_READY_LOW_TIMEOUT))
    {
        g_ready_low_misses++;
    }
    return true;
}

esp_pull_result_t drv_spi_esp_pull_file(uint8_t *buf, uint32_t buf_size,
                                       uint32_t *out_len)
{
    static uint8_t chunk[ESP_CHUNK_SIZE] BSP_ALIGN_VARIABLE(32);
    esp_file_header_t hdr;

    if (out_len) *out_len = 0;
    g_ready_low_misses = 0;

    /* ESP没数据就直接返回, 不阻塞主循环 */
    if (!drv_spi_esp_data_ready())
    {
        return ESP_PULL_NO_DATA;
    }

    /* --- 第1块: 头部 --- */
    if (!esp_recv_chunk(chunk))
    {
        return ESP_PULL_TIMEOUT;
    }
    memcpy(&hdr, chunk, sizeof(hdr));

    if (ESP_MAGIC != hdr.magic)
    {
        printf("esp bad magic %08lX\r\n", (unsigned long)hdr.magic);
        return ESP_PULL_BAD_HEADER;
    }
    hdr.name[sizeof(hdr.name) - 1] = '\0';
    if (hdr.file_size > buf_size)
    {
        printf("esp file too big %lu > %lu\r\n",
               (unsigned long)hdr.file_size, (unsigned long)buf_size);

        /* 把有界的超限帧读完，避免下一轮把数据块误当成文件头。 */
        if (hdr.file_size <= ESP_MAX_WIRE_SIZE)
        {
            uint32_t discarded = 0;
            while (discarded < hdr.file_size)
            {
                if (!esp_recv_chunk(chunk))
                {
                    printf("esp discard timeout at %lu/%lu\r\n",
                           (unsigned long) discarded,
                           (unsigned long) hdr.file_size);
                    return ESP_PULL_TIMEOUT;
                }
                uint32_t left = hdr.file_size - discarded;
                discarded += (left > ESP_CHUNK_SIZE) ? ESP_CHUNK_SIZE : left;
                if (((discarded % ESP_PROGRESS_STEP) == 0U) ||
                    (discarded == hdr.file_size))
                {
                    printf("esp discard progress %lu/%lu\r\n",
                           (unsigned long) discarded,
                           (unsigned long) hdr.file_size);
                }
            }
        }
        return ESP_PULL_TOO_BIG;
    }
    printf("esp pull: %s, %lu bytes, crc=%08lX\r\n",
           hdr.name, (unsigned long)hdr.file_size, (unsigned long)hdr.crc32);

    /* --- 后续块: 数据, 最后一块不足则补零, 只取有效部分 --- */
    uint32_t got = 0;
    while (got < hdr.file_size)
    {
        if (!esp_recv_chunk(chunk))
        {
            printf("esp timeout at %lu/%lu\r\n",
                   (unsigned long)got, (unsigned long)hdr.file_size);
            return ESP_PULL_TIMEOUT;
        }
        uint32_t left = hdr.file_size - got;
        uint32_t n    = (left > ESP_CHUNK_SIZE) ? ESP_CHUNK_SIZE : left;
        memcpy(buf + got, chunk, n);
        got += n;
        if (((got % ESP_PROGRESS_STEP) == 0U) || (got == hdr.file_size))
        {
            printf("esp rx progress %lu/%lu\r\n",
                   (unsigned long) got,
                   (unsigned long) hdr.file_size);
        }
    }

    /* --- 整体CRC校验 --- */
    if (out_len) *out_len = got;
    uint32_t crc = crc32_feed(0xFFFFFFFFUL, buf, got) ^ 0xFFFFFFFFUL;
    if (crc != hdr.crc32)
    {
        printf("esp crc fail: got %08lX want %08lX\r\n",
               (unsigned long)crc, (unsigned long)hdr.crc32);
        printf("esp rx[0..31]:");
        for (uint32_t i = 0; i < got && i < 32U; i++)
        {
            printf(" %02X", buf[i]);
        }
        printf("\r\n");
        return ESP_PULL_CRC_ERR;
    }

    printf("esp pull OK %lu bytes, crc=%08lX\r\n",
           (unsigned long) got, (unsigned long) crc);
    if (g_ready_low_misses > 0U)
    {
        printf("esp READY low pulse missed %lu times\r\n",
               (unsigned long) g_ready_low_misses);
    }
    return ESP_PULL_OK;
}
