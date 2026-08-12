# RA8P1 SPI0 从 ESP32-S3 接收文件对接教程

> 适用工程：Renesas RA8P1 + FSP，RA8P1 作为 SPI 主机，ESP32-S3 作为 SPI 从机。  
> 当前协议：1 个 256 字节文件头块 + 若干个 256 字节数据块。  
> 当前验证结果：RA8P1 已成功接收 524288 字节，CRC32、前后哨兵和 2048 个确定性数据块全部通过。

## 1. 对接目标

需要在队友的旧 RA8P1 工程中增加以下链路：

```text
PC --TCP/Wi-Fi--> ESP32-S3 --SPI0 + READY--> RA8P1 内部 RAM
```

RA8P1 端新增内容分成三层：

| 层次 | 文件 | 作用 |
|---|---|---|
| FSP 配置 | `configuration.xml` | 生成 SPI0、TX/RX DMAC、引脚和中断实例 |
| SPI 文件驱动 | `cpk_ra8p1/drivers/drv_spi_esp.h/.c` | READY 握手、256B 分块接收、DMA cache 维护、CRC32 校验 |
| 测试应用 | `cpk_ra8p1/applications/app_spi_esp_test.c` | 512 KiB 缓冲、哨兵检查、首尾打印、确定性数据模式检查 |

不要直接编辑 `ra_gen/hal_data.c` 或 `ra_gen/pin_data.c`。它们必须由 FSP 根据 `configuration.xml` 生成。

## 2. 最终接线

两块板使用 3.3V 逻辑，必须共地。

| RA8P1 | 方向 | ESP32-S3 | 说明 |
|---|:---:|---|---|
| P702 / RSPCK0 | -> | GPIO12 / SCK | SPI 时钟，由 RA8P1 输出 |
| P701 / MOSI0 | -> | GPIO11 / MOSI | RA8P1 主出、ESP 从入 |
| P700 / MISO0 | <- | GPIO13 / MISO | ESP 主数据输出到 RA8P1 |
| P703 / SSLA0 | -> | GPIO10 / CS | 低电平选中，从机 0 |
| P401 / GPIO Input | <- | GPIO14 / DATA_READY | ESP 有已排队 SPI 事务时拉高 |
| GND | - | GND | 必须共地 |

### 2.1 P400/P409/P410 不是 SPI0

当前工程为了给 SPI0 让出 P700/P701/P702，已经把 LCD 三个控制 GPIO 改到：

| LCD 信号 | 新 RA8P1 引脚 | FSP 配置 |
|---|---|---|
| DC | P400 | GPIO Output High，Drive Capacity High |
| RESET | P409 | GPIO Output High，Drive Capacity High |
| PWM/背光 | P410 | GPIO Output High，Drive Capacity High |

`drv_spi_display.c` 中应为：

```c
#define LCD_DC_PIN              BSP_IO_PORT_04_PIN_00
#define LCD_RESET_PIN           BSP_IO_PORT_04_PIN_09
#define LCD_PWM_PIN             BSP_IO_PORT_04_PIN_10
```

如果队友旧工程仍让 LCD 使用 P700/P701/P702，必须先迁移，否则会和 SPI0 冲突。

### 2.2 READY 不要配置输入上拉

P401 当前配置为普通 GPIO Input，不启用内部上拉。ESP32-S3 的 GPIO14 是推挽输出，工作时主动输出高低电平。

- 内部上拉会让 ESP 复位或未初始化时 READY 被误判为高，不建议开启。
- 如果现场线较长、ESP 复位期间需要固定电平，可外接约 10k 欧姆下拉，而不是上拉。
- SPI MISO 也不需要 GPIO 上拉，应配置成 SPI0 外设功能。

## 3. FSP Pins 配置

打开 `configuration.xml`，进入 **Pins** 页面，配置 SPI0：

