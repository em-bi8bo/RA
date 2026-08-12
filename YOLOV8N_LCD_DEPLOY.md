# RA8P1 YOLOv8n OSPI + Camera + LCD deployment

## Active model contract

- Model: pretrained COCO YOLOv8n, six raw detection heads
- Input: `float32 NCHW [1,3,320,320]`, RGB, range `[0,1]`
- Camera: native `320x240`; centered in the model input with 40 gray rows above and below
- Box heads: `[1,64,40,40]`, `[1,64,20,20]`, `[1,64,10,10]`
- Class heads: `[1,80,40,40]`, `[1,80,20,20]`, `[1,80,10,10]`
- Decode: YOLOv8 DFL (`reg_max=16`), sigmoid class score, class-aware NMS
- Score threshold: `0.35`
- NMS IoU threshold: `0.45`

## Memory layout

The model is stored in OSPI0 CS0. The NPU arenas, CPU intermediate buffers, input and output tensors use SDRAM.

| NPU subgraph | OSPI address | Size |
|---|---:|---:|
| sub_0001 | `0x80001000` | 1,186,032 bytes |
| sub_0003 | `0x80123000` | 142,608 bytes |
| sub_0005 | `0x80146000` | 1,531,200 bytes |

The complete OSPI image is `model_flash/yolov8n_model_flash.bin`, size `0x002BF000`.
The inference ELF uses approximately 5.18 MB of zero-initialized SDRAM.

## First-time OSPI programming

1. Set `YOLO_OSPI_PROGRAM_MODE` in `src/yolo_model_flash.h` to `1U`.
2. Build `blinky` with the Debug configuration and start the normal `blinky Debug` launch.
3. Continue until `g_model_program_status == 2`.
4. In Debugger Console run:

   ```gdb
   restore F:/RA_final/workspacce/blinky/model_flash/yolov8n_model_flash.bin binary 0x68000000
   set var g_model_program_authorize = 0x4D4F444C
   continue
   ```

5. Wait for:

   ```text
   g_model_program_status == 9
   g_model_program_bytes_written == 2879488
   g_model_program_verify_index == 0xFFFFFFFF
   ```

6. Set `YOLO_OSPI_PROGRAM_MODE` back to `0U` and rebuild.

## Inference diagnostics

After the inference build starts, the expected values are:

```text
g_yolo_ospi_open_result == 0
g_yolo_ospi_model_valid == true
g_yolo_npu_open_result == 0
g_model_subgraph_result_1 == 0
g_model_subgraph_result_3 == 0
g_model_subgraph_result_5 == 0
g_yolo_frame_count > 0
```

`g_yolov8_status` is `2` before the first frame, `3` on a subgraph error, `5` for a valid frame with no score above the threshold, and `9` when at least one detection remains after NMS.

## Lessons from the previous failed YOLOv8n deployment

1. The YOLO-Fastest postprocessor cannot be reused. YOLOv8 has no separate objectness value in these heads and its 64 regression channels encode four 16-bin distributions.
2. The exact tensor contract matters. This conversion expects RGB NCHW float32 at 320x320, not the YOLO-Fastest RGB NHWC int8 input at 256x256.
3. Letterbox mapping must be reversed. The camera uses 40-row vertical padding, so decoded Y coordinates must subtract 40 before drawing on the 320x240 framebuffer.
4. All three NPU subgraphs must succeed. Checking only the final subgraph can hide a stale or invalid intermediate tensor.
5. SDRAM and cache maintenance are required. Large arenas cannot remain in internal SRAM, and Cortex-M85 D-cache must be cleaned before and invalidated after each NPU invocation.
6. OSPI configuration must match the flash: four-byte addresses, 64 KiB block erase, OCTACLK from PLL1Q divided by four, and the same command set used to create the image.
7. Validate the model independently before trusting LCD boxes. The retained static sample gives class 72 with a score around 0.93 on the quantized conversion, proving the model and six outputs are meaningful before camera integration.
