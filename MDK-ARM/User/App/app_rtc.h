#ifndef APP_RTC_H
#define APP_RTC_H

#include "drv_ds3231m.h"

typedef enum
{
    APP_RTC_STARTING = 0,
    APP_RTC_OFFLINE,       // I2C读取或日期编码异常，定期重试
    APP_RTC_NEEDS_SETTING, // OSF为1，尚未取得可信时间
    APP_RTC_VALID,         // 最近一次日历读取有效
    APP_RTC_SET_FAILED    // 最近一次校时失败，重新设置成功前不发布有效时间
} AppRtcStatus_t;

extern volatile AppRtcStatus_t g_rtcStatus;
extern volatile uint32_t g_rtcSecondInterrupts; // 收到的PC12下降沿次数，仅供诊断

/** @brief 调度器启动前创建RTC任务及单条校时队列，1成功、0失败。 */
uint8_t App_RtcInit(void);

/**
 * @brief 任务中提交校时请求，1表示已入队，0表示参数/环境错误或队列满。
 * @note 此处成功仅表示接收请求，实际结果查看g_rtcStatus或状态中心。
 *       只由明确的UI/通信校时操作调用，不在每次开机自动写日期。
 */
uint8_t App_RtcRequestSetTime(const Ds3231mDateTime_t *time);

/**
 * @brief PC12中断通知入口，只投递通知，不访问I2C或打印。
 * @note 仅用于EXTI15_10，优先级5符合本工程FromISR接口限制。
 */
void App_RtcSecondFromISR(void);

#endif /* APP_RTC_H */
