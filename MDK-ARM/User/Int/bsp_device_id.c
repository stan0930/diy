#include "bsp_device_id.h"
#include "stm32f1xx_hal.h"

/**
 * @brief 读取芯片UID，无需额外引脚或外部存储器。
 * @param deviceId 接收3个32位UID字的数组。
 * @return 1：成功；0：参数为空。
 */
uint8_t BSP_DeviceIdRead(uint32_t deviceId[3])
{
    // 1.检查输出地址，避免写入空指针
    if (deviceId == NULL)
    {
        return 0U;
    }

    // 2.HAL接口依次读取芯片UID的三个32位字，合计96位
    deviceId[0] = HAL_GetUIDw0(); // UID字0
    deviceId[1] = HAL_GetUIDw1(); // UID字1
    deviceId[2] = HAL_GetUIDw2(); // UID字2

    return 1U;
}
