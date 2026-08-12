# YOLO-Fastest 摄像头与 LCD 部署说明

`blinky` 当前部署的是已经在 `test1` 验证通过的官方全 INT8 模型：

- 模型：`yolo_fastest_streets_full_int8_256.tflite`
- 类别：仅 `car`
- 输入：`1x256x256x3`，RGB NHWC INT8
- 输入量化：scale=`1/255`，zero point=`-128`
- P4：`1x16x16x18` INT8
- P5：`1x8x8x18` INT8
- 置信度阈值：`0.25`
- NMS IoU 阈值：`0.45`

## LCD 效果

摄像头原始画面为 320x240 RGB565。预处理保持宽高比，把画面缩放为
256x192，并在模型输入顶部和底部各填充 32 像素。后处理会撤销这层
letterbox 映射，因此检测框与 LCD 上的原始摄像头画面对齐。

- 检测到车辆：绿色 3 像素边框，并显示 `CAR xx%`。
- 没有检测到车辆：左上角显示 `CAR 0`。

## 调试变量

- `g_yolo_npu_open_result`
- `g_yolo_subgraph_result`：`0` 表示 NPU 子图成功
- `g_yolo_frame_count`
- `g_yolo_detection_count`
- `g_yolo_best_score`
- `g_yolo_best_box`
- `g_yolo_capture_cycles`
- `g_yolo_inference_cycles`
- `g_yolo_postprocess_cycles`
- `g_yolo_lcd_cycles`

UART 每 10 帧打印一次检测数量、最高分以及各阶段耗时。烧录文件位于
`Debug/blinky.elf` 和 `Debug/blinky.srec`。
