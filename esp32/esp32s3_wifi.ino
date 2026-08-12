#include <WiFi.h>
#include "spi_slave.h"

const char* id  = "HONOR 90 GT";     // WiFi名, PC必须连同一个网络
const char* psw = "HxF985211";       // WiFi密码

WiFiServer server(3333);             // ESP当TCP服务器, 端口3333

static const uint32_t MAX_FILE_SIZE = 1024U * 1024U;

/* WiFi收到的文件先存这里(N16R8有8MB PSRAM), 再由RA8P1来取 */
uint8_t *g_file    = NULL;
uint32_t g_fileLen = 0;
uint32_t g_fileCrc = 0;
char     g_fileName[64] = {0};
volatile bool g_hasFile = false;      // 有待取的文件

// CRC32: 与 PC 端 Python zlib.crc32 完全一致的算法
uint32_t crc32_feed(uint32_t crc, const uint8_t* d, size_t n) {
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int k = 0; k < 8; k++)
      crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1)));
  }
  return crc;
}

// 从TCP阻塞读满 n 字节; 超时或断开返回 false
bool readExact(WiFiClient& c, uint8_t* buf, size_t n, uint32_t to_ms) {
  size_t got = 0;
  uint32_t t0 = millis();
  while (got < n) {
    if (c.available()) {
      int r = c.read(buf + got, n - got);
      if (r > 0) { got += r; t0 = millis(); }
    } else {
      if (!c.connected()) return false;
      if (millis() - t0 > to_ms) return false;
      delay(1);
    }
  }
  return true;
}

// 接收一个文件, 边收边算CRC, 收完核对
void recvFile(WiFiClient& c) {
  uint8_t hdr[4];
  if (!readExact(c, hdr, 4, 5000)) { Serial.println("头超时"); return; }
  if (memcmp(hdr, "FILE", 4) != 0) { Serial.println("非FILE帧"); return; }

  uint8_t b2[2];
  if (!readExact(c, b2, 2, 5000)) return;
  uint16_t nameLen = b2[0] | (b2[1] << 8);          // 小端

  char name[128] = {0};
  if (nameLen >= sizeof(name)) { Serial.println("文件名过长"); return; }
  if (!readExact(c, (uint8_t*)name, nameLen, 5000)) return;

  uint8_t b8[8];
  if (!readExact(c, b8, 8, 5000)) return;
  uint32_t fsize = b8[0] | (b8[1]<<8) | (b8[2]<<16) | ((uint32_t)b8[3]<<24);
  uint32_t wantCrc = b8[4] | (b8[5]<<8) | (b8[6]<<16) | ((uint32_t)b8[7]<<24);

  Serial.printf(">> 接收文件: %s, %u字节, CRC=%08X\n", name, fsize, wantCrc);

  if (fsize > MAX_FILE_SIZE) {
    Serial.printf(">> ERR 文件过大 %u > %u\n", fsize, MAX_FILE_SIZE);
    c.printf("ERR too_big %u\n", MAX_FILE_SIZE);
    return;
  }

  /* 存到PSRAM, 供RA8P1稍后来取 */
  if (g_file) { free(g_file); g_file = NULL; }
  g_file = (uint8_t *)ps_malloc(fsize);
  if (!g_file) { Serial.println("PSRAM分配失败"); c.println("ERR nomem"); return; }

  uint32_t crc = 0xFFFFFFFFu;
  uint32_t got = 0;
  while (got < fsize) {
    uint32_t want = fsize - got; if (want > 1024) want = 1024;
    if (!readExact(c, g_file + got, want, 10000)) { Serial.println("内容超时"); c.println("ERR timeout"); return; }
    crc = crc32_feed(crc, g_file + got, want);      // 边收边算
    got += want;
    if ((got & 0x1FFF) < 1024) Serial.printf("   %u/%u\n", got, fsize);
  }
  crc ^= 0xFFFFFFFFu;

  if (crc == wantCrc) {
    Serial.printf(">> OK 校验通过 %08X\n", crc);
    c.printf("OK %u %08X\n", got, crc);
    g_fileLen = got;                 // 登记, 等RA8P1来取
    g_fileCrc = crc;
    strncpy(g_fileName, name, sizeof(g_fileName) - 1);
    g_hasFile = true;
  } else {
    Serial.printf(">> ERR 校验失败 收到%08X 期望%08X\n", crc, wantCrc);
    c.printf("ERR crc %08X\n", crc);
    free(g_file); g_file = NULL;     // 坏文件不推给RA8P1
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  WiFi.mode(WIFI_STA);
  WiFi.begin(id, psw);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.println("正在连接WiFi...");
  }
  Serial.println("WiFi连接成功!");
  Serial.print("ESP的IP地址: ");
  Serial.println(WiFi.localIP());
  server.begin();
  Serial.println("TCP服务器已启动, 端口3333, 等待PC发文件...");

  if (!spiSlaveInit()) {
    Serial.println("SPI不可用, 停止运行");
    while (true) delay(1000);
  }
}

void loop() {
  WiFiClient client = server.available();   // 有PC连进来吗
  if (client) {
    Serial.println(">> PC已连接");
    recvFile(client);                        // 收一个文件并校验, 存进PSRAM
    delay(50);
    client.stop();
    Serial.println(">> 本次传输结束, 连接关闭");
  }

  /* 有待取文件就推给RA8P1(阻塞在此等主机打时钟, 主机不来就一直等) */
  if (g_hasFile && g_file) {
    if (spiPushFile(g_fileName, g_file, g_fileLen, g_fileCrc)) {
      g_hasFile = false;
      free(g_file); g_file = NULL;           // 推完释放
    }
  }
}
