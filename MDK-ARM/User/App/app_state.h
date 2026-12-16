#ifndef APP_STATE_H
#define APP_STATE_H

#include <stdint.h>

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

#endif /* APP_STATE_H */
