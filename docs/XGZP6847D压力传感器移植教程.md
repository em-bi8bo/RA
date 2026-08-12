# XGZP6847D 100KPG 压力传感器移植教程

本文对应当前工程中的 XGZP6847D 驱动实现，目标是将压力传感器原封不动移植到另一个 Renesas RA8P1 工程。

## 1. 当前实现概览

传感器通过 IIC1 连接，使用 7 位地址 `0x6D`，标准速率 100 kHz。驱动采用“写寄存器启动测量、轮询 BUSY、逐寄存器读取 5 字节数据”的方式。

代码文件：

| 文件 | 作用 |
|---|---|
| `cpk_ra8p1/drivers/drv_xgzp6847.h` | 寄存器常量、错误码、测量结构、换算函数、API 声明 |
| `cpk_ra8p1/drivers/drv_xgzp6847.c` | IIC 初始化、IIC 回调、寄存器读写、测量流程 |
| `cpk_ra8p1/applications/app_xgzp6847_test.c` | 初始化重试、周期采样和串口打印示例 |

移植时直接复制上述三个文件即可。不要只复制应用文件，否则会缺少驱动实现。

## 2. 硬件连接

当前工程使用 IIC1：

| XGZP6847D | RA8P1 | 说明 |
|---|---|---|
| VCC | 传感器规定电源 | 电平必须与 RA8P1 I/O 兼容 |
| GND | GND | 必须共地 |
| SDA | P511 / IIC1 SDA1 | 开漏数据线 |
| SCL | P512 / IIC1 SCL1 | 开漏时钟线 |

SDA 和 SCL 必须有上拉电阻。若传感器模块没有板载上拉，请在 SDA、SCL 各增加约 2.2 kOhm 至 4.7 kOhm 上拉到 IIC 电源电压。不要把总线直接配置成普通推挽输出。

压力接口按照传感器机械规格连接。100KPG 型号的压力范围、供电和介质要求以传感器数据手册为准。

## 3. FSP 配置

在 e2 studio 的 FSP Configuration 中添加：

1. 添加 `I2C Master (r_iic_master)`。
2. 实例名称设为 `g_i2c1`。
3. 通道选择 `IIC1` / channel `1`。
4. Rate 选择 `Standard`，即 `100000 bps`。
5. Slave Address 填 `0x6D`。
6. Address mode 选择 `7-bit`。
7. Timeout mode 选择 `Short mode`。
8. Timeout SCL low 选择 `Enabled`。
9. Callback 填写：

```text
xgzp_i2c_callback
```

10. 中断优先级可使用当前工程的 IIC1 配置（IRQ priority 12）。
11. Pins 页面将：

```text
IIC1 SCL1 -> P512
IIC1 SDA1 -> P511
```

生成代码后必须能看到以下对象：

```c
extern const i2c_master_instance_t g_i2c1;
extern iic_master_instance_ctrl_t g_i2c1_ctrl;
extern const i2c_master_cfg_t g_i2c1_cfg;
```

生成的配置应等价于：

```c
const i2c_master_cfg_t g_i2c1_cfg = {
    .channel = 1,
    .rate = I2C_MASTER_RATE_STANDARD,
    .slave = 0x6D,
    .addr_mode = I2C_MASTER_ADDR_MODE_7BIT,
    .p_callback = xgzp_i2c_callback,
};
```

如果目标工程已有 `g_i2c1`，不要重复创建实例，只修改已有实例参数和回调名称。

## 4. 工程文件和头文件路径

将驱动目录加入编译路径：

```text
cpk_ra8p1/drivers
```

确保驱动源文件被加入工程构建：

```text
drv_xgzp6847.c
```

应用测试文件不是驱动必需项。若只想在业务层调用，可不复制 `app_xgzp6847_test.c`，自行调用驱动 API。

驱动依赖：

```c
#include "hal_data.h"
#include "r_iic_master.h"
#include "r_bsp.h"
```

这些头文件由 FSP 工程提供。`hal_data.h` 必须声明 `g_i2c1`。

## 5. 驱动 API

### 初始化

```c
xgzp6847_result_t drv_xgzp6847_init(void);
```

初始化会：

1. 打开 `g_i2c1`；
2. 将从机地址设置为 `0x6D`；
3. 延时 10 ms 等待传感器稳定。

初始化成功后不要在每次采样前重复调用。若返回 `FSP_ERR_ALREADY_OPEN`，驱动会按已打开处理。

### 读取

```c
xgzp6847_measurement_t measurement;
xgzp6847_result_t result = drv_xgzp6847_read(&measurement);
```

结构体字段：

```c
typedef struct
{
    int32_t pressure_raw;
    int16_t temperature_raw;
    int32_t pressure_pa_x100;
    int32_t temperature_milli_c;
} xgzp6847_measurement_t;
```

单位：

