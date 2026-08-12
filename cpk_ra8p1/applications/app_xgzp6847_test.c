#include "app.h"
#include "drv_xgzp6847.h"

#include <stdint.h>
#include <stdio.h>

static uint32_t xgzp_abs_i32(int32_t value)
{
    return (uint32_t) ((value < 0) ? -(int64_t) value : (int64_t) value);
}

void app_xgzp6847_test(void)
{
    xgzp6847_result_t result;

    while (XGZP6847_SUCCESS != (result = drv_xgzp6847_init()))
    {
        printf("XGZP6847D init failed, code=%d; retrying\r\n", (int) result);
        R_BSP_SoftwareDelay(1000U, BSP_DELAY_UNITS_MILLISECONDS);
    }

    printf("XGZP6847D100KPG ready: IIC1, addr=0x6D, K=64\r\n");

    while (1)
    {
        xgzp6847_measurement_t measurement;
        result = drv_xgzp6847_read(&measurement);

        if (XGZP6847_SUCCESS == result)
        {
            uint32_t pressure_abs = xgzp_abs_i32(measurement.pressure_pa_x100);
            uint32_t temperature_abs = xgzp_abs_i32(measurement.temperature_milli_c);

            printf("Pressure: %s%lu.%02lu Pa (%s%lu.%05lu kPa), Temperature: %s%lu.%03lu C, raw=%ld/%d\r\n",
                   (measurement.pressure_pa_x100 < 0) ? "-" : "",
                   (unsigned long) (pressure_abs / 100U),
                   (unsigned long) (pressure_abs % 100U),
                   (measurement.pressure_pa_x100 < 0) ? "-" : "",
                   (unsigned long) (pressure_abs / 100000U),
                   (unsigned long) (pressure_abs % 100000U),
                   (measurement.temperature_milli_c < 0) ? "-" : "",
                   (unsigned long) (temperature_abs / 1000U),
                   (unsigned long) (temperature_abs % 1000U),
                   (long) measurement.pressure_raw,
                   (int) measurement.temperature_raw);
        }
        else
        {
            printf("XGZP6847D read failed, code=%d\r\n", (int) result);
        }

        R_BSP_SoftwareDelay(500U, BSP_DELAY_UNITS_MILLISECONDS);
    }
}
