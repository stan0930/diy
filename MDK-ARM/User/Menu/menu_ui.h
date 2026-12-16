#ifndef MENU_UI_H
#define MENU_UI_H

#include <stdint.h>

/**
 * @brief 创建按键任务和显示任务，1成功、0失败。
 * @note 在App_StateInit、App_BuzzerInit及GPIO/I2C/USART初始化后，
 *       vTaskStartScheduler之前调用；内部只创建任务，不执行阻塞式取锁。
 */
uint8_t Menu_UiInit(void);

#endif /* MENU_UI_H */
