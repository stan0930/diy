#include "bsp_i2c2.h"
#include "i2c.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#define I2C2_LOCK_TIMEOUT_MS     100U // 等待其他任务释放总线的最长时间
#define I2C2_TRANSFER_TIMEOUT_MS 100U // 一次HAL读写操作的超时时间
#define I2C2_PROBE_TIMEOUT_MS     10U // 单次器件应答探测超时时间

// 全部I2C2器件共用这一把锁，句柄只在本文件可见，外部不能绕过释放规则
static SemaphoreHandle_t s_i2c2Mutex = NULL;

/**
 * @brief 在合法任务环境下获取I2C2互斥量，1成功、0失败。
 * @param deviceAddress 检查调用者传入的是7位地址。
 */
static uint8_t BSP_I2c2Lock(uint8_t deviceAddress)
{
    TickType_t waitTicks = pdMS_TO_TICKS(I2C2_LOCK_TIMEOUT_MS);

    // 1.中断不能取互斥量；关中断/临界区中也不能执行依赖HAL时基的阻塞传输
    if ((__get_IPSR() != 0U) || (__get_PRIMASK() != 0U) || (__get_BASEPRI() != 0U))
    {
        return 0U;
    }

    // 2.只接受7位地址；未初始化或调度器尚未运行/已挂起时，不执行取锁等待
    if ((deviceAddress > 0x7FU) || (s_i2c2Mutex == NULL) ||
        (hi2c2.Instance != I2C2) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING))
    {
        return 0U;
    }

    // 3.毫秒换算为tick时至少保留1个tick，等待期间由其他就绪任务使用CPU
    if (waitTicks == 0U)
    {
        waitTicks = 1U;
    }
    if (xSemaphoreTake(s_i2c2Mutex, waitTicks) != pdTRUE)
    {
        return 0U; // 超时就返回失败，不调用HAL，不发送任何总线数据
    }

    return 1U;
}

/** @brief 启动阶段创建共用互斥量，支持优先级继承，返回1成功、0失败。 */
uint8_t BSP_I2c2Init(void)
{
    // 1.创建互斥量可在调度器启动前执行，此时不调用Take或任务延时
    if ((__get_IPSR() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        return 0U;
    }
    if ((hi2c2.Instance != I2C2) || (HAL_I2C_GetState(&hi2c2) != HAL_I2C_STATE_READY))
    {
        return 0U;
    }

    // 2.重复初始化成功时复用同一把锁，不为两个器件分别创建锁
    if (s_i2c2Mutex != NULL)
    {
        return 1U;
    }
    s_i2c2Mutex = xSemaphoreCreateMutex();
    if (s_i2c2Mutex == NULL)
    {
        return 0U;
    }

    return 1U;
}

/** @brief 先取锁，再完成一次寄存器读取，HAL成功或失败都释放锁。 */
uint8_t BSP_I2c2MemRead(uint8_t deviceAddress, uint8_t registerAddress,
                       uint8_t *data, uint16_t size)
{
    HAL_StatusTypeDef result;

    // 1.缓冲区无效时直接失败；只有成功取锁，才进入HAL调用
    if ((data == NULL) || (size == 0U) || (BSP_I2c2Lock(deviceAddress) == 0U))
    {
        return 0U;
    }

    // 2.HAL自动完成寄存器定位、重复起始和接收，整个事务期间保持互斥
    result = HAL_I2C_Mem_Read(&hi2c2,                  // 共用的I2C2句柄
                               (uint16_t)deviceAddress << 1U, // HAL要求7位地址左移1位
                               registerAddress,       // 起始寄存器地址
                               I2C_MEMADD_SIZE_8BIT,   // 寄存器地址宽度8位
                               data, size,            // 接收缓冲区和长度
                               I2C2_TRANSFER_TIMEOUT_MS);

    // 3.不要在HAL错误时提前return，否则另一任务再也取不到这把锁
    (void)xSemaphoreGive(s_i2c2Mutex);
    if (result != HAL_OK)
    {
        return 0U;
    }
    return 1U;
}

/** @brief 先取锁，再完成一次寄存器写入；不在此处等待EEPROM内部写周期。 */
uint8_t BSP_I2c2MemWrite(uint8_t deviceAddress, uint8_t registerAddress,
                        const uint8_t *data, uint16_t size)
{
    HAL_StatusTypeDef result;

    // 1.检查参数并取得和RTC读取共用的同一个互斥量
    if ((data == NULL) || (size == 0U) || (BSP_I2c2Lock(deviceAddress) == 0U))
    {
        return 0U;
    }

    // 2.HAL发送寄存器地址和数据；转为非const指针是适配HAL签名，不会修改原数据
    result = HAL_I2C_Mem_Write(&hi2c2,
                                (uint16_t)deviceAddress << 1U, // 例如0x50转换为0xA0
                                registerAddress,
                                I2C_MEMADD_SIZE_8BIT,
                                (uint8_t *)data, size,
                                I2C2_TRANSFER_TIMEOUT_MS);

    // 3.传输结束立即释放总线，EEPROM内部写入期间RTC仍可使用I2C2
    (void)xSemaphoreGive(s_i2c2Mutex);
    if (result != HAL_OK)
    {
        return 0U;
    }
    return 1U;
}

/** @brief 使用同一把锁探测应答；失败或未应答时也释放互斥量。 */
uint8_t BSP_I2c2IsDeviceReady(uint8_t deviceAddress)
{
    HAL_StatusTypeDef result;

    if (BSP_I2c2Lock(deviceAddress) == 0U)
    {
        return 0U;
    }

    // 1.只尝试一次，避免在持锁期间长时间轮询EEPROM并阻塞RTC任务
    result = HAL_I2C_IsDeviceReady(&hi2c2,
                                   (uint16_t)deviceAddress << 1U,
                                   1U, I2C2_PROBE_TIMEOUT_MS);
    (void)xSemaphoreGive(s_i2c2Mutex); // 2.无论是否应答都释放总线
    if (result != HAL_OK)
    {
        return 0U;
    }
    return 1U;
}
