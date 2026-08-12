/* generated vector source file - do not edit */
#include "bsp_api.h"
/* Do not build these data structures if no interrupts are currently allocated because IAR will have build errors. */
#if VECTOR_DATA_IRQ_COUNT > 0
        BSP_DONT_REMOVE const fsp_vector_t g_vector_table[BSP_ICU_VECTOR_NUM_ENTRIES] BSP_PLACE_IN_SECTION(BSP_SECTION_APPLICATION_VECTORS) =
        {
                        [0] = sci_b_uart_rxi_isr, /* SCI9 RXI (Receive data full) */
            [1] = sci_b_uart_txi_isr, /* SCI9 TXI (Transmit data empty) */
            [2] = sci_b_uart_tei_isr, /* SCI9 TEI (Transmit end) */
            [3] = sci_b_uart_eri_isr, /* SCI9 ERI (Receive error) */
            [4] = spi_b_rxi_isr, /* SPI1 RXI (Receive buffer full) */
            [5] = spi_b_tei_isr, /* SPI1 TEI (Transmission complete event) */
            [6] = spi_b_eri_isr, /* SPI1 ERI (Error) */
            [7] = dmac_int_isr, /* DMAC1 INT (DMAC1 transfer end) */
            [8] = rm_ethosu_isr, /* NPU IRQ (NPU IRQ) */
            [9] = spi_b_tei_isr, /* SPI0 TEI (Transmission complete event) */
            [10] = spi_b_eri_isr, /* SPI0 ERI (Error) */
            [11] = dmac_int_isr, /* DMAC0 INT (DMAC0 transfer end) */
            [12] = dmac_int_isr, /* DMAC2 INT (DMAC2 transfer end) */
            [13] = iic_master_rxi_isr, /* IIC1 RXI (Receive data full) */
            [14] = iic_master_txi_isr, /* IIC1 TXI (Transmit data empty) */
            [15] = iic_master_tei_isr, /* IIC1 TEI (Transmit end) */
            [16] = iic_master_eri_isr, /* IIC1 ERI (Transfer error) */
        };
        #if BSP_FEATURE_ICU_HAS_IELSR
        const bsp_interrupt_event_t g_interrupt_event_link_select[BSP_ICU_VECTOR_NUM_ENTRIES] =
        {
            [0] = BSP_PRV_VECT_ENUM(EVENT_SCI9_RXI,GROUP0), /* SCI9 RXI (Receive data full) */
            [1] = BSP_PRV_VECT_ENUM(EVENT_SCI9_TXI,GROUP1), /* SCI9 TXI (Transmit data empty) */
            [2] = BSP_PRV_VECT_ENUM(EVENT_SCI9_TEI,GROUP2), /* SCI9 TEI (Transmit end) */
            [3] = BSP_PRV_VECT_ENUM(EVENT_SCI9_ERI,GROUP3), /* SCI9 ERI (Receive error) */
            [4] = BSP_PRV_VECT_ENUM(EVENT_SPI1_RXI,GROUP4), /* SPI1 RXI (Receive buffer full) */
            [5] = BSP_PRV_VECT_ENUM(EVENT_SPI1_TEI,GROUP5), /* SPI1 TEI (Transmission complete event) */
            [6] = BSP_PRV_VECT_ENUM(EVENT_SPI1_ERI,GROUP6), /* SPI1 ERI (Error) */
            [7] = BSP_PRV_VECT_ENUM(EVENT_DMAC1_INT,GROUP7), /* DMAC1 INT (DMAC1 transfer end) */
            [8] = BSP_PRV_VECT_ENUM(EVENT_NPU_IRQ,GROUP0), /* NPU IRQ (NPU IRQ) */
            [9] = BSP_PRV_VECT_ENUM(EVENT_SPI0_TEI,GROUP1), /* SPI0 TEI (Transmission complete event) */
            [10] = BSP_PRV_VECT_ENUM(EVENT_SPI0_ERI,GROUP2), /* SPI0 ERI (Error) */
            [11] = BSP_PRV_VECT_ENUM(EVENT_DMAC0_INT,GROUP3), /* DMAC0 INT (DMAC0 transfer end) */
            [12] = BSP_PRV_VECT_ENUM(EVENT_DMAC2_INT,GROUP4), /* DMAC2 INT (DMAC2 transfer end) */
            [13] = BSP_PRV_VECT_ENUM(EVENT_IIC1_RXI,GROUP5), /* IIC1 RXI (Receive data full) */
            [14] = BSP_PRV_VECT_ENUM(EVENT_IIC1_TXI,GROUP6), /* IIC1 TXI (Transmit data empty) */
            [15] = BSP_PRV_VECT_ENUM(EVENT_IIC1_TEI,GROUP7), /* IIC1 TEI (Transmit end) */
            [16] = BSP_PRV_VECT_ENUM(EVENT_IIC1_ERI,GROUP0), /* IIC1 ERI (Transfer error) */
        };
        #endif
        #endif
