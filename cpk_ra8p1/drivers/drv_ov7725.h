#ifndef DRV_OV7725_H
#define DRV_OV7725_H

/***********************************************************************************************************************
 * Includes
 **********************************************************************************************************************/
#include "hal_data.h"

/**********************************************************************************************************************
 * Macro definitions
 **********************************************************************************************************************/
/* 摄像头输出分辨率(QVGA, 由寄存器表配置) */
#define OV7725_WIDTH            (320)
#define OV7725_HEIGHT           (240)
#define OV7725_PIXEL_COUNT      (OV7725_WIDTH * OV7725_HEIGHT)
#define OV7725_FB_SIZE          (OV7725_PIXEL_COUNT * 2)

/* OV7725 ID */
#define OV7725_MID              (0x7FA2)
#define OV7725_PID              (0x7721)

/***********************************************************************************************************************
 * Exported global functions (to be accessed by other files)
 **********************************************************************************************************************/

/* 初始化摄像头(GPIO初始电平 + SCCB + 寄存器表). 返回0成功, 非0失败 */
uint8_t drv_ov7725_init(void);

/* 调试用: 纯软件自检, 把SCL/SDA写高/写低后读回自己, 通过串口打印PASS/FAIL.
 * 用来区分"引脚寄存器/配置问题"还是"摄像头不应答". 死循环每秒打印一次 */
void drv_ov7725_pin_test(void);

/* 采集一帧并居中显示到LCD(阻塞: 等两个VSYNC门控FIFO写, 再读出整帧刷屏) */
void drv_ov7725_capture_to_lcd(void);

/* AI预处理: 抓一帧->刷LCD + 转灰度缩放到256x256喂模型. dst需65536字节 */
void drv_ov7725_capture_to_lcd_and_gray(uint8_t *dst);

/* AI预处理(不刷屏版): 抓一帧到内部帧缓冲 + 转灰度256x256喂模型. dst需65536字节.
 * 与上面区别: 不立即刷LCD, 留出在帧缓冲上叠加检测框的机会, 之后手动调 flush_lcd. */
void drv_ov7725_capture_and_gray(uint8_t *dst);

/* 数据采集(彩色): 抓一帧 + 转 256x256 RGB888(不刷屏). dst需 256*256*3=196608 字节.
 * 供彩色数据采集使用; g_ov_fb 保留原始帧, 之后可 flush_lcd 预览取景. */
void drv_ov7725_capture_and_rgb888(uint8_t *dst);

/* 在内部帧缓冲(摄像头320x240空间)上画一个矩形框, 颜色RGB565, 线宽thick像素.
 * 坐标用模型32x32网格: 内部按 320/32, 240/32 映射回摄像头像素. */
void drv_ov7725_draw_grid_box(uint8_t gx0, uint8_t gy0, uint8_t gx1, uint8_t gy1,
                              uint16_t color, uint8_t thick);

/* 把内部帧缓冲刷到LCD(居中). 配合 capture_and_gray + draw_grid_box 使用. */
void drv_ov7725_flush_lcd(void);

/* 标定网格: 在帧缓冲(320x240)上画3竖+3横共6条等距线, 形成9个交点, 交点处加十字标记.
 * 供"像素<->机械臂坐标"标定用. line=线色, mark=交点标记色(RGB565), thick=线宽. */
void drv_ov7725_draw_calib_grid(uint16_t line, uint16_t mark, uint8_t thick);

/* 在帧缓冲上按摄像头像素坐标画矩形框(分类模式中心引导框用) */
void drv_ov7725_draw_px_box(int px0, int py0, int px1, int py1, uint16_t color, uint8_t thick);

/* 计时探针: capture_and_gray 内部三段耗时(CPU周期). 上层换算ms打印, 定位瓶颈用 */
extern volatile uint32_t g_ov_cyc_vsync;   /* 等VSYNC门控写满FIFO */
extern volatile uint32_t g_ov_cyc_read;    /* bit-bang读FIFO 153600字节 */
extern volatile uint32_t g_ov_cyc_resize;  /* 灰度+缩放到256x256 */

/* 读路径判决诊断: 抓一帧后读两遍比对, 差异=0说明读侧可靠. 调试用 */
void drv_ov7725_read_selftest(void);

/* 摄像头参数微调(从参考工程移植, 可选调用) */
void drv_ov7725_light_mode(uint8_t mode);
void drv_ov7725_color_saturation(int8_t sat);
void drv_ov7725_brightness(int8_t bright);
void drv_ov7725_contrast(int8_t contrast);
void drv_ov7725_special_effects(uint8_t eft);

#endif /* DRV_OV7725_H */
