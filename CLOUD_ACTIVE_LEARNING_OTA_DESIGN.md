# RA8P1 坚果识别系统：云端自主学习与 OTA 部署方案

> 文档状态：方案设计，尚未在当前 `blinky` 工程中完整实现  
> 目标板卡：CPKHMI-RA8P1  
> 当前模型示例：new10 / 模型映像 v13  
> 日期：2026-08-07

## 1. 目标

建设一套完整的闭环系统，使 RA8P1 板卡能够：

1. 根据云端命令或本地策略采集彩色图片。
2. 通过 Wi-Fi 将图片和检测信息上传云端。
3. 云端保存并版本化数据集。
4. 使用视觉大模型或教师模型辅助标注。
5. 在 GPU 服务器上训练适合 RA8P1 Ethos-U55 的小型检测模型。
6. 自动完成 ONNX 导出、INT8 量化和 NPU 编译。
7. 将模型和配套固件通过 OTA 下发板卡。
8. 新版本失败时自动回滚，不依赖 J-Link 完成日常升级。

J-Link 仍用于第一次安装 Bootloader、出厂固件、设备证书，以及严重故障后的恢复。

## 2. 总体架构

```mermaid
flowchart LR
    Camera["摄像头"] --> RA["RA8P1 应用固件"]
    RA <--> WiFi["Wi-Fi 网络协处理器"]
    WiFi <--> Broker["MQTT / HTTPS 接入层"]
    Broker --> Storage["图片对象存储"]
    Broker --> DB["设备与数据集数据库"]
    Storage --> Label["视觉大模型/教师模型标注"]
    Label --> Train["GPU 训练任务"]
    Train --> Convert["ONNX + INT8 + Ethos-U55 编译"]
    Convert --> Registry["固件/模型制品仓库"]
    Registry --> OTA["OTA 发布服务"]
    OTA --> Broker
```

建议让外部 Wi-Fi 模块负责 TLS、MQTT 和 HTTPS，RA8P1 通过 SPI 与其通信。当前 UART8、UART9 已承担控制板通信和电脑调试，且 19200 波特率不适合传输彩色图片。

320×240 RGB565 原始图片大小为 153600 字节，在 19200 波特率下理论传输时间约 80 秒。SPI 或 USB 高速接口更合适；上传云端前最好压缩成 JPEG。

## 3. 双方职责

### 3.1 RA8P1 板卡负责

- 初始化摄像头、LCD、NPU、SDRAM、OSPI 和通信接口。
- 执行实时坚果检测和机械臂任务调度。
- 根据本地策略选择需要学习的图片。
- 接收云端拍照、配置和升级命令。
- 上传图片、元数据、当前预测和运行日志。
- 分块下载模型及固件。
- 将新模型写入 OSPI 备用槽。
- 校验 SHA-256、数字签名、版本和硬件兼容性。
- 重启后执行新模型自检。
- 确认新版本或自动回滚。

### 3.2 云端负责

- 设备身份认证和权限控制。
- 保存图片及元数据。
- 管理训练集、验证集、测试集及其版本。
- 调用视觉大模型或教师检测模型生成候选标签。
- 提供人工审核界面。
- 启动 GPU 训练任务。
- 导出固定输入尺寸的 ONNX。
- 使用真实摄像头图片执行 INT8 校准。
- 运行 Renesas/RUHMI/Ethos-U55 转换环境。
- 构建模型映像和配套固件。
- 执行精度、性能、兼容性和硬件在环测试。
- 对发布文件进行数字签名。
- 灰度发布、监控结果并支持远程回滚。

## 4. 板卡与云端分别发送什么

### 4.1 板卡发送给云端

| 数据 | 传输方式 | 说明 |
|---|---|---|
| 设备上线信息 | MQTT | 设备ID、硬件型号、能力和当前版本 |
| 心跳 | MQTT | 温度、运行状态、错误码、剩余空间 |
| 图片元数据 | HTTPS/MQTT | 图片尺寸、格式、预测结果、曝光参数 |
| 图片文件 | HTTPS PUT | JPEG或RGB565二进制文件 |
| 检测结果 | MQTT | 类别、objectness、类别概率、检测框 |
| 升级检查请求 | HTTPS/MQTT | 当前固件、模型、Bootloader版本 |
| 下载进度 | MQTT | 下载字节数、速度、失败原因 |
| 校验结果 | MQTT | SHA-256、签名和兼容性检查结果 |
| 启动自检结果 | MQTT | NPU状态、模型版本、推理测试结果 |
| 回滚报告 | MQTT | 回滚原因和失败版本 |

设备上线示例：

