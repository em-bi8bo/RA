/***********************************************************************************************************************
 * Includes
 **********************************************************************************************************************/
#include "drv_uart.h"
#include <stdio.h>

/**********************************************************************************************************************
 * Macro definitions
 **********************************************************************************************************************/

/**********************************************************************************************************************
 * Typedef definitions
 **********************************************************************************************************************/

/***********************************************************************************************************************
 * Private function prototypes
 **********************************************************************************************************************/
static void uart9_wait_for_tx(void);

/* printf重定向桩函数(newlib) */
int _write(int fd, char *pBuffer, int size);

/***********************************************************************************************************************
 * Private global variables
 **********************************************************************************************************************/
/* Transfer event completion flag */
static volatile uart_event_t g_uart_event_flag;

/* 接收环形缓冲: 无挂起Read时每来一字节触发RX_CHAR, 在回调里入队.
 * 供"发命令才采集"用, 命令量小, 32字节足够. */
#define RX_BUF_SZ 32
static volatile uint8_t  g_rx_buf[RX_BUF_SZ];
static volatile uint32_t g_rx_head = 0;   /* 写指针(回调) */
static volatile uint32_t g_rx_tail = 0;   /* 读指针(getchar) */

/***********************************************************************************************************************
 * Functions
 **********************************************************************************************************************/

fsp_err_t drv_uart_init(void)
{
    fsp_err_t err;

    /* 打开UART驱动 */
    err = g_uart9.p_api->open(g_uart9.p_ctrl, g_uart9.p_cfg);
    if (FSP_SUCCESS != err)
    {
        printf ("%s %d\r\n", __FUNCTION__, __LINE__);
        return err;
    }

    /* 运行时注册回调(生成的配置中p_callback为NULL) */
    err = g_uart9.p_api->callbackSet(g_uart9.p_ctrl, uart9_callback, NULL, NULL);
    if (FSP_SUCCESS != err)
    {
        printf ("%s %d\r\n", __FUNCTION__, __LINE__);
        return err;
    }

    return err;
}

fsp_err_t drv_uart_send(uint8_t * data, uint32_t len)
{
    fsp_err_t err;

    err = g_uart9.p_api->write(g_uart9.p_ctrl, data, len);
    if (FSP_SUCCESS != err)
    {
        printf ("%s %d\r\n", __FUNCTION__, __LINE__);
        return err;
    }

    /* 等待发送完成 */
    uart9_wait_for_tx();

    return err;
}

void uart9_callback(uart_callback_args_t *p_args)
{
    /* 仅在TX_COMPLETE时更新发送标志, 避免RX事件覆盖导致发送等待漏判 */
    if (UART_EVENT_TX_COMPLETE == p_args->event)
    {
        g_uart_event_flag = p_args->event;
    }

    /* 收到字符入环形缓冲(供"发命令才采集") */
    if (UART_EVENT_RX_CHAR == p_args->event)
    {
        uint32_t nh = (g_rx_head + 1) % RX_BUF_SZ;
        if (nh != g_rx_tail)              /* 未满才写, 满则丢弃最新 */
        {
            g_rx_buf[g_rx_head] = (uint8_t)p_args->data;
            g_rx_head = nh;
        }
    }
}

/* 非阻塞取一个已收字节: 有则返回0~255, 无则返回-1. */
int drv_uart_getchar(void)
{
    if (g_rx_tail == g_rx_head)
    {
        return -1;
    }
    uint8_t c = g_rx_buf[g_rx_tail];
    g_rx_tail = (g_rx_tail + 1) % RX_BUF_SZ;
    return (int)c;
}

/* printf重定向: newlib的printf最终会调用_write输出字符 */
int _write(int fd, char *pBuffer, int size)
{
    (void)fd;
    drv_uart_send((uint8_t *)pBuffer, (uint32_t)size);
    return size;
}

/***********************************************************************************************************************
 * Private Functions
 **********************************************************************************************************************/
static void uart9_wait_for_tx(void)
{
    while (UART_EVENT_TX_COMPLETE != g_uart_event_flag)
    {
        ;
    }
    g_uart_event_flag = (uart_event_t)0;
}


