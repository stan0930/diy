#ifndef BSP_DEVICE_ID_H
#define BSP_DEVICE_ID_H

#include <stdint.h>

/**
 * @brief 读取STM32出厂写入的96位唯一标识，按UID字0、字1、字2保存。
 * @param deviceId 指向至少包含3个uint32_t元素的数组。
 * @return 1：读取成功；0：传入空指针。
 */
uint8_t BSP_DeviceIdRead(uint32_t deviceId[3]);

#endif /* BSP_DEVICE_ID_H */
