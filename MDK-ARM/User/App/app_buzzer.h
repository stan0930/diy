#ifndef APP_BUZZER_H
#define APP_BUZZER_H

#include <stdint.h>

// 按键短鸣持续时间为60ms，音调频率由TIM1配置决定
#define APP_BUZZER_KEY_BEEP_MS 60U

/**
 * @brief 初始化蜂鸣器并创建控制任务，重复调用成功时不重复创建。
 * @return 1：成功；0：失败。
 * @note 调用顺序为 MX_TIM1_Init、App_BuzzerInit、vTaskStartScheduler。
 */
uint8_t App_BuzzerInit(void);

/**
 * @brief 请求按键短鸣，立即返回，由蜂鸣器任务执行声音输出。
 * @return 1：请求已接收；0：未初始化、调用环境错误或报警正在占用。
 * @note 仅供运行中的任务调用，再次短鸣会重新计时，待处理请求会合并。
 */
uint8_t App_BuzzerKeyBeep(void);

/**
 * @brief 请求开启或清除持续报警，由蜂鸣器任务获得调度后执行。
 * @param active 1：开启；0：清除，其他值返回失败。
 * @return 1：请求已接收；0：失败。
 * @note 报警优先，清除时丢弃同批按键请求；多个故障源需先汇总再清除。
 *       只供运行中的任务调用，中断先置位或通知相应任务。
 */
uint8_t App_BuzzerSetAlarm(uint8_t active);

#endif /* APP_BUZZER_H */