| FSP 信号 | 引脚 | Pin mode | Drive capacity |
|---|---|---|---|
| `MISO0` | P700 | Peripheral | High |
| `MOSI0` | P701 | Peripheral | High |
| `RSPCK0` | P702 | Peripheral | High |
| `SSLA0` | P703 | Peripheral | High |

SPI0 的 pin assignment 应显示：

```text
MISO0  = P700
MOSI0  = P701
RSPCK0 = P702
SSLA0  = P703
Mode   = Custom
```

另外单独配置：

```text
P401 = GPIO Input，不开启 pull-up
P400 = GPIO Output High, Drive High
P409 = GPIO Output High, Drive High
P410 = GPIO Output High, Drive High
```

生成后在 `ra_gen/pin_data.c` 中应能看到 P700 至 P703 都带：

```c
IOPORT_CFG_PERIPHERAL_PIN | IOPORT_PERIPHERAL_SPI
```

## 4. FSP Stacks 配置

进入 **Stacks** 页面，在 HAL/Common 线程中新增：

```text
Connectivity -> SPI (r_spi_b)
```

实例名必须设为 `g_spi0`，通道为 0。

### 4.1 r_spi_b 参数

| 参数 | 当前工程值 | 说明 |
|---|---|---|
| Name | `g_spi0` | 源码直接引用该实例名 |
| Channel | `0` | 对应 SPI0 和 P700-P703 |
| Operating Mode | Master | RA8P1 产生时钟和片选 |
| Clock Polarity | Low | CPOL=0 |
| Clock Phase | Edge Odd | CPHA=0，即 SPI Mode 0 |
| Bit Order | MSB First | ESP 端也是 MSB First |
| Callback | `g_spi0_callback` | 驱动等待传输完成必须使用 |
| Clock Synchronicity / Operation | **SPI operation** | 必须生成 `SPI_B_SSL_MODE_SPI` |
| Communication | Full Duplex | 即使调用 `read()`，主机仍需输出时钟 |
| SSL Polarity | Low | CS 低有效 |
| SSL Select | SSL0 | 使用 P703 / SSLA0 |
| MOSI Idle Fixing | Disable | 保持当前配置 |
| Parity | Disable | 不使用奇偶校验 |
| Byte Swap | Disable | 文件协议按字节传输 |
| Clock Source | PCLK | 当前工程配置 |
| SPCK/SSL/Next Delay | 1 | 三项都保持 1 |

最容易配错的是 **Clock Synchronicity / Operation**：

```text
正确：SPI operation        -> SPI_B_SSL_MODE_SPI
错误：Clock synchronous    -> 三线同步模式
```

错误地使用三线同步模式时，文件头可能看起来正确，但数据区会出现全 0、错位、CRC 错误或 `bad magic`。

### 4.2 SPI 速率

当前工程 `configuration.xml` 中 Requested Bitrate 为 `4000000`，FSP 生成后的实际值为：

```c
/* Actual calculated bitrate: 3906250. */
```

建议队友按以下顺序联调：

1. 首次接线验证先设 `500000`。
2. 206 字节和 512 KiB 测试都通过后，再设 `4000000`。
3. 每次修改速率后执行 **Generate Project Content**，以 `hal_data.c` 注释中的 actual bitrate 为准。

ESP32-S3 是从机，不需要在 ESP 端设置主机时钟频率。

### 4.3 中断设置

`g_spi0` 使用以下中断优先级：

| 中断 | 优先级 |
|---|---:|
| RXI | Disabled，由 RX DMAC 接管 |
| TXI | Disabled，由 TX DMAC 接管 |
| TEI | 12 |
| ERI | 12 |

### 4.4 增加 TX/RX DMAC

在 `g_spi0` 栈下面分别添加两个 **Transfer (r_dmac)** 子模块：

| 用途 | 实例名 | DMAC Channel | IPL | FSP 连接位置 |
|---|---|---:|---:|---|
| SPI0 TX | `g_transfer0` | 0 | 10 | `Transfer TX` |
| SPI0 RX | `g_transfer2` | 2 | 10 | `Transfer RX` |