```json
{
  "device_id": "ra8p1-001",
  "hardware": "CPKHMI-RA8P1",
  "bootloader_version": 1,
  "firmware_version": 13,
  "model_version": 13,
  "model_api_version": 2,
  "camera": "OV7725",
  "image_size": [320, 240],
  "capabilities": ["capture", "inference", "model_ota", "firmware_ota"]
}
```

图片元数据示例：

```json
{
  "capture_id": "cap-20260807-000123",
  "device_id": "ra8p1-001",
  "timestamp_ms": 1786123456000,
  "width": 320,
  "height": 240,
  "format": "JPEG",
  "file_size": 38452,
  "sha256": "...",
  "model_version": 13,
  "prediction": {
    "class_id": 3,
    "class_name": "WALNUT",
    "objectness": 0.31,
    "class_probability": 0.72,
    "confidence": 0.223,
    "box": [81, 46, 152, 108]
  },
  "camera_settings": {
    "brightness": 0,
    "contrast": 0,
    "night_mode": false
  },
  "reason": "low_objectness"
}
```

### 4.2 云端发送给板卡

| 数据 | 传输方式 | 说明 |
|---|---|---|
| 拍照命令 | MQTT | 立即拍摄或按条件采集 |
| 上传授权 | HTTPS响应 | 对象存储临时上传URL |
| 采集策略 | MQTT | 置信度范围、采集间隔、每日上限 |
| 时间同步 | MQTT/NTP | 统一图片和日志时间 |
| 最新发布清单 | HTTPS | 模型、固件版本及下载地址 |
| 模型映像 | HTTPS Range GET | `nut_model_flash.bin` |
| 固件更新映像 | HTTPS Range GET | `blinky_update.signed.bin` |
| 发布签名 | Manifest内 | 防止伪造和篡改 |
| 回滚/暂停命令 | MQTT | 停止发布或退回上一版本 |

拍照命令示例：

```json
{
  "command_id": "cmd-10028",
  "type": "capture",
  "count": 3,
  "interval_ms": 500,
  "format": "JPEG",
  "quality": 75,
  "upload": true
}
```

采集策略示例：

```json
{
  "type": "sampling_policy",
  "enabled": true,
  "objectness_min": 0.15,
  "objectness_max": 0.45,
  "class_margin_max": 0.15,
  "minimum_interval_ms": 3000,
  "daily_limit": 1000
}
```

## 5. 推荐通信协议

### 5.1 MQTT 用于小消息

建议主题：

```text
devices/{device_id}/status
devices/{device_id}/telemetry
devices/{device_id}/events
devices/{device_id}/commands/capture
devices/{device_id}/commands/config
devices/{device_id}/commands/update
devices/{device_id}/ota/progress
devices/{device_id}/ota/result
```

要求：

- 使用 MQTT over TLS。
- 每块板使用独立设备证书。
- 命令必须包含 `command_id`，防止重复执行。
- 板卡收到命令后先回复 accepted/rejected，再异步执行。

### 5.2 HTTPS 用于图片和升级文件

图片上传流程：

```text
1. 板卡 POST /v1/captures/init
2. 云端返回 capture_id 和 signed_upload_url
3. 板卡 PUT signed_upload_url，上传图片二进制
4. 板卡 POST /v1/captures/{capture_id}/complete
5. 云端验证长度和SHA-256
```

升级检查流程：

```text
GET /v1/devices/{device_id}/releases/latest
```

大文件下载必须支持 HTTP Range，以便断点续传：

```http
Range: bytes=1048576-1052671
```

建议每次下载并写入 4 KB，板卡不需要把完整模型保存在RAM中。

## 6. 云端训练流程

```text
图片入库
  → 去重和质量检查
  → 大模型/教师模型自动标注
  → 人工审核低置信度标签
  → 数据集版本冻结
  → GPU训练
  → 验证集和测试集评估
  → 导出ONNX
  → INT8校准
  → Ethos-U55编译
  → 构建模型BIN和固件BIN
  → 软件回归测试
  → 硬件在环测试
  → 签名
  → 灰度发布
```

视觉大模型主要用于自动标注和发现疑难样本。真正部署到RA8P1上的仍是经过训练和压缩的小型检测网络，而不是云端大模型本身。

首版系统不建议完全自动发布。推荐：大模型自动标注、自动训练、自动测试，最后由人员点击批准发布。系统稳定后再逐步提高自动化程度。

## 7. 云端构建的发布文件

每次发布生成：

```text
release-000014/
├── manifest.json
├── manifest.sig
├── nut_model_flash.bin
├── blinky_update.signed.bin
├── metrics.json
└── release_notes.md
```

文件含义：

| 文件 | 是否发给板卡 | 作用 |
|---|---|---|
| `newXX.onnx` | 否 | 云端训练和转换的中间文件 |
| `Debug/blinky.elf` | 否 | 开发和J-Link调试文件 |
| `nut_model_flash.bin` | 是 | 外部OSPI中的NPU模型映像 |
| `blinky_update.signed.bin` | 是 | MCU内部MRAM固件OTA映像 |
| `manifest.json` | 是 | 版本、兼容性、地址、大小和哈希 |
| `manifest.sig` | 是 | 发布清单数字签名 |

