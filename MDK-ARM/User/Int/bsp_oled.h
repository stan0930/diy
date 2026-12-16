#ifndef BSP_OLED_H
#define BSP_OLED_H

#include <stdint.h>

/** @brief 任务中探测OLED的0x3C/0x3D地址；1成功、0未找到。 */
uint8_t BSP_OledProbe(void);

/**
 * @brief 任务中探测并初始化SSD1315，1成功、0失败。
 * @note 复用现有I2C1和128x64屏，只由显示任务调用，不新增复位引脚。
 */
uint8_t BSP_OledInit(void);

/**
 * @brief 任务中更新一行文字，行号0~7、每行最多21字符，1成功、0失败。
 * @note 支持当前菜单使用的ASCII字符，不足部分清空，未知字符显示问号。
 */
uint8_t BSP_OledWriteLine(uint8_t row, const char *text);

/**
 * @brief SSD1315驱动的总线回调，任务中调用，1成功、0失败。
 * @param control 0x00为命令，0x40为显示数据。
 */
uint8_t BSP_OledWrite(uint8_t control, const uint8_t *data, uint16_t size);

#endif /* BSP_OLED_H */
