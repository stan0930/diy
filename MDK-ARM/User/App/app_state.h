#ifndef APP_STATE_H
#define APP_STATE_H

#include <stdint.h>
#include "drv_ds3231m.h"
#include "app_adc.h"

// ADC任务发布的一组测量，包含原始值和独立有效性，未确认参数时温度数值不可用
typedef struct
{
    uint16_t raw[APP_ADC_CHANNEL_COUNT]; // 电流、板温、液温、电源，单位ADC码0~4095
    int32_t boardTemperatureCentiC;     // 加热板温度，只有boardStatus为VALID时有效
    int32_t liquidTemperatureCentiC;    // 水温，只有liquidStatus为VALID时有效
    AppNtcStatus_t boardStatus;
    AppNtcStatus_t liquidStatus;
    uint8_t online;                     // 1完成有效采样，0采样失败或尚未采样
} AppAdcMeasurements_t;

// 系统运行状态，由后续的业务控制模块决定何时切换
typedef enum
{
    APP_RUN_IDLE = 0, // 待机
    APP_RUN_RUNNING,  // 运行
    APP_RUN_PAUSED,   // 暂停
    APP_RUN_FAULT     // 故障
} AppRunState_t;

// UI当前选中的设置项，按键模块修改，显示模块读取
typedef enum
{
    APP_UI_FOCUS_TEMPERATURE = 0, // 目标温度
    APP_UI_FOCUS_SPEED,           // 目标转速
    APP_UI_FOCUS_DURATION         // 目标运行时长
} AppUiFocus_t;

// 全系统共享状态的数据格式，唯一的实际状态实例保存在app_state.c中
typedef struct
{
    int32_t targetTemperatureCentiC; // 目标温度，单位0.01℃，例如2500表示25.00℃
    uint32_t targetSpeedRpm;         // 目标转速，单位rpm
    uint32_t targetDurationSeconds;  // 目标运行时长，单位秒
    int32_t actualTemperatureCentiC; // 实时温度，单位0.01℃；初值0不代表已完成采样
    uint32_t actualSpeedRpm;         // 实时转速，单位rpm
    uint32_t remainingSeconds;       // 剩余运行时长，单位秒
    AppRunState_t runState;          // 系统运行状态
    AppUiFocus_t uiFocus;            // 当前选中的UI设置项
    uint32_t deviceId[3];            // 芯片96位UID，初始化后只读
    Ds3231mDateTime_t dateTime;      // DS3231M日历，只有rtcTimeValid为1时可作为当前时间
    uint8_t rtcOnline;               // 1：最近一次时间读取成功；0：通信或日期编码异常
    uint8_t rtcTimeValid;            // 1：时间已校准且可信；0：曾停振、掉线或校时失败
    AppAdcMeasurements_t adc;        // ADC快照；actualTemperatureCentiC对应有效液温
} AppState_t;

/**
 * @brief 初始化唯一状态实例和互斥锁，在创建业务任务前调用。
 * @return 1：成功；0：调用时机错误、UID读取失败或互斥锁创建失败。
 * @note 仅允许在调度器启动前调用；重复成功调用不清空已有状态。
 *       数值初值为0，运行状态为待机，UI焦点为温度。
 */
uint8_t App_StateInit(void);

/**
 * @brief 获取同一时刻的完整状态，供显示、通信、控制和存储任务读取。
 * @param snapshot 接收状态快照的结构体地址，失败时保持其原有内容。
 * @return 1：读取成功；0：参数错误、未初始化、调用环境错误或取锁超时。
 * @note 以下读写接口仅供运行中的任务调用，不在中断或暂停调度器时调用。
 *       最多等待20ms取锁，实际等待时间按FreeRTOS tick取整。
 *       快照只作为本次处理的输入，模块每次需要状态时重新读取。
 */
uint8_t App_StateGetSnapshot(AppState_t *snapshot);

/**
 * @brief 设置目标温度，只更新目标温度字段。
 * @param temperatureCentiC 温度，单位0.01℃，实际允许范围由业务模块校验。
 * @return 1：成功；0：未初始化、调用环境错误或取锁超时。
 */
uint8_t App_StateSetTargetTemperature(int32_t temperatureCentiC);

/**
 * @brief 设置目标转速，只更新目标转速字段。
 * @param speedRpm 转速，单位rpm，实际允许范围由业务模块校验。
 * @return 1：成功；0：未初始化、调用环境错误或取锁超时。
 */
