#ifndef APP_PREFERENCES_H
#define APP_PREFERENCES_H

#include <stdint.h>

#define APP_PREFERENCES_SAVE_DELAY_MS 1000U // 最后一次设置变化后安静1秒再写

// 仅为持久化诊断状态，不是系统运行状态；可在Keil Watch查看
typedef enum
{
    APP_PREFS_STARTING = 0, // 尚未完成上电恢复
    APP_PREFS_DEFAULTS,     // 没有Magic/Version/CRC均有效的记录，采用当前默认值
    APP_PREFS_RESTORED,     // 已从EEPROM恢复
    APP_PREFS_SAVED,        // 最近一次保存并读回校验成功
    APP_PREFS_IO_ERROR,     // EEPROM读写失败
    APP_PREFS_STATE_ERROR   // 状态中心恢复失败
} AppPreferencesStatus_t;

extern volatile AppPreferencesStatus_t g_preferencesStatus;
extern volatile uint32_t g_preferencesSaveCount; // 本次上电成功提交次数，不含分页写次数

/**
 * @brief 启动前创建持久化任务，1成功、0失败，可重复调用。
 * @note 先完成App_StateInit和BSP_I2c2Init；EEPROM操作在调度器运行后执行。
 *       EEPROM的0x00~0x3F由本模块独占，不与其他数据共用。
 */
uint8_t App_PreferencesInit(void);

/**
 * @brief 查询上电恢复流程是否结束，1结束、0尚未结束。
 * @note 启动读取失败也会结束等待、采用默认值，具体结果查看g_preferencesStatus。
 *       查询不阻塞、不调用RTOS接口；由UI任务在访问设置前检查。
 */
uint8_t App_PreferencesIsReady(void);

#endif /* APP_PREFERENCES_H */
