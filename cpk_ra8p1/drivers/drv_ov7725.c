/***********************************************************************************************************************
 * Includes
 **********************************************************************************************************************/
#include "drv_ov7725.h"
#include "drv_spi_display.h"
#include <stdio.h>

/**********************************************************************************************************************
 * 引脚映射 (直接操作端口寄存器以保证采集速度)
 *
 *   DO0~DO7  : P0_00~P0_07  (输入)   一次 R_PORT0->PIDR & 0xFF 读一字节
 *   SCCB_SCL : P7_06        (输出)
 *   SCCB_SDA : P7_07        (双向, 运行时切方向)
 *   RCK      : P11_00       (输出)   FIFO读时钟
 *   WRST     : P11_02       (输出)   FIFO写指针复位(低有效)
 *   WREN     : P11_03       (输出)   FIFO写使能(高有效)
 *   RRST     : P11_04       (输出)   FIFO读指针复位(低有效)
 *   CS/OE    : P11_05       (输出)   FIFO输出使能(低有效)
 *   VSYNC    : P11_06       (输入)   帧同步(轮询)
 **********************************************************************************************************************/
#define DATA_PORT               R_PORT0
#define CTRL_PORT               R_PORT11
#define SCCB_PORT               R_PORT7

/* PORT11 控制位 */
#define RCK_BIT                 (0)
#define WRST_BIT                (2)
#define WREN_BIT                (3)
#define RRST_BIT                (4)
#define CS_BIT                  (5)
#define VSYNC_BIT               (6)

/* PORT7 SCCB位.
 * 引脚自检已确认P7_06/P7_07正常翻转, 若摄像头仍不应答, 最常见是SCL/SDA接反.
 * 把 OV_SCCB_SWAP 设为1可在软件层交换两线, 无需动杜邦线即可验证是否接反. */
#define OV_SCCB_SWAP            (0)
#if (OV_SCCB_SWAP == 0)
#define SCL_BIT                 (6)   /* P7_06 */
#define SDA_BIT                 (7)   /* P7_07 */
#else
#define SCL_BIT                 (7)   /* 交换: SCL走P7_07 */
#define SDA_BIT                 (6)   /* 交换: SDA走P7_06 */
#endif

/* 原子置位/清零: PCNTR3 低16位=POSR(置高), 高16位=PORR(置低) */
#define PIN_SET(port, bit)      ((port)->PCNTR3 = (1U << (bit)))
#define PIN_CLR(port, bit)      ((port)->PCNTR3 = (1U << ((bit) + 16)))

/* FIFO控制脚 */
#define RCK_SET()               PIN_SET(CTRL_PORT, RCK_BIT)
#define RCK_CLR()               PIN_CLR(CTRL_PORT, RCK_BIT)
#define WRST_SET()              PIN_SET(CTRL_PORT, WRST_BIT)
#define WRST_CLR()              PIN_CLR(CTRL_PORT, WRST_BIT)
#define WREN_SET()              PIN_SET(CTRL_PORT, WREN_BIT)
#define WREN_CLR()              PIN_CLR(CTRL_PORT, WREN_BIT)
#define RRST_SET()              PIN_SET(CTRL_PORT, RRST_BIT)
#define RRST_CLR()              PIN_CLR(CTRL_PORT, RRST_BIT)
#define CS_SET()                PIN_SET(CTRL_PORT, CS_BIT)
#define CS_CLR()                PIN_CLR(CTRL_PORT, CS_BIT)

#define VSYNC_READ()            (CTRL_PORT->PIDR & (1U << VSYNC_BIT))
#define READ_DATA_BYTE()        ((uint8_t)(DATA_PORT->PIDR & 0xFFU))

/* RCK延时分两档:
 * - RST: 复位读指针/写门控脉冲用, 次数少不影响速度, 给足保证AL422稳定识别;
 * - RD : 读循环每字节都用, 是帧率瓶颈, 在保证不出错前提下尽量小.
 * 调帧率就只调 RCK_RD_CNT: 越小越快, 太小会重现错乱带, 找临界点. */
#define RCK_RST_CNT             (30)
#define RCK_RD_CNT              (4)   /* 1会重现错乱带, 4实测稳定 */
static inline void rck_rst_dly(void)
{
    volatile uint32_t c = RCK_RST_CNT;
    while (c--) { __NOP(); }
}
static inline void rck_rd_dly(void)
{
    volatile uint32_t c = RCK_RD_CNT;
    while (c--) { __NOP(); }
}
#define RCK_DLY()               rck_rst_dly()   /* 复位/门控用大延时 */
#define RCK_RD()                rck_rd_dly()    /* 读循环用小延时 */

/* SCCB线. SCL正常推挽即可; SDA走开漏模拟(符合SCCB电气, 长线更稳, 不和外部上拉打架) */
#define SCL_SET()               PIN_SET(SCCB_PORT, SCL_BIT)
#define SCL_CLR()               PIN_CLR(SCCB_PORT, SCL_BIT)
#define SDA_READ()              (SCCB_PORT->PIDR & (1U << SDA_BIT))
#if (OV_SCCB_SWAP == 0)
#define SDA_PIN                 BSP_IO_PORT_07_PIN_07
#else
#define SDA_PIN                 BSP_IO_PORT_07_PIN_06
#endif
/* 开漏模拟: 发1=释放(切输入, 外部上拉拉高); 发0=输出低. 读时本就是输入态, 不用再切.
 * 切方向必须用R_IOPORT_PinCfg, 裸改PDR在RA8上不保证使能输入缓冲器. */