发布清单示例：

```json
{
  "release_version": 14,
  "hardware": "CPKHMI-RA8P1",
  "minimum_bootloader_version": 1,
  "firmware_version": 14,
  "model_version": 14,
  "model_api_version": 2,
  "class_order": ["CHICKPEA", "CASHEW", "ALMOND", "WALNUT"],
  "input_shape": [1, 3, 224, 224],
  "input_dtype": "int8",
  "input_scale": 0.007412534,
  "input_zero_point": 0,
  "model_size": 6541312,
  "model_sha256": "...",
  "model_url": "https://server/releases/14/nut_model_flash.bin",
  "firmware_size": 65000,
  "firmware_sha256": "...",
  "firmware_url": "https://server/releases/14/blinky_update.signed.bin",
  "signature_algorithm": "ECDSA-P256",
  "created_at": "2026-08-07T12:00:00Z"
}
```

## 8. 为什么模型和固件需要成对发布

当前工程中：

- `nut_model_flash.bin` 保存四个NPU子图的量化模型数据。
- `blinky` 固件保存NPU命令流、CPU上采样代码、张量地址、Arena大小和调用顺序。

重新训练或重新量化后，命令流、量化参数、张量地址、模型数据大小及子图数量可能变化。因此不能默认只更新模型BIN。

Manifest必须包含 `model_api_version`。只有固件明确声明兼容新模型时，才允许单独更新模型；否则模型和固件必须作为同一个 release 原子更新和回滚。

## 9. 板卡存储规划

CPKHMI-RA8P1实际板载：

- 外部 SDRAM：16 MB，地址 `0x68000000～0x68FFFFFF`。
- 外部 QSPI/OSPI Flash：32 MB，地址 `0x80000000～0x81FFFFFF`。
- RA8P1内部MRAM：最大1 MB，具体可用空间由Bootloader和固件分区决定。

new10运行时SDRAM已使用约14.56 MiB，只剩约1.44 MiB。因此OTA期间不能把完整的6.54 MB模型放入SDRAM，必须边下载边写入OSPI备用槽。

建议OSPI布局：

| 区域 | 地址范围 | 大小 | 用途 |
|---|---|---:|---|
| 模型Slot A | `0x80000000～0x80BFFFFF` | 12 MB | 当前或上一模型 |
| 模型Slot B | `0x80C00000～0x817FFFFF` | 12 MB | 新模型下载槽 |
| 固件暂存区 | `0x81800000～0x819FFFFF` | 2 MB | 签名固件OTA包 |
| 图片/备用区 | `0x81A00000～0x81FEFFFF` | 约5.94 MB | 临时缓存或扩展 |
| OTA元数据 | `0x81FF0000～0x81FFFFFF` | 64 KB | 当前槽、状态、版本 |

OTA元数据至少保存两份，并带序号和CRC。更新时最后写入完成标记，避免断电导致两个槽都不可用。

## 10. 模型OTA状态机

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> CHECK_UPDATE
    CHECK_UPDATE --> DOWNLOAD: 有兼容新版本
    CHECK_UPDATE --> IDLE: 无更新
    DOWNLOAD --> VERIFY: 下载完成
    DOWNLOAD --> IDLE: 下载失败
    VERIFY --> PENDING: 哈希和签名正确
    VERIFY --> IDLE: 校验失败
    PENDING --> REBOOT
    REBOOT --> SELF_TEST
    SELF_TEST --> CONFIRMED: 测试通过
    SELF_TEST --> ROLLBACK: 测试失败
    CONFIRMED --> IDLE
    ROLLBACK --> REBOOT
```

新模型自检建议包括：

1. Manifest签名正确。
2. 模型SHA-256正确。
3. 模型头、版本、长度和子图数量正确。
4. 权重能够复制到SDRAM并通过比较。
5. NPU四个子图返回值全部为0。
6. 固定测试输入输出不是NaN/Inf。
7. objectness、类别和box输出位于合理范围。
8. 摄像头、LCD、UART8和UART9仍然正常。

只有全部通过才写入 `confirmed`。看门狗复位、HardFault或连续启动失败都应触发回滚。

## 11. 固件OTA

日常OTA不发送ELF。云端构建服务器从ELF生成带Bootloader头和数字签名的固件更新映像：

```text
blinky.elf → application.bin → MCUboot header → signature
           → blinky_update.signed.bin
