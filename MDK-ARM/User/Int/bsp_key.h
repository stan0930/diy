#ifndef BSP_KEY_H
#define BSP_KEY_H

#include <stdint.h>

#define BSP_KEY_COUNT 4U

/**
 * @brief 读取原理图KEY1~KEY4的按下状态，编号严格对应1~4。
 * @param keyNumber 按键编号，KEY1=1、KEY2=2、KEY3=3、KEY4=4。
 * @return 1：按下；0：松开或编号无效，这是状态查询而非操作结果。
 */
uint8_t BSP_KeyIsPressed(uint8_t keyNumber);

#endif /* BSP_KEY_H */
