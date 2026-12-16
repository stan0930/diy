#ifndef BSP_BUZZER_H
#define BSP_BUZZER_H

#include <stdint.h>

/**
 * @brief 初始化蜂鸣器PWM，使用 PA8 / TIM1_CH1，初始静音。
 * @return 1：成功；0：失败。
 * @note 必须先调用 MX_TIM1_Init。
 */
uint8_t BSP_BuzzerInit(void);

/**
 * @brief 设置蜂鸣器输出，初始化成功后由蜂鸣器任务调用。
 * @param active 0：静音；非0：输出4kHz、50%占空比，调用方使用1。
 * @note 函数只更新PWM比较值，不进行延时。
 */
void BSP_BuzzerSetActive(uint8_t active);

#endif /* BSP_BUZZER_H */