uint8_t App_StateSetTargetSpeed(uint32_t speedRpm);

/**
 * @brief 设置目标运行时长，剩余时长由运行控制模块另行更新。
 * @param durationSeconds 目标时长，单位秒；0的业务含义由后续控制模块定义。
 * @return 1：成功；0：未初始化、调用环境错误或取锁超时。
 */
uint8_t App_StateSetTargetDuration(uint32_t durationSeconds);

/**
 * @brief 发布传感器处理后的实时温度，供其他任务读取。
 * @param temperatureCentiC 实时温度，单位0.01℃。
 * @return 1：成功；0：未初始化、调用环境错误或取锁超时。
 */
uint8_t App_StateSetActualTemperature(int32_t temperatureCentiC);

/**
 * @brief 发布编码器计算后的实时转速，供其他任务读取。
 * @param speedRpm 实时转速，单位rpm。
 * @return 1：成功；0：未初始化、调用环境错误或取锁超时。
 */
uint8_t App_StateSetActualSpeed(uint32_t speedRpm);

/**
 * @brief 更新剩余运行时长，由运行控制任务调用。
 * @param remainingSeconds 剩余时长，单位秒。
 * @return 1：成功；0：未初始化、调用环境错误或取锁超时。
 */
uint8_t App_StateSetRemainingDuration(uint32_t remainingSeconds);

/**
 * @brief 保存系统运行状态，供业务任务协调使用。
 * @param runState 待机、运行、暂停或故障。
 * @return 1：成功；0：枚举值无效、调用环境错误或取锁失败。
 * @note 此接口只保存状态，执行器控制和状态切换条件由业务模块实现。
 */
uint8_t App_StateSetRunState(AppRunState_t runState);

/**
 * @brief 更新UI选中的设置项。
 * @param uiFocus 温度、转速或时长设置项。
 * @return 1：成功；0：枚举值无效、调用环境错误或取锁失败。
 */
uint8_t App_StateSetUiFocus(AppUiFocus_t uiFocus);

/**
 * @brief KEY1循环切换温度、转速和时长焦点，在同一次持锁期间完成。
 * @return 1：成功；0：取锁失败。
 */
uint8_t App_StateNextFocus(void);

/**
 * @brief KEY2/KEY3调整当前焦点，读取、加减和写回由同一把锁保护。
 * @param steps 只接受1、5、-1、-5，分别对应短按和长按的加减步长。
 * @return 1：完成调整；0：参数错误、取锁失败或超过整数可表示范围。
 * @note 温度单位为℃，转速rpm，时长秒；转速和时长减到0后保持0。
 */
uint8_t App_StateAdjustFocus(int32_t steps);

/**
 * @brief KEY4短按在空闲和运行之间切换，启动时将目标时长复制到剩余时长。
 * @return 1：成功；0：取锁失败或当前为暂停、故障状态。
 * @note 只更新状态，不启动电机、加热或倒计时。
 */
uint8_t App_StateToggleRunning(void);

/**
 * @brief KEY4长按清零目标参数和剩余时长，焦点回温度，非故障时回空闲。
 * @return 1：成功；0：取锁失败。
 * @note 保留实时温度、实时转速、UID以及已有故障状态。
 */
uint8_t App_StateClearSettings(void);

/**
 * @brief 上电恢复三个目标设置，一次持锁全部写入，1成功、0失败。
 * @note 由持久化任务在开放UI前调用，单位依次为0.01℃、rpm、秒。
 *       保留运行状态、实时值、剩余时长、焦点和UID，上电不会自动运行。
 */
uint8_t App_StateRestoreTargets(int32_t temperatureCentiC, uint32_t speedRpm,
                                uint32_t durationSeconds);

/**
 * @brief RTC任务原子发布日期、在线状态和有效标志，返回1成功、0失败。
 * @param time 在线时为有效日历地址；离线时可为NULL并保留上次日期供诊断。
 * @param online 1在线、0离线；valid为1表示已校准，离线时valid必须为0。
 */
uint8_t App_StatePublishRtc(const Ds3231mDateTime_t *time, uint8_t online, uint8_t valid);

/** @brief 原子发布ADC测量，有效液温同步到实时温度；1成功、0参数或取锁失败。 */
uint8_t App_StatePublishAdc(const AppAdcMeasurements_t *measurements);

#endif /* APP_STATE_H */
