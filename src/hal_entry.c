#include "hal_data.h"
#include "app.h"
#include "drv_uart.h"
#include "drv_ov7725.h"
#include "drv_spi_display.h"
#include <stdio.h>
#include <string.h>

#include "model.h"
#include "model_io_data.h"
#include "drv_spi_esp.h"
#include "external_memory.h"
#include "ota_metadata.h"
#include "ota_boot_handoff.h"

extern void app_spi_esp_test(void);

/* ===== SPI-ESP联调开关 =====
 * 置1: 上电只跑 RA8P1<-SPI-ESP32-S3 拉取测试, 不进摄像头/NPU流程.
 * 调通后置0恢复正常. */
#define SPI_ESP_TEST_ONLY   (1)
#define XGZP6847_TEST_ONLY  (0)
#define EXTERNAL_MEMORY_TEST_ONLY (0)

/* ===== 单一分类模式 =====
 * 模型: 64x64x1 灰度 -> 5类. 板上把摄像头中心ROI裁出缩到64x64送模型, argmax取类.
 * 使用: 屏幕中央引导框内摆1个元件填满, 串口打印类名, 引导框按类着色. */
#define CLS_IN        (64)          /* 分类模型输入边长 */
#define CLS_NUM       (5)           /* 类别数 */
#define ROI_PX        (160)         /* 在256x256灰度里取的中心ROI边长 */

/* 5类名 (顺序与训练classes.txt一致) */
static const char *g_cls_names[CLS_NUM] =
{
    "Plug resistor",           /* 0 直插电阻 */
    "TH alu elec cap",         /* 1 直插铝电解电容 */
    "transistor",              /* 2 直插三极管 */
    "Ceramic capacitor",       /* 3 陶瓷电容 */
    "Pin header",              /* 4 排针 */
};
/* 引导框按预测类着色 (RGB565) */
static const uint16_t g_cls_color[CLS_NUM] =
{
    0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F,   /* 红 绿 蓝 黄 品红 */
};

/* ===== 临时诊断开关 =====
 * 换了新摄像头后读 MID=0xFFFF(从机不应答). 置1时上电只跑引脚+VSYNC自检,
 * 串口每秒打印: SCL/SDA能否翻转 + VSYNC是否跳变(判断传感器有没有时钟/在运转).
 * 诊断完置回0恢复正常流程. */
#define OV_PIN_TEST_ONLY  (0)

/* ===== 数据采集模式 =====
 * 置1: 上电后进入采集循环, 实时预览取景, 每隔若干帧抓一张256x256彩色(RGB888)
 * 经UART回传PC(配 capture_from_board.py 存彩色PNG). 采数据完置回0恢复推理. */
#define OV_CAPTURE_MODE   (0)

/* ===== 标定模式 =====
 * 置1: 上电后实时预览 + 叠加3竖3横标定网格(9交点), 用于"像素<->机械臂坐标"标定.
 * 屏上对齐纸上标记, 读9个交点像素坐标(串口会打印一次交点坐标表). 标定完置回0. */
#define OV_CALIB_MODE     (1)

#if (1 == BSP_MULTICORE_PROJECT) && BSP_TZ_SECURE_BUILD
bsp_ipc_semaphore_handle_t g_core_start_semaphore =
{
    .semaphore_num = 0
};
#endif

/* ===== 帧率计时探针 (DWT周期计数器) =====
 * 置1时每帧串口打印各阶段ms, 定位瓶颈. 调优完成后置0去掉打印开销. */
#define OV_FRAME_TIMING  (1)

/* 使能DWT周期计数器(M85核内, 无需外设) */
static void dwt_cyc_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}
#define DWT_NOW()   (DWT->CYCCNT)
/* 周期数 -> 微秒 (SystemCoreClock 为核心频率) */
static inline uint32_t cyc_to_us(uint32_t cyc)
{
    return (uint32_t)((uint64_t)cyc / (SystemCoreClock / 1000000U));
}

