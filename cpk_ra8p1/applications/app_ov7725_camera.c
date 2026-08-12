/***********************************************************************************************************************
 * Includes
 **********************************************************************************************************************/
#include "app.h"
#include "drv_uart.h"
#include "drv_spi_display.h"
#include "drv_ov7725.h"
#include <stdio.h>

/***********************************************************************************************************************
 * Functions
 **********************************************************************************************************************/
void app_ov7725_camera(void)
{
    fsp_err_t err;

    /* 初始化LCD (UART已在hal_entry里init) */
    err = drv_spi_display_init();
    if (FSP_SUCCESS != err)
    {
        printf("%s %d\r\n", __FUNCTION__, __LINE__);
        __BKPT();
    }

    /* ====== 临时调试: 引脚自检, 看完串口PASS/FAIL后再删掉这一行 ====== */
    /* drv_ov7725_pin_test(); */  /* 自检已完成(引脚通/摄像头在跑), 关闭以进入init */

    /* 初始化摄像头, 失败则黑屏(背光)重试 */
    while (0 != drv_ov7725_init())
    {
        printf("OV7725 init retry...\r\n");
        R_BSP_SoftwareDelay(200, BSP_DELAY_UNITS_MILLISECONDS);
    }

    /* 自动白平衡等默认参数 */
    drv_ov7725_light_mode(0);
    drv_ov7725_color_saturation(0);
    drv_ov7725_brightness(0);
    drv_ov7725_contrast(0);
    drv_ov7725_special_effects(0);

    /* 主循环: 不停采集一帧并居中刷到屏幕 */
    while (1)
    {
        drv_ov7725_capture_to_lcd();
    }
}
