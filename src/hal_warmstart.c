/*
* Copyright (c) 2020 - 2026 Renesas Electronics Corporation and/or its affiliates
*
* SPDX-License-Identifier: BSD-3-Clause
*/

#include "hal_data.h"

/* Board-level drive strength required by the CPKHMI external SDRAM bus. */
static void sdram_configure_board_drive_strength(void)
{
    static bsp_io_port_pin_t const sdram_high_drive_pins[] =
    {
        BSP_IO_PORT_01_PIN_12, BSP_IO_PORT_01_PIN_13,
        BSP_IO_PORT_01_PIN_14, BSP_IO_PORT_01_PIN_15,
        BSP_IO_PORT_03_PIN_00, BSP_IO_PORT_03_PIN_01,
        BSP_IO_PORT_03_PIN_02,
        BSP_IO_PORT_05_PIN_03, BSP_IO_PORT_05_PIN_04,
        BSP_IO_PORT_05_PIN_05, BSP_IO_PORT_05_PIN_06,
        BSP_IO_PORT_05_PIN_07, BSP_IO_PORT_05_PIN_08,
        BSP_IO_PORT_05_PIN_09, BSP_IO_PORT_05_PIN_10,
        BSP_IO_PORT_06_PIN_07, BSP_IO_PORT_06_PIN_08,
        BSP_IO_PORT_06_PIN_09, BSP_IO_PORT_06_PIN_10,
        BSP_IO_PORT_06_PIN_11, BSP_IO_PORT_06_PIN_12,
        BSP_IO_PORT_06_PIN_13, BSP_IO_PORT_06_PIN_14,
        BSP_IO_PORT_06_PIN_15,
        BSP_IO_PORT_08_PIN_13,
        BSP_IO_PORT_10_PIN_00, BSP_IO_PORT_10_PIN_01,
        BSP_IO_PORT_10_PIN_02, BSP_IO_PORT_10_PIN_03,
        BSP_IO_PORT_10_PIN_04, BSP_IO_PORT_10_PIN_05,
        BSP_IO_PORT_10_PIN_06, BSP_IO_PORT_10_PIN_08,
        BSP_IO_PORT_10_PIN_09, BSP_IO_PORT_10_PIN_10,
        BSP_IO_PORT_10_PIN_11, BSP_IO_PORT_10_PIN_12,
        BSP_IO_PORT_10_PIN_13, BSP_IO_PORT_10_PIN_14,
        BSP_IO_PORT_12_PIN_00, BSP_IO_PORT_12_PIN_01,
        BSP_IO_PORT_12_PIN_02, BSP_IO_PORT_12_PIN_03,
        BSP_IO_PORT_12_PIN_04, BSP_IO_PORT_12_PIN_05,
        BSP_IO_PORT_12_PIN_06, BSP_IO_PORT_12_PIN_07,
        BSP_IO_PORT_12_PIN_08, BSP_IO_PORT_12_PIN_09,
        BSP_IO_PORT_12_PIN_10, BSP_IO_PORT_12_PIN_11,
        BSP_IO_PORT_12_PIN_12, BSP_IO_PORT_12_PIN_13,
        BSP_IO_PORT_12_PIN_14,
        BSP_IO_PORT_13_PIN_00
    };
    uint32_t const high_drive_cfg =
        (uint32_t) IOPORT_CFG_DRIVE_HIGH |
        (uint32_t) IOPORT_CFG_PERIPHERAL_PIN |
        (uint32_t) IOPORT_PERIPHERAL_BUS;
    uint32_t const clock_cfg =
        (uint32_t) IOPORT_CFG_DRIVE_HS_HIGH |
        (uint32_t) IOPORT_CFG_PERIPHERAL_PIN |
        (uint32_t) IOPORT_PERIPHERAL_BUS;

    for (uint32_t i = 0U;
         i < (sizeof(sdram_high_drive_pins) / sizeof(sdram_high_drive_pins[0]));
         i++)
    {
        (void) R_IOPORT_PinCfg(&IOPORT_CFG_CTRL,
                               sdram_high_drive_pins[i],
                               high_drive_cfg);
    }

    (void) R_IOPORT_PinCfg(&IOPORT_CFG_CTRL,
                           BSP_IO_PORT_10_PIN_15,
                           clock_cfg);
}

FSP_CPP_HEADER
void R_BSP_WarmStart(bsp_warm_start_event_t event);

FSP_CPP_FOOTER

/*******************************************************************************************************************//**
 * This function is called at various points during the startup process.  This implementation uses the event that is
 * called right before main() to set up the pins.
 *
 * @param[in]  event    Where at in the start up process the code is currently at
 **********************************************************************************************************************/
void R_BSP_WarmStart (bsp_warm_start_event_t event)
{
    if (BSP_WARM_START_RESET == event)
    {
#if BSP_FEATURE_FLASH_LP_VERSION != 0

        /* Enable reading from data flash. */
        R_FACI_LP->DFLCTL = 1U;

        /* Would normally have to wait tDSTOP(6us) for data flash recovery. Placing the enable here, before clock and
         * C runtime initialization, should negate the need for a delay since the initialization will typically take more than 6us. */
#endif
    }

#if BSP_CFG_OSPI_B_STARTUP_ENABLED && defined(BSP_CFG_OSPI_B_STARTUP_FN)
    if (BSP_WARM_START_POST_CLOCK == event)
    {
        /* Setup OSPI_B SiP flash and initialize it. */
        R_BSP_OspiBInit(BSP_CFG_OSPI_B_STARTUP_FN, true);
    }
#endif

    if (BSP_WARM_START_POST_C == event)
    {
        /* C runtime environment and system clocks are setup. */

        /* Configure pins. */
        R_IOPORT_Open(&IOPORT_CFG_CTRL, &IOPORT_CFG_NAME);

#if BSP_CFG_SDRAM_ENABLED

        sdram_configure_board_drive_strength();

        /* Setup SDRAM and initialize it. Must configure pins first. */
        R_BSP_SdramInit(true);
#endif
    }
}