/* 释放SDA=发1: 切输入并开内部上拉把线拉高.
 * 新摄像头模块无板载SDA上拉(旧模块有), 释放后悬空读回0导致MID全乱,
 * 故这里必须开内部上拉. 内部上拉偏弱(~几十kΩ), 长杜邦线若仍FAIL,
 * 终极解是外接4.7k上拉到3V3. */
#define SDA_REL()               R_IOPORT_PinCfg(&g_ioport_ctrl, SDA_PIN, \
                                    (uint32_t)(IOPORT_CFG_PORT_DIRECTION_INPUT | IOPORT_CFG_PULLUP_ENABLE))
#define SDA_LOW()               R_IOPORT_PinCfg(&g_ioport_ctrl, SDA_PIN, \
                                    (uint32_t)(IOPORT_CFG_PORT_DIRECTION_OUTPUT))
/* 兼容旧调用名 */
#define SDA_SET()               SDA_REL()
#define SDA_CLR()               SDA_LOW()
#define SDA_DIR_OUT()           ((void)0)
#define SDA_DIR_IN()            SDA_REL()

/* SCCB从机地址(写地址), 读地址为 |0x01 */
#define SCCB_ID                 (0x42)

/* SCCB位延时(微秒). 一次性配置不在乎速度, 杜邦线+模块上拉上升沿慢, 取偏大值 */
#define SCCB_DELAY()            R_BSP_SoftwareDelay(10, BSP_DELAY_UNITS_MICROSECONDS)
/* 采样前的额外建立延时: SCL拉高后等上升沿+从机驱动稳定再读 */
#define SCCB_SETTLE()           R_BSP_SoftwareDelay(8, BSP_DELAY_UNITS_MICROSECONDS)

/**********************************************************************************************************************
 * OV7725寄存器宏 (移植自参考工程 ov7725config.h, 仅保留用到的)
 **********************************************************************************************************************/
#define REG_COM7                (0x12)
#define REG_HSTART              (0x17)
#define REG_HSIZE               (0x18)
#define REG_VSTRT               (0x19)
#define REG_VSIZE               (0x1A)
#define REG_HREF                (0x32)
#define REG_HOutSize            (0x29)
#define REG_VOutSize            (0x2C)
#define REG_USAT                (0xA7)
#define REG_VSAT                (0xA8)
#define REG_BRIGHT              (0x9B)
#define REG_SIGN                (0xAB)
#define REG_CNST                (0x9C)
#define REG_SDE                 (0xA6)
#define REG_UFix                (0x60)
#define REG_VFix                (0x61)

/***********************************************************************************************************************
 * Private global variables
 **********************************************************************************************************************/
/* 整帧framebuffer (320x240x2 = 150KB), 放静态区 */
static uint8_t g_ov_fb[OV7725_FB_SIZE];

/* ===== 计时探针: capture_and_gray 三段耗时(周期数), 供上层换算ms打印 =====
 * vsync=等门控写满FIFO, read=bit-bang读153600字节, resize=灰度+缩放256x256 */
volatile uint32_t g_ov_cyc_vsync  = 0;
volatile uint32_t g_ov_cyc_read   = 0;
volatile uint32_t g_ov_cyc_resize = 0;
#define OV_DWT_NOW()   (DWT->CYCCNT)

/* 画框用网格数: 与模型输出网格(FOMO_GRID=32)一致. 本地定义避免驱动依赖应用头 */
#define FOMO_DRAW_GRID 32

/* OV7725初始化寄存器表 (寄存器地址, 值), 直接移植自参考工程 */
static const uint8_t ov7725_init_reg_tbl[][2] =
{
    /* 输出格式与窗口 */
    {0x11, 0x00}, /* CLKRC  时钟不分频 */
    {0x12, 0x46}, /* COM7   QVGA + RGB565 */
    {0x17, 0x3f}, /* HSTART */
    {0x18, 0x50}, /* HSIZE  */
    {0x19, 0x03}, /* VSTRT  */
    {0x1a, 0x78}, /* VSIZE  */
    {0x32, 0x00}, /* HREF   */
    {0x29, 0x50}, /* HOutSize */
    {0x2c, 0x78}, /* VOutSize */

    /* DSP control */
    {0x42, 0x7f}, /* TGT_B */
    {0x4d, 0x09}, /* FixGain */
    {0x63, 0xe0}, /* AWB_Ctrl0 */
    {0x64, 0xff}, /* DSP_Ctrl1 */
    {0x65, 0x00}, /* DSP_Ctrl2 */
    {0x66, 0x00}, /* DSP_Ctrl3 */
    {0x67, 0x00}, /* DSP_Ctrl4 */

    /* AGC AEC AWB */
    {0x13, 0xf0}, /* COM8 */
    {0x0d, 0x81}, /* COM4 PLL/AEC */
    {0x0f, 0xc5}, /* COM6 */
    {0x14, 0x11}, /* COM9 */
    {0x22, 0x7f}, /* BDBase */
    {0x23, 0x03}, /* BDMStep */
    {0x24, 0x40}, /* AEW */
    {0x25, 0x30}, /* AEB */
    {0x26, 0xa1}, /* VPT */
    {0x2b, 0x9e}, /* EXHCL */
    {0x6b, 0xaa}, /* AWBCtrl3 */
    {0x13, 0xff}, /* COM8 */

    /* matrix sharpness brightness contrast */
    {0x90, 0x08}, /* EDGE1 */
    {0x91, 0x01}, /* DNSOff */
    {0x92, 0x03}, /* EDGE2 */
    {0x93, 0x00}, /* EDGE3 */
    {0x94, 0xb0}, /* MTX1 */
    {0x95, 0x9d}, /* MTX2 */
    {0x96, 0x13}, /* MTX3 */
    {0x97, 0x16}, /* MTX4 */
    {0x98, 0x7b}, /* MTX5 */
    {0x99, 0x91}, /* MTX6 */
    {0x9a, 0x1e}, /* MTX_Ctrl */
    {0x9b, 0x08}, /* BRIGHT */
    {0x9c, 0x20}, /* CNST */
    {0x9e, 0x81}, /* UVADJ0 */
    {0xa6, 0x06}, /* SDE */
    {0xa7, 0x65}, /* USAT */
    {0xa8, 0x65}, /* VSAT */
    {0xa9, 0x80}, /* HUECOS */
    {0xaa, 0x80}, /* HUESIN */

    /* GAMMA */
    {0x7e, 0x0c}, {0x7f, 0x16}, {0x80, 0x2a}, {0x81, 0x4e},
    {0x82, 0x61}, {0x83, 0x6f}, {0x84, 0x7b}, {0x85, 0x86},
    {0x86, 0x8e}, {0x87, 0x97}, {0x88, 0xa4}, {0x89, 0xaf},
    {0x8a, 0xc5}, {0x8b, 0xd7}, {0x8c, 0xe8}, {0x8d, 0x20}, /* SLOP */

    {0x0c, 0x10}, /* COM3 水平镜像 */
    {0x0e, 0xf5}, /* COM5 夜视自动帧率 */
};

