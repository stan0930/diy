#include "drv_ds3231m.h"
#include "bsp_i2c2.h"
#include <stddef.h>

#define DS3231M_ADDRESS 0x68U
#define RTC_REG_CONTROL 0x0EU
#define RTC_REG_STATUS  0x0FU
#define RTC_STATUS_OSF  0x80U

/** @brief 普通十进制转BCD，例如25转换为0x25。 */
static uint8_t Rtc_ToBcd(uint8_t value)
{
    return (uint8_t)(((value / 10U) << 4U) | (value % 10U));
}

/** @brief 检查BCD两个半字节并转为十进制，1成功、0编码错误。 */
static uint8_t Rtc_FromBcd(uint8_t bcd, uint8_t *value)
{
    if (((bcd & 0x0FU) > 9U) || ((bcd >> 4U) > 9U))
    {
        return 0U;
    }
    *value = (bcd >> 4U) * 10U + (bcd & 0x0FU);
    return 1U;
}

/** @brief 检查日期范围及每月天数，包含2100年不是闰年的情况。 */
uint8_t DS3231M_ValidateTime(const Ds3231mDateTime_t *time)
{
    static const uint8_t daysInMonth[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    uint8_t days;

    if ((time == NULL) || (time->year < 2000U) || (time->year > 2199U) ||
        (time->month < 1U) || (time->month > 12U) ||
        (time->weekday < 1U) || (time->weekday > 7U) ||
        (time->hour > 23U) || (time->minute > 59U) || (time->second > 59U))
    {
        return 0U;
    }
    days = daysInMonth[time->month - 1U];
    if ((time->month == 2U) && (time->year % 4U == 0U) &&
        ((time->year % 100U != 0U) || (time->year % 400U == 0U)))
    {
        days = 29U;
    }
    return (time->day >= 1U) && (time->day <= days);
}

/** @brief 保留芯片时间，开启1Hz输出，不使用原理图未连接的32kHz引脚。 */
uint8_t DS3231M_Init(void)
{
    uint8_t control;

    if ((BSP_I2c2IsDeviceReady(DS3231M_ADDRESS) == 0U) ||
        (BSP_I2c2MemRead(DS3231M_ADDRESS, RTC_REG_CONTROL, &control, 1U) == 0U))
    {
        return 0U;
    }
    // EOSC清零、INTCN清零输出1Hz、A1IE/A2IE清零禁用闹钟，不触碰OSF
    control &= (uint8_t)~0x87U;
    return BSP_I2c2MemWrite(DS3231M_ADDRESS, RTC_REG_CONTROL, &control, 1U);
}

/** @brief 一次读完整日历，避免逐寄存器读取时跨秒导致日期不一致。 */
uint8_t DS3231M_ReadTime(Ds3231mDateTime_t *time, uint8_t *timeValid)
{
    uint8_t buffer[7];
    uint8_t status;
    uint8_t year;
    uint8_t hour;
    Ds3231mDateTime_t result = {0};

    if ((time == NULL) || (timeValid == NULL) ||
        (BSP_I2c2MemRead(DS3231M_ADDRESS, 0U, buffer, sizeof(buffer)) == 0U) ||
        (BSP_I2c2MemRead(DS3231M_ADDRESS, RTC_REG_STATUS, &status, 1U) == 0U))
    {
        return 0U;
    }
    // 1.拒绝保留位异常，避免把错误的通信内容当成合法日期
    if (((buffer[0] | buffer[1]) & 0x80U) || (buffer[2] & 0x80U) ||
        (buffer[3] & 0xF8U) || (buffer[4] & 0xC0U) || (buffer[5] & 0x60U))
    {
        return 0U;
    }
    if ((Rtc_FromBcd(buffer[0], &result.second) == 0U) ||
        (Rtc_FromBcd(buffer[1], &result.minute) == 0U) ||
        (Rtc_FromBcd(buffer[4], &result.day) == 0U) ||
        (Rtc_FromBcd(buffer[5] & 0x1FU, &result.month) == 0U) ||
        (Rtc_FromBcd(buffer[6], &year) == 0U))
    {
        return 0U;
    }
    // 2.小时寄存器bit6为1表示12小时制，bit5表示PM；统一转换为24小时制
    if ((buffer[2] & 0x40U) != 0U)
    {
        if ((Rtc_FromBcd(buffer[2] & 0x1FU, &hour) == 0U) || (hour < 1U) || (hour > 12U))
        {
            return 0U;
        }
        result.hour = hour % 12U;
        if ((buffer[2] & 0x20U) != 0U)
        {
            result.hour += 12U;
        }
    }
    else if (Rtc_FromBcd(buffer[2] & 0x3FU, &result.hour) == 0U)
    {
        return 0U;
    }
    result.weekday = buffer[3];
    result.year = 2000U + year;
    if ((buffer[5] & 0x80U) != 0U)
    {
        result.year += 100U;
    }
    if (DS3231M_ValidateTime(&result) == 0U)
    {
        return 0U;
    }
    *time = result;
    *timeValid = ((status & RTC_STATUS_OSF) == 0U);
    return 1U;
}

/** @brief 只在明确校时请求时写入日期，校验失败不清除OSF。 */
uint8_t DS3231M_SetTime(const Ds3231mDateTime_t *time)
{
    uint8_t buffer[7];
    uint8_t status;
    uint8_t valid;
    Ds3231mDateTime_t readback;

    if (DS3231M_ValidateTime(time) == 0U)
    {
        return 0U;
    }
    // 1.一次写入秒到年的7个寄存器，秒寄存器写入后分频链重新起算
    buffer[0] = Rtc_ToBcd(time->second);
    buffer[1] = Rtc_ToBcd(time->minute);
    buffer[2] = Rtc_ToBcd(time->hour); // bit6清零，使用24小时制
    buffer[3] = time->weekday;
    buffer[4] = Rtc_ToBcd(time->day);
    buffer[5] = Rtc_ToBcd(time->month);
    if (time->year >= 2100U)
    {
        buffer[5] |= 0x80U;
    }
    buffer[6] = Rtc_ToBcd(time->year % 100U);
    if ((BSP_I2c2MemWrite(DS3231M_ADDRESS, 0U, buffer, sizeof(buffer)) == 0U) ||
        (DS3231M_ReadTime(&readback, &valid) == 0U))
    {
        return 0U;
    }
    // 2.读回必须完全相同；跨秒时保守报告失败，调用方可重新发起校时
    if ((readback.year != time->year) || (readback.month != time->month) ||
        (readback.day != time->day) || (readback.weekday != time->weekday) ||
        (readback.hour != time->hour) || (readback.minute != time->minute) ||
        (readback.second != time->second))
    {
        return 0U;
    }
    if (BSP_I2c2MemRead(DS3231M_ADDRESS, RTC_REG_STATUS, &status, 1U) == 0U)
    {
        return 0U;
    }
    status = (status & (uint8_t)~RTC_STATUS_OSF) | 0x03U;
    if ((BSP_I2c2MemWrite(DS3231M_ADDRESS, RTC_REG_STATUS, &status, 1U) == 0U) ||
        (BSP_I2c2MemRead(DS3231M_ADDRESS, RTC_REG_STATUS, &status, 1U) == 0U))
    {
        return 0U;
    }
    return (status & RTC_STATUS_OSF) == 0U;
}