```

首次需要通过J-Link烧入：

- MCUboot或等效安全Bootloader。
- 支持OTA的初始应用。
- 设备证书、云端地址和验证公钥。
- 初始模型与分区元数据。

此后固件更新由云端下发，Bootloader验证并安装。Bootloader自身应尽量保持只读，不允许普通OTA随意覆盖。

## 12. 安全要求

- 通信使用TLS，不使用明文HTTP/MQTT。
- 每个设备使用独立证书，禁止所有板卡共享同一私钥。
- 模型和固件使用SHA-256检查完整性。
- 使用ECDSA-P256或Ed25519验证发布签名。
- CRC只能发现偶发损坏，不能代替数字签名。
- Manifest包含硬件型号、最低Bootloader版本和防回滚版本号。
- 拒绝版本号低于安全计数器的发布。
- 私钥只保存在云端签名服务，不放入普通构建脚本。
- 设备丢失后可在云端吊销证书。
- OTA过程受看门狗保护，并能在任意阶段断电恢复。

## 13. 当前blinky工程需要增加的模块

建议新增：

```text
src/drv_wifi_spi.c/.h       Wi-Fi协处理器SPI驱动
src/cloud_protocol.c/.h     MQTT/HTTPS消息处理
src/capture_upload.c/.h     图片分块上传
src/release_manifest.c/.h   Manifest解析和兼容检查
src/ota_model.c/.h          模型A/B下载、校验、切换
src/ota_firmware.c/.h       固件下载和MCUboot交接
src/ota_metadata.c/.h       双副本状态记录
bootloader/                 MCUboot工程
cloud/                      云端API、训练和发布服务
```

需要修改：

- `nut_model_flash.c/.h`：由固定 `0x80000000` 改为可选择Slot A或Slot B。
- `hal_entry.c`：加入非阻塞联网、上传和OTA状态机。
- 链接配置：把SDRAM真实上限限制为16 MB。
- 构建脚本：同时生成模型BIN、签名固件BIN和Manifest。
- 模型转换脚本：输出兼容性描述、张量布局和子图数量。

考虑到此前RTOS版本曾影响LCD启动，第一阶段建议继续使用当前非阻塞主循环：每次只处理一个网络分块，不长时间阻塞摄像头、LCD和机械臂调度。Wi-Fi模块负责TLS和网络协议可显著降低RA端复杂度。

## 14. 推荐实施阶段

### 阶段一：电脑网关闭环

```text
RA8P1拍照 → 高速串口/USB → Python上传 → 云端训练
→ 自动生成模型和固件 → 人工J-Link部署
```

先验证数据、标注、训练和转换流程。

### 阶段二：Wi-Fi自动上传

- 增加SPI Wi-Fi模块。
- 实现设备认证、MQTT命令和HTTPS图片上传。
- 保持模型人工部署。

### 阶段三：模型OTA

- 实现OSPI A/B模型槽。
- 实现签名、断点续传、自检和回滚。
- 固件暂时不远程更新。

### 阶段四：固件OTA

- 加入MCUboot。
- 云端发布签名固件。
- 模型和固件成对原子更新。

### 阶段五：自主学习与灰度发布

- 自动选择疑难样本。
- 自动标注、训练和测试。
- 先向少量设备发布。
- 根据现场准确率和故障率决定是否全量发布。

## 15. 一次完整交互示例

```text
1. RA → 云：上线，当前 firmware=13、model=13
2. 云 → RA：下发采集策略
3. RA：检测到低objectness核桃样本
4. RA → 云：申请图片上传URL
5. 云 → RA：返回临时HTTPS URL
6. RA → 云：上传JPEG图片
7. RA → 云：上报图片元数据和SHA-256
8. 云：入库、自动标注、人工审核、训练
9. 云：生成release 14并完成测试和签名
10. RA → 云：查询更新
11. 云 → RA：返回release 14 Manifest
12. RA：确认硬件和model_api兼容
13. RA → 云：Range GET下载模型到OSPI Slot B
14. RA → 云：下载固件到OSPI固件暂存区
15. RA：验证SHA-256与数字签名
16. RA → 云：上报pending，准备重启
17. Bootloader：安装固件14
18. 固件14：加载Slot B模型14并执行自检
19. RA → 云：上报self_test=passed
20. RA：将固件14和模型14标记为confirmed
```

## 16. 结论

系统可以在首次J-Link初始化后完全通过云端运行。板卡向云端发送图片、检测元数据、设备状态和OTA结果；云端向板卡发送控制命令、采集策略、发布清单、模型映像和签名固件。

实现时最重要的原则是：

1. 图片走HTTPS，控制和状态走MQTT。
2. 完整模型不放SDRAM，边下载边写OSPI备用槽。
3. 模型和固件按兼容release成对管理。
4. 所有更新必须验证数字签名。
5. 新版本必须经过自检并支持自动回滚。
6. 自主学习不等于未经审核直接发布，首版应保留人工批准环节。