- `pressure_pa_x100`：Pa 的 100 倍。例如 `-700000` 表示 `-7000.00 Pa`。
- `temperature_milli_c`：摄氏度的 1000 倍。例如 `22839` 表示 `22.839 C`。
- `pressure_raw`、`temperature_raw`：传感器原始码。

换算常量：

```c
#define XGZP6847_PRESSURE_K (64L)
pressure_pa_x100 = pressure_raw * 100 / 64;
temperature_milli_c = temperature_raw * 1000 / 256;
```

## 6. 采样流程和寄存器

驱动使用的寄存器：

| 寄存器 | 值 | 用途 |
|---:|---:|---|
| `0x30` | `0x0A` | 启动一次测量 |
| `0x30` | bit 3 | BUSY 状态，1 表示测量中 |
| `0x06` | 3 字节 | 压力原始值 MSB 到 LSB |
| `0x09` | 2 字节 | 温度原始值 MSB 到 LSB |

一次 `drv_xgzp6847_read()` 的顺序为：

```text
write(0x30, 0x0A)
重复 read(0x30)，直到 BUSY bit3 清零
read(0x06)、read(0x07)、read(0x08)
read(0x09)、read(0x0A)
```

单次 IIC 传输超时为 20 ms，测量轮询最多 100 次、每次间隔 1 ms。

## 7. 业务层调用示例

```c
#include "drv_xgzp6847.h"
#include <stdio.h>

void pressure_task(void)
{
    xgzp6847_measurement_t m;

    while (XGZP6847_SUCCESS != drv_xgzp6847_init())
    {
        printf("XGZP6847D init failed\r\n");
        R_BSP_SoftwareDelay(1000, BSP_DELAY_UNITS_MILLISECONDS);
    }

    while (1)
    {
        if (XGZP6847_SUCCESS == drv_xgzp6847_read(&m))
        {
            printf("pressure=%ld.%02ld Pa, temperature=%ld.%03ld C\r\n",
                   (long) (m.pressure_pa_x100 / 100),
                   (long) (m.pressure_pa_x100 % 100),
                   (long) (m.temperature_milli_c / 1000),
                   (long) (m.temperature_milli_c % 1000));
        }
        else
        {
            printf("XGZP6847D read failed\r\n");
        }
        R_BSP_SoftwareDelay(500, BSP_DELAY_UNITS_MILLISECONDS);
    }
}
```

负数格式化时建议像当前 `app_xgzp6847_test.c` 一样先取绝对值再打印，否则 C 语言的负数取余可能出现负的小数部分。

## 8. 错误码

```c
XGZP6847_SUCCESS                 = 0
XGZP6847_ERR_I2C                  = 1
XGZP6847_ERR_TRANSFER_TIMEOUT     = 2
XGZP6847_ERR_MEASUREMENT_TIMEOUT  = 3
XGZP6847_ERR_INVALID_ARGUMENT     = 4
```

常见现象：

| 现象 | 优先检查 |
|---|---|
| `read failed, code=1` | SDA/SCL 接线、上拉、电源、地址 `0x6D`、IIC1 是否被其他模块占用 |
| `code=2` | IIC 中断、回调名称、总线是否被拉低、SCL low timeout |
| `code=3` | 传感器未完成测量、电源/压力状态异常、命令寄存器通信 |
| `code=4` | 调用时传入了空的测量结构体指针 |

按压气嘴或快速改变压力时，短暂通信失败通常优先从供电、接插件、上拉和总线波形检查；不要只通过提高采样频率掩盖问题。

## 9. 迁移检查清单

- [ ] 已复制 `drv_xgzp6847.h` 和 `drv_xgzp6847.c`。
- [ ] `g_i2c1` 实例存在，通道为 IIC1/channel 1。
- [ ] IIC 速率为 100 kHz。
- [ ] 从机地址为 7-bit `0x6D`，不是左移后的 `0xDA`。
- [ ] Callback 精确填写为 `xgzp_i2c_callback`。
- [ ] P511 配置为 SDA1，P512 配置为 SCL1。
- [ ] SDA/SCL 有外部上拉，电压与 RA8P1 I/O 匹配。
- [ ] `drv_xgzp6847.c` 已加入构建系统。
- [ ] 业务层只初始化一次，再周期调用 `drv_xgzp6847_read()`。
- [ ] 串口输出使用正确的有符号数格式。

## 10. 当前工程证据

- 驱动实现：`cpk_ra8p1/drivers/drv_xgzp6847.c`
- 驱动接口：`cpk_ra8p1/drivers/drv_xgzp6847.h`
- 应用示例：`cpk_ra8p1/applications/app_xgzp6847_test.c`
- IIC1 FSP 配置：`configuration.xml` 中 `module.driver.i2c_on_iic_master`、`iic1.scl1.p512`、`iic1.sda1.p511`
- 生成实例：`ra_gen/hal_data.c` 中的 `g_i2c1_cfg` 和 `g_i2c1`