/* D-cache 失效: NPU 写完输出后, CPU 缓存可能是旧的, 读前必须失效该区间 */
static void invalidate_dcache_range(void *addr, size_t len)
{
    const uintptr_t line = 32U;     /* Cortex-M85 cache line = 32 bytes */
    uintptr_t start = (uintptr_t)addr & ~(line - 1U);
    uintptr_t end   = ((uintptr_t)addr + len + (line - 1U)) & ~(line - 1U);
    SCB_InvalidateDCache_by_Addr((void *)start, (int32_t)(end - start));
}

/* 采集缓冲: 摄像头一帧256x256灰度 (分类时从中裁中心ROI) */
static uint8_t g_gray256[256 * 256];

/* argmax: 返回最大下标, 顺带回传最大值 */
static int argmax5(const uint8_t *o, uint8_t *pmax)
{
    int best = 0; uint8_t mx = o[0];
    for (int i = 1; i < CLS_NUM; i++) { if (o[i] > mx) { mx = o[i]; best = i; } }
    if (pmax) *pmax = mx;
    return best;
}

/* 用 RUHMI 内置测试图跑一次推理, 验证 NPU 分类链路在板上跑通 */
static void model_selftest(void)
{
    memcpy(GetModelInputPtr_serving_default_keras_tensor_105_0(),
           model_serving_default_keras_tensor_105_0,
           model_serving_default_keras_tensor_105_0_SIZE);

    printf("Running model on built-in test image ...\r\n");
    RunModel(false);

    uint8_t *out = GetModelOutputPtr_StatefulPartitionedCall_1_0_70018();
    invalidate_dcache_range(out, model_StatefulPartitionedCall_1_0_COUNT);

    uint8_t mx; int c = argmax5(out, &mx);
    printf("selftest argmax=%d(%s) score=%u  [内置图无意义, 仅证明链路通]\r\n",
           c, g_cls_names[c], (unsigned)mx);
}

/* 分类一帧: 抓256灰度 -> 裁中心ROI缩到64x64喂模型 -> argmax -> 画引导框+串口打印 */
static void classify_once(void)
{
    /* 中心ROI在256灰度里的范围 [g0, g0+ROI_PX) */
    const int g0 = (256 - ROI_PX) / 2;

    /* 抓帧(不刷屏), 得到256x256灰度 + 预览帧(g_ov_fb内部) */
    drv_ov7725_capture_and_gray(g_gray256);

    /* 裁中心ROI并最近邻缩到64x64, 写进模型输入 */
    uint8_t *in = GetModelInputPtr_serving_default_keras_tensor_105_0();
    for (int oy = 0; oy < CLS_IN; oy++)
    {
        int sy = g0 + oy * ROI_PX / CLS_IN;
        const uint8_t *row = &g_gray256[sy * 256];
        for (int ox = 0; ox < CLS_IN; ox++)
        {
            int sx = g0 + ox * ROI_PX / CLS_IN;
            in[oy * CLS_IN + ox] = row[sx];
        }
    }

    RunModel(false);
    uint8_t *out = GetModelOutputPtr_StatefulPartitionedCall_1_0_70018();
    invalidate_dcache_range(out, model_StatefulPartitionedCall_1_0_COUNT);

    uint8_t mx; int cls = argmax5(out, &mx);
    unsigned pct = (unsigned)mx * 100u / 255u;   /* 概率近似百分比 */

    /* 预览: 在摄像头像素坐标画中心引导框, 颜色=预测类 */
    int cx0 = g0 * OV7725_WIDTH  / 256;
    int cx1 = (g0 + ROI_PX - 1) * OV7725_WIDTH  / 256;
    int cy0 = g0 * OV7725_HEIGHT / 256;
    int cy1 = (g0 + ROI_PX - 1) * OV7725_HEIGHT / 256;
    drv_ov7725_draw_px_box(cx0, cy0, cx1, cy1, g_cls_color[cls], 3);
    drv_ov7725_flush_lcd();

    printf("[分类] %d = %-18s  置信 %u%%\r\n", cls, g_cls_names[cls], pct);
}

#if (OV_CAPTURE_MODE != 0)
/* 采集缓冲: 256x256 RGB888 彩色 (256*256*3 = 196608 字节) */
static uint8_t g_cap_rgb[256 * 256 * 3];