/***********************************************************************************************************************
 * Private function prototypes
 **********************************************************************************************************************/
static void    sccb_start(void);
static void    sccb_stop(void);
static void    sccb_no_ack(void);
static uint8_t sccb_wr_byte(uint8_t dat);
static uint8_t sccb_rd_byte(void);
static uint8_t sccb_wr_reg(uint8_t reg, uint8_t data);
static uint8_t sccb_rd_reg(uint8_t reg);
static void    ov_gpio_idle(void);
static void    wait_vsync_rising(void);

/***********************************************************************************************************************
 * SCCB (软件模拟I2C, 移植自参考工程 sccb.c)
 **********************************************************************************************************************/
static void sccb_start(void)
{
    SDA_DIR_OUT();
    SDA_SET();
    SCL_SET();
    SCCB_DELAY();
    SDA_CLR();
    SCCB_DELAY();
    SCL_CLR();
}

static void sccb_stop(void)
{
    SDA_DIR_OUT();
    SDA_CLR();
    SCCB_DELAY();
    SCL_SET();
    SCCB_DELAY();
    SDA_SET();
    SCCB_DELAY();
}

static void sccb_no_ack(void)
{
    SCCB_DELAY();
    SDA_DIR_OUT();
    SDA_SET();
    SCL_SET();
    SCCB_DELAY();
    SCL_CLR();
    SCCB_DELAY();
    SDA_CLR();
    SCCB_DELAY();
}

/* 写一字节. SCCB第9位是"Don't Care", 从机不保证拉低, 故不以ACK判成败,
 * 仅走完第9个时钟周期, 验证完全交给读回MID/PID. 恒返回0. */
static uint8_t sccb_wr_byte(uint8_t dat)
{
    uint8_t j;

    SDA_DIR_OUT();
    for (j = 0; j < 8; j++)
    {
        if (dat & 0x80) { SDA_SET(); } else { SDA_CLR(); }
        dat <<= 1;
        SCCB_DELAY();
        SCL_SET();
        SCCB_DELAY();
        SCL_CLR();
    }
    /* 第9位(Don't Care): 释放SDA走一个时钟, 不判ACK */
    SDA_DIR_IN();
    SCCB_DELAY();
    SCL_SET();
    SCCB_DELAY();
    SCL_CLR();
    SDA_DIR_OUT();
    return 0;
}

/* 读一字节 */
static uint8_t sccb_rd_byte(void)
{
    uint8_t temp = 0, j;

    SDA_DIR_IN();
    for (j = 8; j > 0; j--)
    {
        SCCB_DELAY();
        SCL_SET();
        SCCB_SETTLE();          /* 等数据位稳定再采样 */
        temp <<= 1;
        if (SDA_READ()) { temp++; }
        SCCB_DELAY();
        SCL_CLR();
    }
    SDA_DIR_OUT();
    return temp;
}

static uint8_t sccb_wr_reg(uint8_t reg, uint8_t data)
{
    uint8_t res = 0;

    sccb_start();
    if (sccb_wr_byte(SCCB_ID)) { res = 1; }
    R_BSP_SoftwareDelay(100, BSP_DELAY_UNITS_MICROSECONDS);
    if (sccb_wr_byte(reg))     { res = 1; }
    R_BSP_SoftwareDelay(100, BSP_DELAY_UNITS_MICROSECONDS);
    if (sccb_wr_byte(data))    { res = 1; }
    sccb_stop();
    return res;
}

static uint8_t sccb_rd_reg(uint8_t reg)
{
    uint8_t val = 0;

    sccb_start();
    sccb_wr_byte(SCCB_ID);
    R_BSP_SoftwareDelay(100, BSP_DELAY_UNITS_MICROSECONDS);
    sccb_wr_byte(reg);
    R_BSP_SoftwareDelay(100, BSP_DELAY_UNITS_MICROSECONDS);
    sccb_stop();
    R_BSP_SoftwareDelay(100, BSP_DELAY_UNITS_MICROSECONDS);

    sccb_start();
    sccb_wr_byte(SCCB_ID | 0x01);
    R_BSP_SoftwareDelay(100, BSP_DELAY_UNITS_MICROSECONDS);
    val = sccb_rd_byte();
    sccb_no_ack();
    sccb_stop();
    return val;
}