两个 DMAC 通道不能和队友工程已有的 DMAC 实例冲突。如果通道 0 或 2 已被占用，可以换空闲通道，但实例名最好保持不变；如果实例名改变，还要同步生成的 `g_spi0_P_TRANSFER_TX/RX` 引用。

DMAC 必须作为 `g_spi0` 的子模块添加，不要建立成无关联的独立 Stack。正确生成后，`hal_data.c` 中应出现：

```c
.activation_source = ELC_EVENT_SPI0_TXI
.activation_source = ELC_EVENT_SPI0_RXI
```

以及：

```c
.p_transfer_tx = g_spi0_P_TRANSFER_TX,
.p_transfer_rx = g_spi0_P_TRANSFER_RX,
```

FSP SPI 驱动会在每次 `read(..., SPI_BIT_WIDTH_8_BITS)` 时按 8 位宽重新配置传输描述符，因此应用代码始终按 256 个字节发起传输。

## 5. Generate 后必须核对的内容

保存配置并执行 **Generate Project Content**。不要手改生成文件，只做以下核对。

### 5.1 `ra_gen/hal_data.h`

应声明：

```c
extern const spi_instance_t g_spi0;
extern spi_b_instance_ctrl_t g_spi0_ctrl;
extern const spi_cfg_t g_spi0_cfg;
void g_spi0_callback(spi_callback_args_t *p_args);
```

### 5.2 `ra_gen/hal_data.c`

关键值必须是：

```c
const spi_b_extended_cfg_t g_spi0_ext_cfg =
{
    .spi_clksyn  = SPI_B_SSL_MODE_SPI,
    .spi_comm    = SPI_B_COMMUNICATION_FULL_DUPLEX,
    .ssl_polarity = SPI_B_SSLP_LOW,
    .ssl_select  = SPI_B_SSL_SELECT_SSL0,
    /* 其他字段省略 */
};

const spi_cfg_t g_spi0_cfg =
{
    .channel        = 0,
    .operating_mode = SPI_MODE_MASTER,
    .clk_phase      = SPI_CLK_PHASE_EDGE_ODD,
    .clk_polarity   = SPI_CLK_POLARITY_LOW,
    .bit_order      = SPI_BIT_ORDER_MSB_FIRST,
    .p_transfer_tx  = g_spi0_P_TRANSFER_TX,
    .p_transfer_rx  = g_spi0_P_TRANSFER_RX,
    .p_callback     = g_spi0_callback,
    /* 其他字段由 FSP 生成 */
};
```

如果这里出现的不是 `SPI_B_SSL_MODE_SPI`，先回 FSP 修正，再 Generate；不要直接改 `hal_data.c`，否则下次 Generate 会被覆盖。

## 6. 文件协议

每次文件传输包含一个头块和若干数据块，每块固定 256 字节。

### 6.1 头块

| 偏移 | 长度 | 字段 | 说明 |
|---:|---:|---|---|
| 0 | 4 | `magic` | `0x46505345`，线上字节为 `45 53 50 46`，即 `ESPF` |
| 4 | 4 | `file_size` | 文件长度，小端 `uint32_t` |
| 8 | 4 | `crc32` | 整个文件的 CRC32 |
| 12 | 64 | `name` | 以 `\0` 结尾的文件名 |
| 76 | 180 | padding | 补 0 到 256 字节 |

### 6.2 数据块

- 每次 SPI 事务固定传输 256 字节，即 ESP 日志中的 `trans_len=2048 bits`。
- 最后一块不足 256 字节时，ESP 用 0 补满；RA 只复制 `file_size` 范围内的有效字节。
- CRC32 与 Python `zlib.crc32()` 一致。

### 6.3 READY 握手

```text
ESP 挂入一个 spi_slave_transaction
        |
        +-- post_setup callback: READY=1
                                |
RA 等 READY=1 -> 发起 256B SPI read -> 等 SPI callback
                                |
        +-- post_trans callback: READY=0
```