/* 数据采集循环(彩色, 命令触发): 持续预览取景, 收到串口命令 'c'/'C' 才抓一张回传.
 * 死循环不返回. 其他字节(回车换行等)忽略, 避免一次命令误触发多张.
 * 协议: 打印"IMG256RGBBEGIN\r\n" 后紧跟 196608 原始RGB888字节(R,G,B顺序,逐像素),
 * 再打印"IMG256RGBEND n". PC端发一个 'c' 收一张, 存成彩色PNG. */
static void camera_capture_dump_loop(void)
{
    uint32_t saved = 0;

    printf("\r\n[CAPTURE MODE-RGB] 实时预览中. 摆好元件, 发送 'c' 采集一张彩色图.\r\n");
    while (1)
    {
        /* 持续预览: 不断刷新画面, 方便取景/摆放 */
        drv_ov7725_capture_and_rgb888(g_cap_rgb);
        drv_ov7725_flush_lcd();

        /* 查串口命令: 只认 'c'/'C' 触发一次采集, 其余字节丢弃 */
        int cmd = drv_uart_getchar();
        if (cmd == 'c' || cmd == 'C')
        {
            /* 抓定帧: 命令到达时的当前取景即所存 */
            drv_ov7725_capture_and_rgb888(g_cap_rgb);
            drv_ov7725_flush_lcd();

            /* 回传: 头 + 196608原始RGB888 + 尾(带计数). 头尾用printf, 图用二进制直发 */
            printf("\r\nIMG256RGBBEGIN\r\n");
            drv_uart_send(g_cap_rgb, sizeof(g_cap_rgb));
            printf("\r\nIMG256RGBEND %lu\r\n", (unsigned long)(++saved));
        }
    }
}
#endif

#if (OV_CALIB_MODE != 0)
/* 标定循环: 实时预览 + 叠加标定网格(3竖3横9交点). 死循环不返回.
 * 网格交点在摄像头320x240像素下为 x=80/160/240, y=60/120/180.
 * 用途: 把屏上网格对准纸面标记, 记下每个交点对应的机械臂(X,Y), 解像素->坐标映射. */
static void camera_calib_grid_loop(void)
{
    static const int vx[3] = { 80, 160, 240 };
    static const int hy[3] = { 60, 120, 180 };

    printf("\r\n[CALIB MODE] 屏幕实时预览已叠加标定网格(3竖3横, 9交点).\r\n");
    printf("9个交点的摄像头像素坐标(320x240, u=列 v=行):\r\n");
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++)
            printf("  点[%d,%d]  u=%d  v=%d\r\n", j, i, vx[i], hy[j]);
    printf("把网格交点对准纸面标记, 手柄jog机械臂中心逐点对齐, 记下每点(X,Y).\r\n");

    while (1)
    {
        drv_ov7725_capture_and_gray(g_gray256);          /* 抓一帧到内部帧缓冲(不刷屏) */
        drv_ov7725_draw_calib_grid(0x07E0, 0xF800, 2);   /* 网格绿, 交点标记红 */
        drv_ov7725_flush_lcd();                          /* 叠加后刷屏 */
    }
}
#endif

