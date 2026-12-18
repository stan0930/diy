#ifndef DRV_DS3231M_H
#define DRV_DS3231M_H

#include <stdint.h>

typedef struct
{
    uint16_t year;    // 2000~2199，支持世纪位和公历闰年
    uint8_t month;    // 1~12
    uint8_t day;      // 当月有效日期
    uint8_t weekday;  // 1~7，本项目约定周一为1
    uint8_t hour;     // 0~23，读取时自动转换12小时制
    uint8_t minute;   // 0~59
    uint8_t second;   // 0~59
} Ds3231mDateTime_t;

/** @brief 检查公历日期和时间，1有效、0无效；weekday仅检查1~7。 */
uint8_t DS3231M_ValidateTime(const Ds3231mDateTime_t *time);

/**
 * @brief 探测器件，配置INT/SQW为1Hz，关闭两路闹钟中断，返回1成功、0失败。
 * @note 只由RTC任务调用，不改写日期，不清除振荡停止标志OSF。
 */
uint8_t DS3231M_Init(void);

/**
 * @brief 连续读取日期寄存器及OSF，1成功、0通信失败或日期编码无效。
 * @param time 输出时间；timeValid输出1可信、0曾停振需校时，失败时不改输出。
 * @note 仅RTC任务使用，I2C2锁由bsp_i2c2统一管理。
 */
uint8_t DS3231M_ReadTime(Ds3231mDateTime_t *time, uint8_t *timeValid);

/**
 * @brief 检查日期、写入24小时制时间并读回确认，再清除OSF，1成功、0失败。
 * @note 仅RTC任务调用；失败时芯片时间可能已部分改变，调用方应标记本次校时失败。
 */
uint8_t DS3231M_SetTime(const Ds3231mDateTime_t *time);

#endif /* DRV_DS3231M_H */
