#ifndef DRV_SPI_ESP_H
#define DRV_SPI_ESP_H

#include "hal_data.h"

/* 一块固定 256 字节: ESP从机DMA要求4字节对齐+长度4的倍数 */
#define ESP_CHUNK_SIZE      (256)

/* 首块头部魔数 "ESPF" */
#define ESP_MAGIC           (0x46505345UL)

/* 拉取结果 */
typedef enum
{
    ESP_PULL_OK = 0,
    ESP_PULL_NO_DATA,       /* DATA_READY 一直没来 */
    ESP_PULL_TIMEOUT,       /* 传输中途超时 */
    ESP_PULL_BAD_HEADER,    /* 魔数不对 */
    ESP_PULL_TOO_BIG,       /* 超过接收缓冲区 */
    ESP_PULL_CRC_ERR,       /* CRC校验失败 */
    ESP_PULL_SPI_ERR,       /* SPI底层出错 */
} esp_pull_result_t;

fsp_err_t drv_spi_esp_init(void);

/* ESP当前有没有数据要给(DATA_READY 是否为高) */
bool drv_spi_esp_data_ready(void);

/* 主动拉取一个文件到 buf; 出参 out_len 为实际字节数
 * 内部完成: 等握手 -> 收首块头 -> 逐块收 -> CRC32校验 */
esp_pull_result_t drv_spi_esp_pull_file(uint8_t *buf, uint32_t buf_size,
                                        uint32_t *out_len);

#endif /* DRV_SPI_ESP_H */
