#ifndef DRV_XGZP6847_H
#define DRV_XGZP6847_H

#include <stdint.h>

#define XGZP6847_I2C_ADDRESS       (0x6DU)
#define XGZP6847_PRESSURE_K         (64L)

typedef enum e_xgzp6847_result
{
    XGZP6847_SUCCESS = 0,
    XGZP6847_ERR_I2C,
    XGZP6847_ERR_TRANSFER_TIMEOUT,
    XGZP6847_ERR_MEASUREMENT_TIMEOUT,
    XGZP6847_ERR_INVALID_ARGUMENT
} xgzp6847_result_t;

typedef struct st_xgzp6847_measurement
{
    int32_t pressure_raw;
    int16_t temperature_raw;
    int32_t pressure_pa_x100;
    int32_t temperature_milli_c;
} xgzp6847_measurement_t;

static inline int32_t drv_xgzp6847_decode_pressure_raw(const uint8_t data[3])
{
    uint32_t value = ((uint32_t) data[0] << 16) |
                     ((uint32_t) data[1] << 8) |
                     (uint32_t) data[2];

    if (0U != (value & 0x800000U))
    {
        return (int32_t) (value & 0x7FFFFFU) - 0x800000L;
    }

    return (int32_t) value;
}

static inline int16_t drv_xgzp6847_decode_temperature_raw(const uint8_t data[2])
{
    uint16_t value = (uint16_t) (((uint16_t) data[0] << 8) | (uint16_t) data[1]);

    if (0U != (value & 0x8000U))
    {
        return (int16_t) ((int32_t) (value & 0x7FFFU) - 0x8000L);
    }

    return (int16_t) value;
}

static inline int32_t drv_xgzp6847_pressure_pa_x100(int32_t pressure_raw)
{
    return (int32_t) (((int64_t) pressure_raw * 100LL) / XGZP6847_PRESSURE_K);
}

static inline int32_t drv_xgzp6847_temperature_milli_c(int16_t temperature_raw)
{
    return ((int32_t) temperature_raw * 1000L) / 256L;
}

xgzp6847_result_t drv_xgzp6847_init(void);
xgzp6847_result_t drv_xgzp6847_read(xgzp6847_measurement_t * measurement);

#endif /* DRV_XGZP6847_H */