/***********************************************************************************************************************
 * 初始化
 **********************************************************************************************************************/
/* 设置所有控制脚到安全初始态 */
static void ov_gpio_idle(void)
{
    /* 显式配置SCCB两线: 输出 + 内部上拉(读ACK时防止悬空读到0xFF) */
    R_IOPORT_PinCfg(&g_ioport_ctrl, BSP_IO_PORT_07_PIN_06,
                    IOPORT_CFG_PORT_DIRECTION_OUTPUT | IOPORT_CFG_PORT_OUTPUT_HIGH | IOPORT_CFG_PULLUP_ENABLE);
    R_IOPORT_PinCfg(&g_ioport_ctrl, BSP_IO_PORT_07_PIN_07,
                    IOPORT_CFG_PORT_DIRECTION_OUTPUT | IOPORT_CFG_PORT_OUTPUT_HIGH | IOPORT_CFG_PULLUP_ENABLE);

    RCK_CLR();      /* 时钟空闲低 */
    WRST_SET();     /* 不复位写指针 */
    WREN_CLR();     /* 不使能写 */
    RRST_SET();     /* 不复位读指针 */
    CS_SET();       /* 不使能输出 */
    SDA_DIR_OUT();
    SDA_SET();
    SCL_SET();
}

void drv_ov7725_pin_test(void)
{
    uint8_t r_hi, r_lo;

    ov_gpio_idle();

    while (1)
    {
        /* SCL: 写高读回 / 写低读回 */
        SCL_SET();
        R_BSP_SoftwareDelay(1, BSP_DELAY_UNITS_MILLISECONDS);
        r_hi = (SCCB_PORT->PIDR & (1U << SCL_BIT)) ? 1 : 0;
        SCL_CLR();
        R_BSP_SoftwareDelay(1, BSP_DELAY_UNITS_MILLISECONDS);
        r_lo = (SCCB_PORT->PIDR & (1U << SCL_BIT)) ? 1 : 0;
        printf("SCL(P7_06) write1->read%d  write0->read%d  %s\r\n",
               r_hi, r_lo, (r_hi == 1 && r_lo == 0) ? "PASS" : "FAIL");

        /* SDA: 写高读回 / 写低读回 */
        SDA_DIR_OUT();
        SDA_SET();
        R_BSP_SoftwareDelay(1, BSP_DELAY_UNITS_MILLISECONDS);
        r_hi = (SCCB_PORT->PIDR & (1U << SDA_BIT)) ? 1 : 0;
        SDA_CLR();
        R_BSP_SoftwareDelay(1, BSP_DELAY_UNITS_MILLISECONDS);
        r_lo = (SCCB_PORT->PIDR & (1U << SDA_BIT)) ? 1 : 0;
        printf("SDA(P7_07) write1->read%d  write0->read%d  %s\r\n",
               r_hi, r_lo, (r_hi == 1 && r_lo == 0) ? "PASS" : "FAIL");

        /* ===== VSYNC 活跳检测: 判断摄像头芯片是否在运转 =====
         * OV7725 上电后默认自由出帧, 只要有供电+时钟在跑,
         * VSYNC(P11_06) 就会周期性跳变。约 200ms 内统计跳变次数。
         * cnt>0 → 芯片活着(SCCB不应答要查时序); cnt==0 → 芯片没跑(没时钟/被复位) */
        {
            uint32_t cnt = 0;
            uint32_t k;
            uint8_t  prev = (CTRL_PORT->PIDR & (1U << VSYNC_BIT)) ? 1 : 0;
            uint8_t  now;
            uint8_t  hi = prev, lo = prev;
            for (k = 0; k < 200000; k++)
            {
                now = (CTRL_PORT->PIDR & (1U << VSYNC_BIT)) ? 1 : 0;
                if (now != prev) { cnt++; prev = now; }
                if (now) hi = 1; else lo = 0;
                R_BSP_SoftwareDelay(1, BSP_DELAY_UNITS_MICROSECONDS);
            }
            printf("VSYNC(P11_06) 跳变次数=%lu  (见到高=%d 见到低=%d)  %s\r\n",
                   (unsigned long)cnt, hi, (lo == 0) ? 1 : 0,
                   (cnt > 0) ? "摄像头在跑" : "摄像头没动(没时钟/被复位)");
        }

        /* 恢复输出态 */
        ov_gpio_idle();

        printf("----\r\n");
        R_BSP_SoftwareDelay(1000, BSP_DELAY_UNITS_MILLISECONDS);
    }
}

