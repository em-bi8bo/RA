#include "drv_xgzp6847.h"

#include "hal_data.h"
#include <stdbool.h>
#include <stddef.h>

#define XGZP6847_REG_PRESSURE_MSB        (0x06U)
#define XGZP6847_REG_TEMPERATURE_MSB     (0x09U)
#define XGZP6847_REG_COMMAND             (0x30U)
#define XGZP6847_COMMAND_MEASURE         (0x0AU)
#define XGZP6847_STATUS_BUSY             (1U << 3)
#define XGZP6847_TRANSFER_TIMEOUT_MS     (20U)
#define XGZP6847_MEASUREMENT_POLL_LIMIT  (100U)

static volatile i2c_master_event_t g_xgzp_i2c_event;

void xgzp_i2c_callback(i2c_master_callback_args_t * p_args)
{
    if (NULL != p_args)
    {
        g_xgzp_i2c_event = p_args->event;
    }
}

static xgzp6847_result_t xgzp_wait_for_event(i2c_master_event_t expected_event)
{
    for (uint32_t elapsed_ms = 0U; elapsed_ms < XGZP6847_TRANSFER_TIMEOUT_MS; elapsed_ms++)
    {
        i2c_master_event_t event = g_xgzp_i2c_event;

        if (expected_event == event)
        {
            return XGZP6847_SUCCESS;
        }
        if (I2C_MASTER_EVENT_ABORTED == event)
        {
            return XGZP6847_ERR_I2C;
        }

        R_BSP_SoftwareDelay(1U, BSP_DELAY_UNITS_MILLISECONDS);
    }

    (void) g_i2c1.p_api->abort(g_i2c1.p_ctrl);
    return XGZP6847_ERR_TRANSFER_TIMEOUT;
}

static xgzp6847_result_t xgzp_write_register(uint8_t reg, uint8_t value)
{
    uint8_t tx[2] = {reg, value};
    g_xgzp_i2c_event = (i2c_master_event_t) 0;

    fsp_err_t err = g_i2c1.p_api->write(g_i2c1.p_ctrl, tx, sizeof(tx), false);
    if (FSP_SUCCESS != err)
    {
        return XGZP6847_ERR_I2C;
    }

    return xgzp_wait_for_event(I2C_MASTER_EVENT_TX_COMPLETE);
}

static xgzp6847_result_t xgzp_read_register(uint8_t reg, uint8_t * value)
{
    g_xgzp_i2c_event = (i2c_master_event_t) 0;
    fsp_err_t err = g_i2c1.p_api->write(g_i2c1.p_ctrl, &reg, 1U, true);
    if (FSP_SUCCESS != err)
    {
        return XGZP6847_ERR_I2C;
    }

    xgzp6847_result_t result = xgzp_wait_for_event(I2C_MASTER_EVENT_TX_COMPLETE);
    if (XGZP6847_SUCCESS != result)
    {
        return result;
    }

    g_xgzp_i2c_event = (i2c_master_event_t) 0;
    err = g_i2c1.p_api->read(g_i2c1.p_ctrl, value, 1U, false);
    if (FSP_SUCCESS != err)
    {
        return XGZP6847_ERR_I2C;
    }

    return xgzp_wait_for_event(I2C_MASTER_EVENT_RX_COMPLETE);
}

xgzp6847_result_t drv_xgzp6847_init(void)
{
    g_xgzp_i2c_event = (i2c_master_event_t) 0;
    fsp_err_t err = g_i2c1.p_api->open(g_i2c1.p_ctrl, g_i2c1.p_cfg);

    if ((FSP_SUCCESS != err) && (FSP_ERR_ALREADY_OPEN != err))
    {
        return XGZP6847_ERR_I2C;
    }

    err = g_i2c1.p_api->slaveAddressSet(g_i2c1.p_ctrl,
                                        XGZP6847_I2C_ADDRESS,
                                        I2C_MASTER_ADDR_MODE_7BIT);
    if (FSP_SUCCESS != err)
    {
        return XGZP6847_ERR_I2C;
    }

    R_BSP_SoftwareDelay(10U, BSP_DELAY_UNITS_MILLISECONDS);
    return XGZP6847_SUCCESS;
}

xgzp6847_result_t drv_xgzp6847_read(xgzp6847_measurement_t * measurement)
{
    if (NULL == measurement)
    {
        return XGZP6847_ERR_INVALID_ARGUMENT;
    }

    xgzp6847_result_t result = xgzp_write_register(XGZP6847_REG_COMMAND, XGZP6847_COMMAND_MEASURE);
    if (XGZP6847_SUCCESS != result)
    {
        return result;
    }

    uint8_t status = XGZP6847_STATUS_BUSY;
    for (uint32_t poll = 0U; poll < XGZP6847_MEASUREMENT_POLL_LIMIT; poll++)
    {
        result = xgzp_read_register(XGZP6847_REG_COMMAND, &status);
        if (XGZP6847_SUCCESS != result)
        {
            return result;
        }
        if (0U == (status & XGZP6847_STATUS_BUSY))
        {
            break;
        }

        R_BSP_SoftwareDelay(1U, BSP_DELAY_UNITS_MILLISECONDS);
    }

    if (0U != (status & XGZP6847_STATUS_BUSY))
    {
        return XGZP6847_ERR_MEASUREMENT_TIMEOUT;
    }

    uint8_t data[5];
    for (uint8_t i = 0U; i < (uint8_t) sizeof(data); i++)
    {
        result = xgzp_read_register((uint8_t) (XGZP6847_REG_PRESSURE_MSB + i), &data[i]);
        if (XGZP6847_SUCCESS != result)
        {
            return result;
        }
    }

    measurement->pressure_raw = drv_xgzp6847_decode_pressure_raw(data);
    measurement->temperature_raw = drv_xgzp6847_decode_temperature_raw(&data[XGZP6847_REG_TEMPERATURE_MSB -
                                                                           XGZP6847_REG_PRESSURE_MSB]);
    measurement->pressure_pa_x100 = drv_xgzp6847_pressure_pa_x100(measurement->pressure_raw);
    measurement->temperature_milli_c = drv_xgzp6847_temperature_milli_c(measurement->temperature_raw);

    return XGZP6847_SUCCESS;
}
