#include "bsp_buzzer.h"
#include "tim.h" // 提供定时器1的句柄 htim1，&htim1 表示该结构体的地址

/**
 * @brief 初始化蜂鸣器，使用 PA8 对应的定时器1通道1，初始静音。
 * @return 1：初始化成功；0：定时器未初始化或 PWM 启动失败。
 */
uint8_t BSP_BuzzerInit(void)
{
    // 1.检查是否已调用 MX_TIM1_Init，Instance 应指向定时器1的寄存器
    if (htim1.Instance != TIM1)
    {
        return 0U;
    }

    // 2.设置定时器1通道1的比较值 CCR1 为0，占空比为0%，蜂鸣器静音
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, 0U);

    // 3.启动定时器1通道1的 PWM，之后波形由硬件自动输出到 PA8
    // HAL_OK 的数值是0，表示 HAL 调用成功；本模块转换成1成功、0失败
    if (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1) != HAL_OK)
    {
        return 0U;
    }

    return 1U;
}

/**
 * @brief 控制蜂鸣器发声或静音，在 BSP_BuzzerInit 成功后调用。
 * @param active 0：静音；非0：发声，调用方使用1表示发声。
 */
void BSP_BuzzerSetActive(uint8_t active)
{
    uint32_t compareValue = 0U; // 默认比较值为0，保持静音

    // 1.需要发声时，将比较值设置为周期计数的一半，输出50%占空比
    if (active != 0U)
    {
        // 读取自动重装载值 ARR，当前为249；计数从0开始，一个周期共250次
        // (249 + 1) / 2 = 125，所以每周期高低电平各占一半
        compareValue = (__HAL_TIM_GET_AUTORELOAD(&htim1) + 1U) / 2U;
    }

    // 2.更新定时器1通道1的 CCR1，0为静音、125为发声，下个更新周期生效
    // 频率保持 72MHz / (71 + 1) / (249 + 1) = 4kHz，此处只改变占空比
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, compareValue);
}
