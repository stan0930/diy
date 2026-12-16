#include "bsp_key.h"
#include "main.h"

/** @brief 读取上拉输入按键，低电平为按下，不在此处延时消抖。 */
uint8_t BSP_KeyIsPressed(uint8_t keyNumber)
{
    GPIO_PinState level;

    // 1.HAL_GPIO_ReadPin读取指定GPIO端口和引脚，按原理图编号选择
    switch (keyNumber)
    {
        case 1U:
            level = HAL_GPIO_ReadPin(KEY1_GPIO_Port, KEY1_Pin); // PC6
            break;
        case 2U:
            level = HAL_GPIO_ReadPin(KEY2_GPIO_Port, KEY2_Pin); // PC7
            break;
        case 3U:
            level = HAL_GPIO_ReadPin(KEY3_GPIO_Port, KEY3_Pin); // PC8
            break;
        case 4U:
            level = HAL_GPIO_ReadPin(KEY4_GPIO_Port, KEY4_Pin); // PC9
            break;
        default:
            return 0U;
    }

    // 2.按键闭合接地，RESET表示低电平，转换为1表示按下
    if (level == GPIO_PIN_RESET)
    {
        return 1U;
    }
    return 0U;
}