void hal_entry(void)
{
    /* 串口初始化(printf 重定向到 UART) */
    drv_uart_init();
    printf("\r\n=== RA8P1 component classifier (5-class) ===\r\n");

    external_memory_startup_self_test();

    ota_metadata_record_t ota_record;
    if (0 == ota_metadata_load(&ota_record))
    {
        printf("[OTA] pending image: type=%lu version=%lu addr=0x%08lX size=%lu crc=%08lX\r\n",
               (unsigned long) ota_record.image_type,
               (unsigned long) ota_record.image_version,
               (unsigned long) ota_record.image_address,
               (unsigned long) ota_record.image_size,
               (unsigned long) ota_record.image_crc32);
        (void) ota_boot_handoff_check(&ota_record);
    }
    else
    {
        printf("[OTA] no valid pending metadata\r\n");
    }

#if (EXTERNAL_MEMORY_TEST_ONLY != 0)
    printf("\r\n[EXTERNAL MEMORY TEST MODE] Self-test complete.\r\n");
    while (1)
    {
        R_BSP_SoftwareDelay(1000, BSP_DELAY_UNITS_MILLISECONDS);
    }
#endif

#if (XGZP6847_TEST_ONLY != 0)
    printf("\r\n[XGZP6847D TEST MODE] Reading pressure and temperature...\r\n");
    app_xgzp6847_test();
#endif

#if (SPI_ESP_TEST_ONLY != 0)
    /* SPI-ESP联调: 只跑拉取测试, 不初始化NPU/摄像头/LCD, 不进死循环外的任何流程 */
    printf("\r\n[SPI-ESP TEST MODE] 只跑SPI从ESP32-S3拉取测试...\r\n");
    app_spi_esp_test();   /* 内部死循环, 不返回 */
#endif

    dwt_cyc_init();   /* 使能周期计数器, 供帧率计时探针 */

#if (OV_PIN_TEST_ONLY != 0)
    /* 临时诊断: 死循环打印 SCL/SDA 翻转 + VSYNC 活跳, 不往下走 */
    printf("\r\n[PIN TEST MODE] 诊断新摄像头 SCCB/VSYNC, 每秒一次...\r\n");
    drv_ov7725_pin_test();   /* 内部死循环, 不返回 */
#endif

    /* NPU 初始化 */
    fsp_err_t status = RM_ETHOSU_Open(&g_rm_ethosu0_ctrl, &g_rm_ethosu0_cfg);
    if (FSP_SUCCESS != status)
    {
        printf("Failed to start NPU (err=%d)\r\n", status);
        while (1) { ; }
    }
    printf("NPU started.\r\n");

    /* 内置测试图自测(链路验证, 输入是随机噪声故计数无意义, 仅证明能跑) */
    model_selftest();

    /* 初始化 LCD + 摄像头 */
    if (FSP_SUCCESS != drv_spi_display_init())
    {
        printf("LCD init failed\r\n");
    }
    while (0 != drv_ov7725_init())
    {
        printf("OV7725 init retry...\r\n");
    }
    drv_ov7725_light_mode(0);
    drv_ov7725_color_saturation(0);
    drv_ov7725_brightness(0);
    drv_ov7725_contrast(0);
    drv_ov7725_special_effects(0);
    printf("Camera ready. Start real-time detection.\r\n");

#if (OV_CALIB_MODE != 0)
    /* 标定模式: 实时预览+叠加标定网格, 不做推理 */
    camera_calib_grid_loop();
#endif

#if (OV_CAPTURE_MODE != 0)
    /* 数据采集模式: 进采集循环, 不做推理 */
    camera_capture_dump_loop();
#endif

    /* 分类循环: 抓帧->裁中心ROI->64x64->NPU分类->引导框+串口类名 */
    printf("[CLASSIFY] 把单个元件摆进屏幕中央的框里填满.\r\n");
    while (1)
    {
        classify_once();
    }

#if (0 == _RA_CORE) && (1 == BSP_MULTICORE_PROJECT) && !BSP_TZ_NONSECURE_BUILD
#if BSP_TZ_SECURE_BUILD
    R_BSP_IpcSemaphoreTake(&g_core_start_semaphore);
#endif
    R_BSP_SecondaryCoreStart();
#if BSP_TZ_SECURE_BUILD
    while(FSP_ERR_IN_USE == R_BSP_IpcSemaphoreTake(&g_core_start_semaphore))
    {
        ;
    }
#endif
#endif

#if (1 == _RA_CORE) && (1 == BSP_MULTICORE_PROJECT) && BSP_TZ_SECURE_BUILD
    R_BSP_IpcSemaphoreGive(&g_core_start_semaphore);
#endif

#if BSP_TZ_SECURE_BUILD
    R_BSP_NonSecureEnter();
#endif
}

#if BSP_TZ_SECURE_BUILD

FSP_CPP_HEADER
BSP_CMSE_NONSECURE_ENTRY void template_nonsecure_callable ();

BSP_CMSE_NONSECURE_ENTRY void template_nonsecure_callable ()
{

}
FSP_CPP_FOOTER

#endif