READY 只表示“当前有一块 SPI 事务已经准备好”，不能用固定延时替代。

## 7. 加入 RA8P1 驱动代码

把当前工程的以下两个文件复制到队友工程：

```text
cpk_ra8p1/drivers/drv_spi_esp.h
cpk_ra8p1/drivers/drv_spi_esp.c
```

### 7.1 对外接口

`drv_spi_esp.h` 的核心接口为：

```c
#include "hal_data.h"

#define ESP_CHUNK_SIZE (256)
#define ESP_MAGIC      (0x46505345UL)

typedef enum
{
    ESP_PULL_OK = 0,
    ESP_PULL_NO_DATA,
    ESP_PULL_TIMEOUT,
    ESP_PULL_BAD_HEADER,
    ESP_PULL_TOO_BIG,
    ESP_PULL_CRC_ERR,
    ESP_PULL_SPI_ERR,
} esp_pull_result_t;

fsp_err_t drv_spi_esp_init(void);
bool drv_spi_esp_data_ready(void);
esp_pull_result_t drv_spi_esp_pull_file(uint8_t *buf,
                                        uint32_t buf_size,
                                        uint32_t *out_len);
```

### 7.2 READY 引脚

`drv_spi_esp.c` 中必须使用 P401：

```c
#define ESP_READY_PIN BSP_IO_PORT_04_PIN_01
```

### 7.3 SPI 回调

FSP 配置中的 Callback 名必须和下面的函数完全一致：

```c
static volatile bool g_master_done = false;
static volatile spi_event_t g_master_event = SPI_EVENT_TRANSFER_ABORTED;

void g_spi0_callback(spi_callback_args_t *p_args)
{
    g_master_event = p_args->event;
    g_master_done = true;
}
```

队友工程如果已经存在同名 `g_spi0_callback()`，只能保留一个定义。

### 7.4 初始化

```c
fsp_err_t drv_spi_esp_init(void)
{
    return g_spi0.p_api->open(&g_spi0_ctrl, &g_spi0_cfg);
}
```

实际文件中还包含错误打印，建议直接复制完整文件，不要只复制上面的简化片段。

### 7.5 单块接收与 D-Cache

RA8P1 的 SPI0 RX 使用 DMAC，DMA 写内存时可能绕过 Cortex-M85 D-Cache。当前实现使用 32 字节对齐的 256B 临时块，并在 DMA 前后维护 cache：

```c
static uint8_t chunk[ESP_CHUNK_SIZE] BSP_ALIGN_VARIABLE(32);

SCB_CleanInvalidateDCache_by_Addr(dst, ESP_CHUNK_SIZE);
g_spi0.p_api->read(&g_spi0_ctrl,
                   dst,
                   ESP_CHUNK_SIZE,
                   SPI_BIT_WIDTH_8_BITS);
/* 等待 g_spi0_callback 报告 SPI_EVENT_TRANSFER_COMPLETE */
SCB_InvalidateDCache_by_Addr(dst, ESP_CHUNK_SIZE);
```

这两处 cache 操作和 32 字节对齐不能删除。删除后常见现象是：文件头偶尔正确，但数据块全 0、保留旧数据或 CRC 随机变化。

### 7.6 完整文件接收流程

`drv_spi_esp_pull_file()` 的处理顺序为：

1. READY 不为高时立即返回 `ESP_PULL_NO_DATA`，主循环不会长时间阻塞。
2. 接收第一个 256B 块并检查 `ESPF` 魔数。
3. 检查 `file_size <= buf_size`。
4. 逐块接收并复制有效字节，每 64 KiB 打印进度。
5. 对整个文件计算 CRC32。
6. CRC 一致时返回 `ESP_PULL_OK`，不一致时返回 `ESP_PULL_CRC_ERR`。
7. 对 524289B 这类有界超限帧，先把数据块丢弃读完，再返回 `ESP_PULL_TOO_BIG`，避免下一轮把残留数据块误判为文件头。