uint8_t drv_ov7725_init(void)
{
    uint16_t reg;
    uint16_t i;

    ov_gpio_idle();

    /* 软复位 */
    if (sccb_wr_reg(0x12, 0x80))
    {
        printf("OV7725 reset fail\r\n");
        return 1;
    }
    R_BSP_SoftwareDelay(50, BSP_DELAY_UNITS_MILLISECONDS);

    /* 校验厂商ID (MIDH/MIDL) */
    reg  = sccb_rd_reg(0x1c);
    reg <<= 8;
    reg |= sccb_rd_reg(0x1d);
    if (reg != OV7725_MID)
    {
        printf("OV7725 MID err: 0x%04X\r\n", reg);
        return 1;
    }

    /* 校验产品ID (PID/VER) */
    reg  = sccb_rd_reg(0x0a);
    reg <<= 8;
    reg |= sccb_rd_reg(0x0b);
    if (reg != OV7725_PID)
    {
        printf("OV7725 PID err: 0x%04X\r\n", reg);
        return 2;
    }

    /* 写初始化寄存器表 */
    for (i = 0; i < sizeof(ov7725_init_reg_tbl) / sizeof(ov7725_init_reg_tbl[0]); i++)
    {
        sccb_wr_reg(ov7725_init_reg_tbl[i][0], ov7725_init_reg_tbl[i][1]);
    }

    CS_CLR();   /* 使能FIFO输出, 常开 */

    printf("OV7725 init ok\r\n");
    return 0;
}

/***********************************************************************************************************************
 * 采集
 **********************************************************************************************************************/
/* 轮询检测VSYNC上升沿: 先等到低, 再等到高 */
static void wait_vsync_rising(void)
{
    while (VSYNC_READ())  { ; }   /* 等到低 */
    while (!VSYNC_READ()) { ; }   /* 等到高 = 上升沿 */
}

/* 复位FIFO读指针 (时序同参考工程), 复位后第一次RCK下降沿即可读首字节 */
static void fifo_rptr_reset(void)
{
    /* 每个RCK相位都加延时: RA8主频高, 裸翻RCK脉冲太窄, AL422偶尔识别不到边沿
     * 导致读指针没复位到第0个像素 -> 整帧随机错位/拼接. 这是错乱带的真因. */
    RRST_CLR(); RCK_DLY();
    RCK_CLR();  RCK_DLY();
    RCK_SET();  RCK_DLY();
    RCK_CLR();  RCK_DLY();
    RRST_SET(); RCK_DLY();
    RCK_SET();  RCK_DLY();
}

/* 抓一帧到FIFO (写门控), 之后FIFO内容静止, 可反复读 */
static void capture_frame_to_fifo(void)
{
    wait_vsync_rising();
    WRST_CLR();  RCK_DLY();  /* 复位FIFO写指针(脉冲也加延时) */
    WRST_SET();  RCK_DLY();
    WREN_SET();             /* 开始把这一帧写入FIFO */

    wait_vsync_rising();
    WREN_CLR();             /* 关闭写, 整帧已存入FIFO */
    WRST_CLR();  RCK_DLY();
    WRST_SET();  RCK_DLY();
}

