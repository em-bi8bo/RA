# RA8P1 坚果检测模型 v7（new5）部署说明

## 当前模型

- 原始模型：`new5.onnx`
- 输入：`float32 NCHW [1,3,224,224]`，RGB 归一化到 `[-1,1]`
- 输出：`objectness_map [1,1,56,56]`、`class_map [1,4,56,56]`、`box_map [1,4,56,56]`
- 类别顺序沿用：`CHICKPEA`、`CASHEW`、`ALMOND`、`WALNUT`
- ONNX 参数量：162,225
- 校准集：`nut_class/calibration` 中的 32 张真实彩色图片
- 转换结果：`nut_class/new5_conversion/converted/build/MCU/compilation/src`

模型已被转换成 4 个 Ethos-U55 INT8 NPU 子图。输入量化参数仍为 scale
`0.007412533741444349`、zero-point `0`，因此保留已验证过的摄像头直接 INT8 输入路径。

当前固件继续使用：

- 摄像头画面直接生成 `224×224 RGB NCHW INT8`，跳过浮点输入、CPU量化和输入 memcpy。
- OSPI 作为掉电保存介质，启动时将四个子图权重复制到外部 SDRAM，推理时 NPU 从 SDRAM 读取。
- 三次 CPU Resize 直接写入 Vela 指定的 arena 别名地址；保留已验证正确的 FPN lateral 特征复制。
- 目标置信度为 `sigmoid(objectness) × softmax(class)`；鹰嘴豆、腰果、杏仁、核桃四类分别使用独立阈值，当前均为 `0.35`。
- 支持局部峰值筛选、分类 NMS，并在一帧中最多保留 4 个目标。
- LCD 在新推理结果产生前保持上一帧检测框。
- 串口每 10 次推理输出 `PROFILE CAPTURE/CPU/NPU/MOVE/POST/FRAME`，分别统计采集子阶段、NPU/CPU 子图、后处理、阻塞式 UART、LCD 与整帧周期，用于后续 RTOS 流水线划分。

## OSPI v7 模型镜像

| 内容 | OSPI 地址 | 大小 |
|---|---:|---:|
| v7 镜像头 | `0x80000000` | 保留 `0x1000` |
| sub_0001 | `0x80001000` | 234,176 B |
| sub_0003 | `0x800B0000` | 2,672 B |
| sub_0005 | `0x800B2000` | 2,672 B |
| sub_0007 | `0x800B4000` | 8,736 B |

四个权重块合计 248,256 字节。完整镜像为
`model_flash/nut_model_flash.bin`，固定大小 `0xBA000`（761,856 字节）。v7 推理固件会拒绝旧版镜像，以避免误用旧权重。

## 交付文件

- OSPI 烧写固件：`model_flash/blinky_ospi_program_v7_new5.elf`
- 正常推理固件：`model_flash/blinky_inference_v7_new5.elf`
- OSPI 模型镜像：`model_flash/nut_model_flash.bin`
- 当前 e² studio 构建产物：`Debug/blinky.elf`，内容与上述推理固件相同

当前模式开关位于 `src/nut_model_flash.h`，交付状态为：

```c
#define NUT_CURRENT_MODE NUT_MODE_INFERENCE
```

## 烧写步骤

1. 将 `model_flash/blinky_ospi_program_v7_new5.elf` 下载到 MCU 并运行。
2. 等待 `g_model_program_status == 2`，在 e² studio 中点击 **Suspend**。
3. 在 GDB Console 执行：

```gdb
restore F:/RA_final/workspacce/blinky/model_flash/nut_model_flash.bin binary 0x68000000
set var g_model_program_authorize = 0x4D4F444C
continue
```

4. 等待 `g_model_program_status == 9`。成功时写入字节数为 761856，且 `g_model_program_verify_index == 0xFFFFFFFF`。
5. 结束调试会话，再下载 `model_flash/blinky_inference_v7_new5.elf`（或 `Debug/blinky.elf`）并运行。

正常启动时串口应包含：

```text
=== RA8P1 MobileNetV2 Nut Multi-Object Detector v7 (new5) ===
OSPI nut model ready at 0x80000000 (761856 bytes)
Model weights SDRAM cache ready: 248256 bytes
```

## 构建结果

最终推理固件已通过完整构建：`0 errors`。编译器仍报告 CMSIS-DSP 和 newlib 的既有警告，不影响 ELF 生成。
