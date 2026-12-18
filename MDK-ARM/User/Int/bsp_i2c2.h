#ifndef BSP_I2C2_H
#define BSP_I2C2_H

#include <stdint.h>

/**
 * @brief 创建I2C2共用互斥量，EEPROM和RTC必须通过本模块访问总线。
 * @return 1：成功；0：硬件未初始化、调用环境错误或内存不足。
 * @note 在MX_I2C2_Init后、创建业务任务及启动调度器前调用，可重复调用。
 */
uint8_t BSP_I2c2Init(void);

/**
 * @brief 互斥读取器件的连续寄存器，返回1成功、0失败。
 * @param deviceAddress 7位地址，例如M24C02为0x50，DS3231M为0x68，不提前左移。
 * @param registerAddress 起始寄存器或存储地址，当前两个器件均使用8位地址。
 * @param data 输出缓冲区，调用方保证至少可容纳size字节。
 * @param size 读取字节数，不能为0。
 * @note 仅供调度器运行后的普通任务调用，不在中断、临界区或挂起调度器时调用。
 *       取锁最多等待100ms，HAL传输超时100ms；失败时缓冲区可能已收到部分数据。
 */
uint8_t BSP_I2c2MemRead(uint8_t deviceAddress, uint8_t registerAddress,
                       uint8_t *data, uint16_t size);

/**
 * @brief 互斥写入器件的连续寄存器，返回1成功、0失败。
 * @param deviceAddress 7位地址，不提前左移。
 * @param registerAddress 8位起始寄存器或存储地址。
 * @param data 输入数据地址，调用方保证至少包含size字节。
 * @param size 写入字节数，不能为0。
 * @note 调用环境和超时与读接口一致；失败时器件可能已经接受了部分数据。
 *       EEPROM分页和内部写入完成等待由器件驱动处理，本接口完成一次总线事务后释放锁。
 */
uint8_t BSP_I2c2MemWrite(uint8_t deviceAddress, uint8_t registerAddress,
                        const uint8_t *data, uint16_t size);

/**
 * @brief 持锁探测器件是否应答，返回1应答成功、0未应答或操作失败。
 * @param deviceAddress 7位地址，不提前左移。
 * @note 仅供运行中的任务调用；一次探测、HAL超时10ms，完成立即释放锁。
 *       EEPROM写入后如需重试，应在每次调用之间用vTaskDelay让出CPU。
 */
uint8_t BSP_I2c2IsDeviceReady(uint8_t deviceAddress);

#endif /* BSP_I2C2_H */