## 8. 加入 512 KiB 测试应用

复制：

```text
cpk_ra8p1/applications/app_spi_esp_test.c
```

测试应用使用 512 KiB 内部 RAM，并在数据区前后各放置 32 字节哨兵：

```c
#define ESP_RX_BUF_SIZE   (512U * 1024U)
#define ESP_RX_GUARD_SIZE (32U)

typedef struct
{
    uint8_t before[ESP_RX_GUARD_SIZE];
    uint8_t data[ESP_RX_BUF_SIZE];
    uint8_t after[ESP_RX_GUARD_SIZE];
} esp_rx_storage_t;

static esp_rx_storage_t g_esp_rx BSP_ALIGN_VARIABLE(32);
```

接收前把两个哨兵区填为 `0xA5`，接收后必须仍为 `0xA5`。大文件不打印全部内容，只打印：

- 文件长度和 CRC32；
- 前 32 字节和后 32 字节；
- `guards PASS/FAIL`；
- `pattern PASS` 或第一个错误字节的位置。

当前工程链接结果：

```text
RAM origin       = 0x22000000
RAM length       = 0x001D4000
g_esp_rx size    = 0x00080040
RAM used end     = 0x220DCF4A
剩余内部 RAM     约 988 KiB
```

队友工程的静态缓冲可能不同，必须重新检查自己的 `Debug/*.map`，不能直接套用上述剩余量。

## 9. 在 `hal_entry.c` 中接入

增加头文件和测试入口声明：

```c
#include "drv_spi_esp.h"

extern void app_spi_esp_test(void);

#define SPI_ESP_TEST_ONLY (1)
```

在 UART 初始化之后、摄像头/NPU/LCD 初始化之前调用：

```c
void hal_entry(void)
{
    drv_uart_init();

#if (SPI_ESP_TEST_ONLY != 0)
    printf("\r\n[SPI-ESP TEST MODE] 只跑SPI从ESP32-S3拉取测试...\r\n");
    app_spi_esp_test();
#endif

    /* 原摄像头、LCD、NPU 主流程继续放在后面 */
}
```

`app_spi_esp_test()` 内部是无限循环，因此测试模式不会返回。这样可排除摄像头、LCD 和 NPU 初始化对联调的干扰。

链路验收完成后，把 `SPI_ESP_TEST_ONLY` 改为 0，再设计正式业务中的接收时机和存储位置；不要直接把这个死循环测试入口放进最终业务流程。

## 10. 工程文件与构建

队友至少需要合入：

```text
configuration.xml
cpk_ra8p1/drivers/drv_spi_esp.h
cpk_ra8p1/drivers/drv_spi_esp.c
cpk_ra8p1/applications/app_spi_esp_test.c
src/hal_entry.c 中的接入代码
cpk_ra8p1/drivers/drv_spi_display.c 中 P400/P409/P410 修改（如果有 LCD）
```

操作顺序建议：

1. 先在队友工程 FSP 中完成 Pins 和 Stacks 配置。
2. 执行 **Generate Project Content**。
3. 核对 `hal_data.c` 中的 `SPI_B_SSL_MODE_SPI`、DMAC 和 callback。
4. 复制三个自定义 SPI/测试源码文件。
5. 修改 `hal_entry.c`。
6. Clean/Build 工程。

命令行构建方式：

```powershell
mingw32-make -C Debug all
```

当前工程成功构建后的大小为：

```text
text=66136, data=4636, bss=900378
```

不要手工修改 `Debug/**/subdir.mk`；它是构建系统生成文件。

## 11. 分级验收步骤

### 11.1 先测小文件

先发送已知的 `test.txt`。RA 应输出：

```text
esp pull: test.txt, 206 bytes, crc=43B7C325
esp pull OK 206 bytes, crc=43B7C325
拉取成功 206 字节
guards PASS
```

小文件用于确认接线、SPI Mode、READY 和基本 CRC。

### 11.2 再测 512 KiB

PC 端生成确定性测试文件：

