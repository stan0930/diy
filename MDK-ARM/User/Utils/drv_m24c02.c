#include "drv_m24c02.h"
#include "bsp_i2c2.h"
#include "FreeRTOS.h"
#include "task.h"

#define M24C02_ADDRESS 0x50U // E0/E1/E2接地，对应7位地址0x50
#define M24C02_READY_TIMEOUT_MS 20U

/** @brief 检查任务环境、缓冲区和容量，1有效、0无效。 */
static uint8_t M24C02_Check(uint16_t address, const void *data, uint16_t size)
{
    if ((__get_IPSR() != 0U) || (__get_PRIMASK() != 0U) || (__get_BASEPRI() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING))
    {
        return 0U;
    }
    // 先检查address，使用减法检查剩余容量，避免address+size整数溢出
    if ((data == NULL) || (size == 0U) || (address >= M24C02_CAPACITY_BYTES) ||
        (size > M24C02_CAPACITY_BYTES - address))
    {
        return 0U;
    }
    return 1U;
}

/** @brief 等待EEPROM内部写周期结束，1就绪、0超时，每次探测后释放总线。 */
static uint8_t M24C02_WaitReady(void)
{
    TickType_t started = xTaskGetTickCount();
    TickType_t timeout = pdMS_TO_TICKS(M24C02_READY_TIMEOUT_MS);
    TickType_t delay = pdMS_TO_TICKS(1U);

    if (timeout == 0U)
    {
        timeout = 1U;
    }
    if (delay == 0U)
    {
        delay = 1U;
    }
    do
    {
        // 内部写入期间EEPROM暂不应答，此探测函数结束后已经释放I2C2锁
        if (BSP_I2c2IsDeviceReady(M24C02_ADDRESS) == 1U)
        {
            return 1U;
        }
        vTaskDelay(delay); // 让出CPU，RTC等其他任务可以使用I2C2
    } while ((TickType_t)(xTaskGetTickCount() - started) < timeout);

    return 0U;
}

/** @brief 等待器件就绪后连续读取，地址无需调用方左移。 */
uint8_t M24C02_Read(uint16_t address, uint8_t *data, uint16_t size)
{
    if ((M24C02_Check(address, data, size) == 0U) || (M24C02_WaitReady() == 0U))
    {
        return 0U;
    }
    return BSP_I2c2MemRead(M24C02_ADDRESS, (uint8_t)address, data, size);
}

/** @brief 按页写入，保证单次HAL写入不会触发EEPROM页内回卷。 */
uint8_t M24C02_Write(uint16_t address, const uint8_t *data, uint16_t size)
{
    uint16_t pageRemaining;
    uint16_t writeSize;

    if ((M24C02_Check(address, data, size) == 0U) || (M24C02_WaitReady() == 0U))
    {
        return 0U;
    }
    while (size != 0U)
    {
        // 1.当前页还能写多少字节，例如地址15开始时，本页只能写1字节
        pageRemaining = M24C02_PAGE_BYTES - address % M24C02_PAGE_BYTES;
        writeSize = size;
        if (writeSize > pageRemaining)
        {
            writeSize = pageRemaining;
        }

        // 2.写完一页后等待内部写周期，成功后才处理下一页
        if ((BSP_I2c2MemWrite(M24C02_ADDRESS, (uint8_t)address, data, writeSize) == 0U) ||
            (M24C02_WaitReady() == 0U))
        {
            return 0U;
        }
        address += writeSize;
        data += writeSize;
        size -= writeSize;
    }
    return 1U;
}
