#ifndef DRV_M24C02_H
#define DRV_M24C02_H

#include <stdint.h>

#define M24C02_CAPACITY_BYTES 256U // 2Kbit，即256字节
#define M24C02_PAGE_BYTES      16U // ST M24C02每页16字节

/**
 * @brief 读取M24C02，1成功、0失败，失败时输出缓冲区可能含部分数据。
 * @param address 字节地址0~255；data不能为空；size不能为0或越过容量。
 * @note 仅供普通任务调用，须先完成BSP_I2c2Init并启动调度器。
 */
uint8_t M24C02_Read(uint16_t address, uint8_t *data, uint16_t size);

/**
 * @brief 自动按16字节页边界拆分写入，1成功、0失败。
 * @param address 字节地址0~255；data不能为空；size不能为0或越过容量。
 * @note 写入失败可能已改变部分字节；本驱动不保证多页记录的原子性。
 *       每页写后等待应答，等待期间不占有I2C2互斥量。
 */
uint8_t M24C02_Write(uint16_t address, const uint8_t *data, uint16_t size);

#endif /* DRV_M24C02_H */