```powershell
python make_spi_test_file.py spi_test_512k.bin
```

生成结果必须为：

```text
大小: 524288 CRC32: F800B99C
```

发送：

```powershell
python pc_send.py spi_test_512k.bin
```

RA8P1 的通过输出应包含：

```text
esp rx progress 65536/524288
esp rx progress 131072/524288
esp rx progress 196608/524288
esp rx progress 262144/524288
esp rx progress 327680/524288
esp rx progress 393216/524288
esp rx progress 458752/524288
esp rx progress 524288/524288
esp pull OK 524288 bytes, crc=F800B99C
guards PASS
pattern PASS, 524288 bytes
```

ESP32-S3 应包含：

```text
ESP first trans_len=2048 bits
ESP last trans_len=2048 bits
>> 推送完成 524288字节, ... ms, ... KiB/s
```

### 11.3 可靠性门槛

在 500 kHz 下连续发送 20 次 512 KiB 文件，要求：

- 每次 CRC32 都为 `F800B99C`；
- 每次都是 `guards PASS`；
- 每次都是 `pattern PASS`；
- 不出现 `bad magic`、CRC fail、READY timeout、ESP 复位或 socket timeout；
- 单次 SPI 推送不超过 20 秒。

500 kHz 通过后，再逐级测试 1 MHz、2 MHz 和当前 4 MHz 配置。

## 12. 常见问题

| 现象 | 优先检查 |
|---|---|
| RA 一直等待，没有 `esp pull` | P401/GPIO14 READY 接线；P401 是否误配成输出；ESP 是否已经收到 PC 文件 |
| `esp bad magic 00000000` | MISO P700/GPIO13；CS P703/GPIO10；是否错误使用三线同步模式 |
| `esp bad magic FFFFFFFF` | MISO 悬空、两板未共地、ESP 未上电或 CS 没有正确选中 |
| 文件头正确但数据全 0 | `SPI_B_SSL_MODE_SPI`、RX DMAC、D-Cache invalidate、MISO 接线 |
| CRC 每次随机变化 | SPI Mode 0、速率先降到 500 kHz、线长和共地、cache 维护 |
| ESP 卡在 `spi_slave_transmit` | ESP 已挂好事务但 RA 没继续产生时钟；查 READY、RA 是否超限提前退出或 SPI 回调未完成 |
| RA 编译找不到 `g_spi0` | FSP 尚未加入 `r_spi_b` 或未 Generate Project Content |
| `g_spi0_callback` 重复定义 | 队友旧代码已有同名 callback，只保留驱动中的一个定义 |
| 链接 RAM overflow | 512 KiB 测试缓冲与旧工程大数组叠加；查看 map，测试模式下暂时关闭不需要的大缓冲 |
| LCD 不显示或控制异常 | 确认 DC/RESET/PWM 已从 P700/P701/P702 改到 P400/P409/P410 |

## 13. 对接完成检查表

- [ ] LCD 控制脚已迁移到 P400/P409/P410。
- [ ] SPI0 为 P700/P701/P702/P703。
- [ ] READY 为 P401 GPIO Input，无内部上拉。
- [ ] `g_spi0` 为 Master、Mode 0、MSB First、SSL0 Low。
- [ ] Clock Synchronicity 选择 **SPI operation**。
- [ ] TX DMAC 和 RX DMAC 都挂在 `g_spi0` 下。
- [ ] Callback 为 `g_spi0_callback`。
- [ ] `hal_data.c` 生成 `SPI_B_SSL_MODE_SPI`。
- [ ] `drv_spi_esp.h/.c` 和 `app_spi_esp_test.c` 已加入工程。
- [ ] `SPI_ESP_TEST_ONLY=1`，测试入口放在 UART 初始化之后。
- [ ] 206B 小文件 CRC 通过。
- [ ] 512 KiB 文件 CRC、guards、pattern 全部通过。
- [ ] 500 kHz 连续 20 次零失败后再提高 SPI 速率。

