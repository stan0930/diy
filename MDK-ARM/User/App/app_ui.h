#ifndef APP_UI_H
#define APP_UI_H

#include <stdint.h>

/**
 * @brief 创建按键任务和显示任务，1成功、0失败。
 * @note 在App_StateInit、App_BuzzerInit、App_PreferencesInit及GPIO/I2C/USART初始化后，
 *       vTaskStartScheduler之前调用；内部只创建任务，不执行阻塞式取锁。
 *       两个UI任务启动后先等待偏好设置恢复结束，再接受输入和显示状态。
 */
uint8_t App_UiInit(void);

#endif /* APP_UI_H */