void drv_ov7725_capture_to_lcd(void)
{
    uint32_t j;
    uint32_t idx = 0;

    capture_frame_to_fifo();
    fifo_rptr_reset();

    /* ---- 逐像素读FIFO, 每像素2字节(高字节先), 直接存framebuffer ----
     * 用快档RCK_RD()(帧率瓶颈); 太小会重现错乱带, 调RCK_RD_CNT找临界. */
    for (j = 0; j < OV7725_PIXEL_COUNT; j++)
    {
        RCK_CLR();
        RCK_RD();
        g_ov_fb[idx++] = READ_DATA_BYTE();   /* 高字节 */
        RCK_SET();
        RCK_RD();

        RCK_CLR();
        RCK_RD();
        g_ov_fb[idx++] = READ_DATA_BYTE();   /* 低字节 */
        RCK_SET();
        RCK_RD();
    }

    /* ---- 居中刷到LCD: 320x240 居中到 320x480 (y偏移120) ---- */
    spi_display_set_window(0, (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2,
                           OV7725_WIDTH - 1,
                           (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2 + OV7725_HEIGHT - 1);
    drv_spi_display_flush_data(g_ov_fb, OV7725_FB_SIZE);
}

/* ===== 写入/门控侧判决诊断 =====
 * 只抓一帧到FIFO, 然后反复重读同一帧FIFO内容刷屏(重读是确定性的, 画面应静止).
 * 画面静止且有错乱带 -> 错乱带焊死在这次FIFO写入里 = 写入/门控侧;
 * 画面在动/带在动     -> 读侧并非真可靠, 方向调回读侧.
 * 另dump前若干字节, 看帧顶部是否为垃圾(写入起点没对齐第一个有效像素). */
void drv_ov7725_read_selftest(void)
{
    uint32_t j, idx;

    /* 只抓一帧到FIFO */
    capture_frame_to_fifo();

    /* 重读这一帧到g_ov_fb */
    fifo_rptr_reset();
    idx = 0;
    for (j = 0; j < OV7725_PIXEL_COUNT; j++)
    {
        RCK_CLR(); RCK_DLY(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_DLY();
        RCK_CLR(); RCK_DLY(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_DLY();
    }

    /* dump前32字节 (帧顶部) */
    printf("frame head bytes:");
    for (j = 0; j < 32; j++) { printf(" %02X", g_ov_fb[j]); }
    printf("\r\n");

    /* 反复刷同一帧到LCD (静止) */
    spi_display_set_window(0, (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2,
                           OV7725_WIDTH - 1,
                           (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2 + OV7725_HEIGHT - 1);
    drv_spi_display_flush_data(g_ov_fb, OV7725_FB_SIZE);

    printf("held one captured frame. If bands are STATIC -> FIFO/gating side\r\n");
}

/***********************************************************************************************************************
 * AI预处理: 抓一帧 -> 刷LCD + 转灰度并缩放到 256x256 喂模型
 *   摄像头 320x240 RGB565 -> 最近邻缩放到 256x256 灰度(uint8)
 *   RGB565转灰度: gray = (R8*77 + G8*150 + B8*29) >> 8
 *   缩放与训练一致(PIL直接resize到256x256, 同样是拉伸非保比)
 *   dst 必须是 256*256=65536 字节缓冲(即模型输入指针)
 **********************************************************************************************************************/
void drv_ov7725_capture_to_lcd_and_gray(uint8_t *dst)
{
    uint32_t j, idx = 0;

    capture_frame_to_fifo();
    fifo_rptr_reset();

    /* 逐像素读FIFO(高字节先)到 g_ov_fb */
    for (j = 0; j < OV7725_PIXEL_COUNT; j++)
    {
        RCK_CLR(); RCK_RD(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_RD();
        RCK_CLR(); RCK_RD(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_RD();
    }

    /* 刷LCD看实时画面(居中) */
    spi_display_set_window(0, (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2,
                           OV7725_WIDTH - 1,
                           (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2 + OV7725_HEIGHT - 1);
    drv_spi_display_flush_data(g_ov_fb, OV7725_FB_SIZE);

    /* 转灰度 + 最近邻缩放 320x240 -> 256x256 */
    for (uint32_t oy = 0; oy < 256; oy++)
    {
        uint32_t sy = (oy * OV7725_HEIGHT) >> 8;     /* oy*240/256 */
        const uint8_t *row = &g_ov_fb[sy * OV7725_WIDTH * 2];
        for (uint32_t ox = 0; ox < 256; ox++)
        {
            uint32_t sx = (ox * OV7725_WIDTH) >> 8;  /* ox*320/256 */
            uint8_t hi = row[sx * 2];
            uint8_t lo = row[sx * 2 + 1];
            uint16_t p = ((uint16_t)hi << 8) | lo;
            uint8_t r8 = (uint8_t)(((p >> 11) & 0x1F) << 3);
            uint8_t g8 = (uint8_t)(((p >> 5)  & 0x3F) << 2);
            uint8_t b8 = (uint8_t)(( p        & 0x1F) << 3);
            dst[oy * 256 + ox] = (uint8_t)((r8 * 77 + g8 * 150 + b8 * 29) >> 8);
        }
    }
}

/***********************************************************************************************************************
 * 抓一帧到内部帧缓冲 + 转灰度256x256 (不刷屏). 与上面区别: 留出叠加检测框的机会.
 **********************************************************************************************************************/
void drv_ov7725_capture_and_gray(uint8_t *dst)
{
    uint32_t j, idx = 0;
    uint32_t t0;

    t0 = OV_DWT_NOW();
    capture_frame_to_fifo();
    fifo_rptr_reset();
    g_ov_cyc_vsync = OV_DWT_NOW() - t0;

    t0 = OV_DWT_NOW();
    for (j = 0; j < OV7725_PIXEL_COUNT; j++)
    {
        RCK_CLR(); RCK_RD(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_RD();
        RCK_CLR(); RCK_RD(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_RD();
    }
    g_ov_cyc_read = OV_DWT_NOW() - t0;

    t0 = OV_DWT_NOW();
    /* 转灰度 + 最近邻缩放 320x240 -> 256x256 (不刷屏) */
    for (uint32_t oy = 0; oy < 256; oy++)
    {
        uint32_t sy = (oy * OV7725_HEIGHT) >> 8;
        const uint8_t *row = &g_ov_fb[sy * OV7725_WIDTH * 2];
        for (uint32_t ox = 0; ox < 256; ox++)
        {
            uint32_t sx = (ox * OV7725_WIDTH) >> 8;
            uint8_t hi = row[sx * 2];
            uint8_t lo = row[sx * 2 + 1];
            uint16_t p = ((uint16_t)hi << 8) | lo;
            uint8_t r8 = (uint8_t)(((p >> 11) & 0x1F) << 3);
            uint8_t g8 = (uint8_t)(((p >> 5)  & 0x3F) << 2);
            uint8_t b8 = (uint8_t)(( p        & 0x1F) << 3);
            dst[oy * 256 + ox] = (uint8_t)((r8 * 77 + g8 * 150 + b8 * 29) >> 8);
        }
    }
    g_ov_cyc_resize = OV_DWT_NOW() - t0;
}

/* 采集一帧并转 256x256 RGB888(不刷屏). dst 需 256*256*3=196608 字节.
 * 与 capture_and_gray 同源: 摄像头 320x240 RGB565 -> 最近邻缩放 256x256, 每像素展开为R8G8B8.
 * g_ov_fb 仍保留原始帧, 调用后可直接 flush_lcd 预览取景. */
void drv_ov7725_capture_and_rgb888(uint8_t *dst)
{
    uint32_t j, idx = 0;

    capture_frame_to_fifo();
    fifo_rptr_reset();
    for (j = 0; j < OV7725_PIXEL_COUNT; j++)
    {
        RCK_CLR(); RCK_RD(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_RD();
        RCK_CLR(); RCK_RD(); g_ov_fb[idx++] = READ_DATA_BYTE(); RCK_SET(); RCK_RD();
    }

    uint32_t d = 0;
    for (uint32_t oy = 0; oy < 256; oy++)
    {
        uint32_t sy = (oy * OV7725_HEIGHT) >> 8;
        const uint8_t *row = &g_ov_fb[sy * OV7725_WIDTH * 2];
        for (uint32_t ox = 0; ox < 256; ox++)
        {
            uint32_t sx = (ox * OV7725_WIDTH) >> 8;
            uint8_t hi = row[sx * 2];
            uint8_t lo = row[sx * 2 + 1];
            uint16_t p = ((uint16_t)hi << 8) | lo;
            dst[d++] = (uint8_t)(((p >> 11) & 0x1F) << 3);  /* R8 */
            dst[d++] = (uint8_t)(((p >> 5)  & 0x3F) << 2);  /* G8 */
            dst[d++] = (uint8_t)(( p        & 0x1F) << 3);  /* B8 */
        }
    }
}

/* 在帧缓冲(320x240, RGB565大端)上写一个像素 */
static inline void fb_set_px(int x, int y, uint16_t color)
{
    if (x < 0 || x >= OV7725_WIDTH || y < 0 || y >= OV7725_HEIGHT)
        return;
    uint32_t off = ((uint32_t)y * OV7725_WIDTH + (uint32_t)x) * 2U;
    g_ov_fb[off]     = (uint8_t)(color >> 8);   /* 高字节先, 与读出顺序一致 */
    g_ov_fb[off + 1] = (uint8_t)(color & 0xFF);
}

/***********************************************************************************************************************
 * 在帧缓冲上画矩形框. 坐标是模型32x32网格, 内部映射回摄像头320x240像素.
 *   网格->像素: x*320/32=x*10, y*240/32=y*7.5  (gx1/gy1是含端点, 故右下+1格)
 **********************************************************************************************************************/
void drv_ov7725_draw_grid_box(uint8_t gx0, uint8_t gy0, uint8_t gx1, uint8_t gy1,
                              uint16_t color, uint8_t thick)
{
    int px0 = (int)gx0 * OV7725_WIDTH / FOMO_DRAW_GRID;
    int px1 = ((int)gx1 + 1) * OV7725_WIDTH / FOMO_DRAW_GRID - 1;
    int py0 = (int)gy0 * OV7725_HEIGHT / FOMO_DRAW_GRID;
    int py1 = ((int)gy1 + 1) * OV7725_HEIGHT / FOMO_DRAW_GRID - 1;

    for (uint8_t t = 0; t < thick; t++)
    {
        for (int x = px0; x <= px1; x++)
        {
            fb_set_px(x, py0 + t, color);
            fb_set_px(x, py1 - t, color);
        }
        for (int y = py0; y <= py1; y++)
        {
            fb_set_px(px0 + t, y, color);
            fb_set_px(px1 - t, y, color);
        }
    }
}

/***********************************************************************************************************************
 * 在帧缓冲上按"摄像头像素坐标"画矩形框(分类模式的中心引导框用).
 **********************************************************************************************************************/
void drv_ov7725_draw_px_box(int px0, int py0, int px1, int py1, uint16_t color, uint8_t thick)
{
    for (uint8_t t = 0; t < thick; t++)
    {
        for (int x = px0; x <= px1; x++) { fb_set_px(x, py0 + t, color); fb_set_px(x, py1 - t, color); }
        for (int y = py0; y <= py1; y++) { fb_set_px(px0 + t, y, color); fb_set_px(px1 - t, y, color); }
    }
}

/***********************************************************************************************************************
 * 把内部帧缓冲刷到LCD(居中). 配合 capture_and_gray + draw_grid_box 使用.
 **********************************************************************************************************************/
void drv_ov7725_flush_lcd(void)
{
    spi_display_set_window(0, (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2,
                           OV7725_WIDTH - 1,
                           (LCD_SCREEN_HEIGHT - OV7725_HEIGHT) / 2 + OV7725_HEIGHT - 1);
    drv_spi_display_flush_data(g_ov_fb, OV7725_FB_SIZE);
}

/***********************************************************************************************************************
 * 标定网格: 3竖+3横共6条等距线, 9个交点. 交点在摄像头320x240像素坐标下为:
 *   竖线 x = 80,160,240 ; 横线 y = 60,120,180  (把画面均匀四等分, 交点落在1/4/2/4/3/4处)
 * 交点处再画一个十字标记(高对比色), 便于人眼/看图软件精确读交点像素坐标.
 **********************************************************************************************************************/
void drv_ov7725_draw_calib_grid(uint16_t line, uint16_t mark, uint8_t thick)
{
    static const int vx[3] = { 80, 160, 240 };   /* 3条竖线的x */
    static const int hy[3] = { 60, 120, 180 };   /* 3条横线的y */

    /* 画竖线 */
    for (int i = 0; i < 3; i++)
        for (uint8_t t = 0; t < thick; t++)
            for (int y = 0; y < OV7725_HEIGHT; y++)
                fb_set_px(vx[i] + t, y, line);
    /* 画横线 */
    for (int j = 0; j < 3; j++)
        for (uint8_t t = 0; t < thick; t++)
            for (int x = 0; x < OV7725_WIDTH; x++)
                fb_set_px(x, hy[j] + t, line);

    /* 9个交点加十字标记(臂长6像素), 高对比色, 方便读中心 */
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = -6; k <= 6; k++)
            {
                fb_set_px(vx[i] + k, hy[j], mark);
                fb_set_px(vx[i], hy[j] + k, mark);
            }

    /* 原点参考锚(左上角=帧缓冲0,0): 蓝色实心角块 + L形短轴, 用于分清画面左右上下.
     * 此角 = 像素原点(小u小v, 点①一侧); 横臂沿顶边=+u(向右), 竖臂沿左边=+v(向下).
     * 用蓝色(0x001F)是因为标定纸多为白色, 白/红/绿都易混, 蓝在白纸上最醒目. */
    const uint16_t anchor = 0x001F;
    for (int y = 0; y < 20; y++)                 /* 20x20 实心角块 */
        for (int x = 0; x < 20; x++)
            fb_set_px(x, y, anchor);
    for (int x = 0; x < 64; x++)                 /* +u 横臂(顶边, 粗4) */
        for (int t = 0; t < 4; t++)
            fb_set_px(x, t, anchor);
    for (int y = 0; y < 64; y++)                 /* +v 竖臂(左边, 粗4) */
        for (int t = 0; t < 4; t++)
            fb_set_px(t, y, anchor);
}

/***********************************************************************************************************************
 * 参数微调 (移植自参考工程, 可选)
 **********************************************************************************************************************/
void drv_ov7725_light_mode(uint8_t mode)
{
    switch (mode)
    {
        case 0: /* 自动 */
            sccb_wr_reg(0x13, 0xff); sccb_wr_reg(0x0e, 0x65);
            sccb_wr_reg(0x2d, 0x00); sccb_wr_reg(0x2e, 0x00);
            break;
        case 1: /* 晴天 */
            sccb_wr_reg(0x13, 0xfd); sccb_wr_reg(0x01, 0x5a); sccb_wr_reg(0x02, 0x5c);
            sccb_wr_reg(0x0e, 0x65); sccb_wr_reg(0x2d, 0x00); sccb_wr_reg(0x2e, 0x00);
            break;
        case 2: /* 多云 */
            sccb_wr_reg(0x13, 0xfd); sccb_wr_reg(0x01, 0x58); sccb_wr_reg(0x02, 0x60);
            sccb_wr_reg(0x0e, 0x65); sccb_wr_reg(0x2d, 0x00); sccb_wr_reg(0x2e, 0x00);
            break;
        case 3: /* 办公室 */
            sccb_wr_reg(0x13, 0xfd); sccb_wr_reg(0x01, 0x84); sccb_wr_reg(0x02, 0x4c);
            sccb_wr_reg(0x0e, 0x65); sccb_wr_reg(0x2d, 0x00); sccb_wr_reg(0x2e, 0x00);
            break;
        case 4: /* 家里 */
            sccb_wr_reg(0x13, 0xfd); sccb_wr_reg(0x01, 0x96); sccb_wr_reg(0x02, 0x40);
            sccb_wr_reg(0x0e, 0x65); sccb_wr_reg(0x2d, 0x00); sccb_wr_reg(0x2e, 0x00);
            break;
        case 5: /* 夜间 */
            sccb_wr_reg(0x13, 0xff); sccb_wr_reg(0x0e, 0xe5);
            break;
        default:
            break;
    }
}

void drv_ov7725_color_saturation(int8_t sat)
{
    if (sat >= -4 && sat <= 4)
    {
        sccb_wr_reg(REG_USAT, (uint8_t)((sat + 4) << 4));
        sccb_wr_reg(REG_VSAT, (uint8_t)((sat + 4) << 4));
    }
}

void drv_ov7725_brightness(int8_t bright)
{
    uint8_t bright_value = 0x08, sign = 0x06;

    switch (bright)
    {
        case  4: bright_value = 0x48; sign = 0x06; break;
        case  3: bright_value = 0x38; sign = 0x06; break;
        case  2: bright_value = 0x28; sign = 0x06; break;
        case  1: bright_value = 0x18; sign = 0x06; break;
        case  0: bright_value = 0x08; sign = 0x06; break;
        case -1: bright_value = 0x08; sign = 0x0e; break;
        case -2: bright_value = 0x18; sign = 0x0e; break;
        case -3: bright_value = 0x28; sign = 0x0e; break;
        case -4: bright_value = 0x38; sign = 0x0e; break;
        default: break;
    }
    sccb_wr_reg(REG_BRIGHT, bright_value);
    sccb_wr_reg(REG_SIGN, sign);
}

void drv_ov7725_contrast(int8_t contrast)
{
    if (contrast >= -4 && contrast <= 4)
    {
        sccb_wr_reg(REG_CNST, (uint8_t)(0x30 - (4 - contrast) * 4));
    }
}

void drv_ov7725_special_effects(uint8_t eft)
{
    switch (eft)
    {
        case 0: sccb_wr_reg(REG_SDE, 0x06); sccb_wr_reg(REG_UFix, 0x80); sccb_wr_reg(REG_VFix, 0x80); break;
        case 1: sccb_wr_reg(REG_SDE, 0x26); sccb_wr_reg(REG_UFix, 0x80); sccb_wr_reg(REG_VFix, 0x80); break;
        case 2: sccb_wr_reg(REG_SDE, 0x1e); sccb_wr_reg(REG_UFix, 0xa0); sccb_wr_reg(REG_VFix, 0x40); break;
        case 3: sccb_wr_reg(REG_SDE, 0x1e); sccb_wr_reg(REG_UFix, 0x40); sccb_wr_reg(REG_VFix, 0xa0); break;
        case 4: sccb_wr_reg(REG_SDE, 0x1e); sccb_wr_reg(REG_UFix, 0x80); sccb_wr_reg(REG_VFix, 0xc0); break;
        case 5: sccb_wr_reg(REG_SDE, 0x1e); sccb_wr_reg(REG_UFix, 0x60); sccb_wr_reg(REG_VFix, 0x60); break;
        case 6: sccb_wr_reg(REG_SDE, 0x46); break;
        default: break;
    }
}
