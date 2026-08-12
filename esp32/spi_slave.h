// ESP32-S3 当 SPI 从机, 把WiFi收到的文件推给 RA8P1(主机)
#pragma once
#include <driver/spi_slave.h>
#include <driver/gpio.h>

#define PIN_SCK    12
#define PIN_MOSI   11
#define PIN_MISO   13
#define PIN_CS     10
#define PIN_READY  14      // 输出给RA8P1的 DATA_READY

#define CHUNK_SIZE 256     // 与RA8P1端 ESP_CHUNK_SIZE 一致
#define ESP_MAGIC  0x46505345UL   // "ESPF"
#define SPI_PROGRESS_STEP (64U * 1024U)

struct __attribute__((packed)) EspFileHeader {
  uint32_t magic;
  uint32_t file_size;
  uint32_t crc32;
  char     name[64];
};

// 传输"武装好"时拉高READY, 告诉主机可以打时钟了
void IRAM_ATTR spi_post_setup_cb(spi_slave_transaction_t *t) {
  gpio_set_level((gpio_num_t)PIN_READY, 1);
}
// 一块传完立刻拉低, 主机据此知道要等下一块
void IRAM_ATTR spi_post_trans_cb(spi_slave_transaction_t *t) {
  gpio_set_level((gpio_num_t)PIN_READY, 0);
}

bool spiSlaveInit() {
  gpio_config_t io = {};
  io.pin_bit_mask = 1ULL << PIN_READY;
  io.mode = GPIO_MODE_OUTPUT;
  gpio_config(&io);
  gpio_set_level((gpio_num_t)PIN_READY, 0);

  spi_bus_config_t bus = {};
  bus.mosi_io_num = PIN_MOSI;
  bus.miso_io_num = PIN_MISO;
  bus.sclk_io_num = PIN_SCK;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;

  spi_slave_interface_config_t slv = {};
  slv.spics_io_num = PIN_CS;
  slv.flags = 0;
  slv.queue_size = 3;
  slv.mode = 0;                      // SPI Mode 0, 与RA8P1一致
  slv.post_setup_cb = spi_post_setup_cb;
  slv.post_trans_cb = spi_post_trans_cb;

  esp_err_t err = spi_slave_initialize(SPI2_HOST, &bus, &slv, SPI_DMA_CH_AUTO);
  if (err != ESP_OK) {
    Serial.printf("SPI从机初始化失败: %s\n", esp_err_to_name(err));
    return false;
  }
  Serial.println("SPI从机已就绪, 等RA8P1来取数据");
  return true;
}

// 发送一块: 排队等主机来打时钟(post_setup_cb里会拉高READY)
// 阻塞直到主机取走这一块
static bool spiSendChunk(const uint8_t *src, size_t n,
                         const char *lengthLabel) {
  static WORD_ALIGNED_ATTR uint8_t txbuf[CHUNK_SIZE];
  static WORD_ALIGNED_ATTR uint8_t rxbuf[CHUNK_SIZE];

  memset(txbuf, 0, CHUNK_SIZE);
  if (src && n) memcpy(txbuf, src, n > CHUNK_SIZE ? CHUNK_SIZE : n);

  spi_slave_transaction_t t = {};
  t.length    = CHUNK_SIZE * 8;   // 单位是bit
  t.tx_buffer = txbuf;
  t.rx_buffer = rxbuf;

  // portMAX_DELAY: 一直等主机来取; 主机不来就卡在这
  esp_err_t err = spi_slave_transmit(SPI2_HOST, &t, portMAX_DELAY);
  if (err != ESP_OK) {
    Serial.printf("SPI发送失败: %s\n", esp_err_to_name(err));
    return false;
  }

  if (t.trans_len != CHUNK_SIZE * 8U) {
    Serial.printf("ESP trans_len错误: got=%u want=%u bits\n",
                  (unsigned)t.trans_len, (unsigned)(CHUNK_SIZE * 8U));
    return false;
  }
  if (lengthLabel) {
    Serial.printf("ESP %s trans_len=%u bits\n",
                  lengthLabel, (unsigned)t.trans_len);
  }

  // post_trans_cb 已将 READY 拉低; 保持至少一个 RTOS tick，供 RA8P1轮询检测。
  delay(1);
  return true;
}

// 把整个文件推给RA8P1: 先1块头, 再逐块数据
bool spiPushFile(const char *name, const uint8_t *data, uint32_t len, uint32_t crc) {
  EspFileHeader h = {};
  h.magic     = ESP_MAGIC;
  h.file_size = len;
  h.crc32     = crc;
  strncpy(h.name, name, sizeof(h.name) - 1);

  Serial.printf(">> 推送给RA8P1: %s, %u字节\n", name, len);
  uint32_t started = millis();
  if (!spiSendChunk((uint8_t *)&h, sizeof(h), "first")) return false;

  uint32_t sent = 0;
  while (sent < len) {
    uint32_t n = len - sent;
    if (n > CHUNK_SIZE) n = CHUNK_SIZE;
    bool isLast = (sent + n == len);
    if (!spiSendChunk(data + sent, n, isLast ? "last" : nullptr)) return false;
    sent += n;
    if ((sent % SPI_PROGRESS_STEP) == 0U || sent == len) {
      Serial.printf("   SPI %u/%u\n", sent, len);
    }
  }
  uint32_t elapsed = millis() - started;
  float kibPerSecond = elapsed ? ((float)sent * 1000.0f / (float)elapsed / 1024.0f) : 0.0f;
  Serial.printf(">> 推送完成 %u字节, %u ms, %.2f KiB/s\n",
                sent, elapsed, kibPerSecond);
  return true;
}
