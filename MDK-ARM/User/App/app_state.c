#include "app_state.h"
#include "bsp_device_id.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#define APP_STATE_LOCK_TIMEOUT_MS 20U // 取锁最多等待20ms，超时交给调用者处理

// 唯一的共享状态，只能通过本文件提供的接口读写
static AppState_t s_appState;
static SemaphoreHandle_t s_stateMutex = NULL; // 保护整个结构体，支持优先级继承

/**
 * @brief 在运行中的任务里获取状态互斥锁，供本模块读写函数共用。
 * @return 1：持锁成功；0：调用环境错误、未初始化或等待超时。
 */
static uint8_t App_StateLock(void)
{
    TickType_t waitTicks = pdMS_TO_TICKS(APP_STATE_LOCK_TIMEOUT_MS);

    // 1.互斥锁只能在任务中使用，运行前、调度器暂停时和中断中直接返回失败
    if ((__get_IPSR() != 0U) || (s_stateMutex == NULL) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING))
    {
        return 0U;
    }

    // 2.避免tick频率较低时毫秒换算为0，至少允许等待1个tick
    if (waitTicks == 0U)
    {
        waitTicks = 1U;
    }

    // 3.尝试取得互斥锁；等待时当前任务阻塞，让出CPU
    if (xSemaphoreTake(s_stateMutex, waitTicks) != pdTRUE)
    {
        return 0U;
    }

    return 1U;
}

/**
 * @brief 创建状态互斥锁并读取设备UID，调度器启动前执行一次。
 * @return 1：成功；0：调用环境错误或初始化失败。
 */
uint8_t App_StateInit(void)
{
    // 1.只在启动阶段初始化，避免运行中重建互斥锁或清空共享状态
    if ((__get_IPSR() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        return 0U;
    }

    // 2.已有互斥锁说明初始化完成，重复调用直接返回成功
    if (s_stateMutex != NULL)
    {
        return 1U;
    }

    // 3.静态结构体数值初始为0，显式指定待机状态和温度焦点
    s_appState.runState = APP_RUN_IDLE;
    s_appState.uiFocus = APP_UI_FOCUS_TEMPERATURE;
    if (BSP_DeviceIdRead(s_appState.deviceId) == 0U)
    {
        return 0U;
    }

    // 4.创建互斥锁允许在vTaskStartScheduler之前调用，此时不执行取锁等待
    s_stateMutex = xSemaphoreCreateMutex();
    if (s_stateMutex == NULL)
    {
        return 0U;
    }

    return 1U;
}

/**
 * @brief 持锁复制完整状态，复制结束立即释放锁。
 * @param snapshot 接收状态的输出地址。
 * @return 1：成功；0：参数错误或取锁失败。
 */
uint8_t App_StateGetSnapshot(AppState_t *snapshot)
{
    // 1.先检查输出地址，获取失败时不改写调用者的数据
    if ((snapshot == NULL) || (App_StateLock() == 0U))
    {
        return 0U;
    }

    // 2.复制期间其他任务不能写入，保证读到的所有字段属于同一时刻
    *snapshot = s_appState;
    (void)xSemaphoreGive(s_stateMutex); // 3.释放互斥锁，允许其他任务访问
    return 1U;
}

/** @brief 在同一次持锁期间恢复目标设置，返回1成功、0失败。 */
uint8_t App_StateRestoreTargets(int32_t temperatureCentiC, uint32_t speedRpm,
                                uint32_t durationSeconds)
{
    if (App_StateLock() == 0U)
    {
        return 0U;
    }
    s_appState.targetTemperatureCentiC = temperatureCentiC;
    s_appState.targetSpeedRpm = speedRpm;
    s_appState.targetDurationSeconds = durationSeconds;
    (void)xSemaphoreGive(s_stateMutex);
    return 1U;
}

/** @brief 发布RTC采样，和其他状态共用状态中心互斥量，不在持锁期间访问I2C。 */
uint8_t App_StatePublishRtc(const Ds3231mDateTime_t *time, uint8_t online, uint8_t valid)
{
    if ((online > 1U) || (valid > 1U) || ((online == 0U) && (valid != 0U)))
    {
        return 0U;
    }
    if ((online != 0U) && (DS3231M_ValidateTime(time) == 0U))
    {
        return 0U;
    }
    if (App_StateLock() == 0U)
    {
        return 0U;
    }
    if (online != 0U)
    {
        s_appState.dateTime = *time;
    }
    s_appState.rtcOnline = online;
    s_appState.rtcTimeValid = valid;
    (void)xSemaphoreGive(s_stateMutex);
    return 1U;
}

/** @brief 同一把状态锁内更新原始值、测量状态和有效液温，不在持锁时做计算。 */
uint8_t App_StatePublishAdc(const AppAdcMeasurements_t *measurements)
{
    uint8_t channel;

    if ((measurements == NULL) || (measurements->online > 1U) ||
        ((unsigned int)measurements->boardStatus > APP_NTC_INVALID) ||
        ((unsigned int)measurements->liquidStatus > APP_NTC_INVALID))
    {
        return 0U;
    }
    for (channel = 0U; channel < APP_ADC_CHANNEL_COUNT; channel++)
    {
        if (measurements->raw[channel] > 4095U)
        {
            return 0U;
        }
    }
    if (App_StateLock() == 0U)
    {
        return 0U;
    }
    s_appState.adc = *measurements;
    if ((measurements->online != 0U) && (measurements->liquidStatus == APP_NTC_VALID))
    {
        s_appState.actualTemperatureCentiC = measurements->liquidTemperatureCentiC;
    }
    (void)xSemaphoreGive(s_stateMutex);
    return 1U;
}

/**
 * @brief 更新目标温度，持锁期间只修改该字段，避免覆盖其他任务的数据。
 * @param temperatureCentiC 温度，单位0.01℃。
 * @return 1：成功；0：取锁失败。
 */
uint8_t App_StateSetTargetTemperature(int32_t temperatureCentiC)
{
    if (App_StateLock() == 0U) // 1.取得状态锁
    {
        return 0U;
    }

    s_appState.targetTemperatureCentiC = temperatureCentiC; // 2.更新指定字段
    (void)xSemaphoreGive(s_stateMutex); // 3.释放状态锁
    return 1U;
}

/**
 * @brief 更新目标转速，不改写实时转速和其他设置。
 * @param speedRpm 转速，单位rpm。
 * @return 1：成功；0：取锁失败。
 */
uint8_t App_StateSetTargetSpeed(uint32_t speedRpm)
{
    if (App_StateLock() == 0U) // 1.取得状态锁
    {
        return 0U;
    }

    s_appState.targetSpeedRpm = speedRpm; // 2.更新目标转速
    (void)xSemaphoreGive(s_stateMutex); // 3.释放状态锁
    return 1U;
}

/**
 * @brief 更新用户设置的目标时长。
 * @param durationSeconds 运行时长，单位秒。
 * @return 1：成功；0：取锁失败。
 */
uint8_t App_StateSetTargetDuration(uint32_t durationSeconds)
{
    if (App_StateLock() == 0U) // 1.取得状态锁
    {
        return 0U;
    }

    s_appState.targetDurationSeconds = durationSeconds; // 2.更新目标时长
    (void)xSemaphoreGive(s_stateMutex); // 3.释放状态锁
    return 1U;
}

/**
 * @brief 更新实时温度，供温度采集任务发布测量结果。
 * @param temperatureCentiC 实时温度，单位0.01℃。
 * @return 1：成功；0：取锁失败。
 */
uint8_t App_StateSetActualTemperature(int32_t temperatureCentiC)
{
    if (App_StateLock() == 0U) // 1.取得状态锁
    {
        return 0U;
    }

    s_appState.actualTemperatureCentiC = temperatureCentiC; // 2.更新实时温度
    (void)xSemaphoreGive(s_stateMutex); // 3.释放状态锁
    return 1U;
}

/**
 * @brief 更新实时转速，供电机测速任务发布测量结果。
 * @param speedRpm 实时转速，单位rpm。
 * @return 1：成功；0：取锁失败。
 */
uint8_t App_StateSetActualSpeed(uint32_t speedRpm)
{
    if (App_StateLock() == 0U) // 1.取得状态锁
    {
        return 0U;
    }

    s_appState.actualSpeedRpm = speedRpm; // 2.更新实时转速
    (void)xSemaphoreGive(s_stateMutex); // 3.释放状态锁
    return 1U;
}

/**
 * @brief 更新当前运行剩余时长。
 * @param remainingSeconds 剩余时长，单位秒。
 * @return 1：成功；0：取锁失败。
 */
uint8_t App_StateSetRemainingDuration(uint32_t remainingSeconds)
{
    if (App_StateLock() == 0U) // 1.取得状态锁
    {
        return 0U;
    }

    s_appState.remainingSeconds = remainingSeconds; // 2.更新剩余时长
    (void)xSemaphoreGive(s_stateMutex); // 3.释放状态锁
    return 1U;
}

/**
 * @brief 保存业务任务决定的运行状态，检查枚举值后更新。
 * @param runState 待机、运行、暂停或故障。
 * @return 1：成功；0：参数错误或取锁失败。
 */
uint8_t App_StateSetRunState(AppRunState_t runState)
{
    // 1.仅接受定义的四种运行状态，非法值不写入状态中心
    if ((runState != APP_RUN_IDLE) && (runState != APP_RUN_RUNNING) &&
        (runState != APP_RUN_PAUSED) && (runState != APP_RUN_FAULT))
    {
        return 0U;
    }
    if (App_StateLock() == 0U) // 2.取得状态锁
    {
        return 0U;
    }

    s_appState.runState = runState; // 3.更新运行状态
    (void)xSemaphoreGive(s_stateMutex); // 4.释放状态锁
    return 1U;
}

/**
 * @brief 保存UI选中的设置项，检查枚举值后更新。
 * @param uiFocus 温度、转速或时长。
 * @return 1：成功；0：参数错误或取锁失败。
 */
uint8_t App_StateSetUiFocus(AppUiFocus_t uiFocus)
{
    // 1.只接受定义的三个焦点，避免显示任务收到未定义设置项
    if ((uiFocus != APP_UI_FOCUS_TEMPERATURE) &&
        (uiFocus != APP_UI_FOCUS_SPEED) && (uiFocus != APP_UI_FOCUS_DURATION))
    {
        return 0U;
    }
    if (App_StateLock() == 0U) // 2.取得状态锁
    {
        return 0U;
    }

    s_appState.uiFocus = uiFocus; // 3.更新UI焦点
    (void)xSemaphoreGive(s_stateMutex); // 4.释放状态锁
    return 1U;
}

/** @brief 切换设置焦点，返回1成功、0失败。 */
uint8_t App_StateNextFocus(void)
{
    if (App_StateLock() == 0U)
    {
        return 0U;
    }

    // 1.按温度、转速、时长的顺序循环，不向外暴露共享结构体
    switch (s_appState.uiFocus)
    {
        case APP_UI_FOCUS_TEMPERATURE:
            s_appState.uiFocus = APP_UI_FOCUS_SPEED;
            break;
        case APP_UI_FOCUS_SPEED:
            s_appState.uiFocus = APP_UI_FOCUS_DURATION;
            break;
        default:
            s_appState.uiFocus = APP_UI_FOCUS_TEMPERATURE;
            break;
    }

    (void)xSemaphoreGive(s_stateMutex); // 2.释放状态锁
    return 1U;
}

/** @brief 按焦点原子调整设置，steps为正表示增加，为负表示减少。 */
uint8_t App_StateAdjustFocus(int32_t steps)
{
    int64_t nextValue;
    uint8_t success = 1U;

    // 1.仅允许本次交互约定的步长，避免乘法溢出或错误调用
    if ((steps != 1) && (steps != 5) && (steps != -1) && (steps != -5))
    {
        return 0U;
    }
    if (App_StateLock() == 0U)
    {
        return 0U;
    }

    // 2.先用64位计算，避免32位整数在极值处回绕，不设置额外业务上限
    switch (s_appState.uiFocus)
    {
        case APP_UI_FOCUS_TEMPERATURE:
            nextValue = (int64_t)s_appState.targetTemperatureCentiC + (int64_t)steps * 100;
            if ((nextValue < INT32_MIN) || (nextValue > INT32_MAX))
            {
                success = 0U;
            }
            else
            {
                s_appState.targetTemperatureCentiC = (int32_t)nextValue;
            }
            break;

        case APP_UI_FOCUS_SPEED:
            nextValue = (int64_t)s_appState.targetSpeedRpm + steps;
            if (nextValue < 0)
            {
                nextValue = 0; // 转速减到0后保持0
            }
            if (nextValue > UINT32_MAX)
            {
                success = 0U;
            }
            else
            {
                s_appState.targetSpeedRpm = (uint32_t)nextValue;
            }
            break;

        case APP_UI_FOCUS_DURATION:
            nextValue = (int64_t)s_appState.targetDurationSeconds + steps;
            if (nextValue < 0)
            {
                nextValue = 0; // 时长减到0后保持0
            }
            if (nextValue > UINT32_MAX)
            {
                success = 0U;
            }
            else
            {
                s_appState.targetDurationSeconds = (uint32_t)nextValue;
            }
            break;

        default:
            success = 0U;
            break;
    }

    (void)xSemaphoreGive(s_stateMutex); // 3.完成写回后释放锁
    return success;
}

/** @brief 切换空闲/运行，故障和暂停状态不响应此操作。 */
uint8_t App_StateToggleRunning(void)
{
    uint8_t success = 1U;

    if (App_StateLock() == 0U)
    {
        return 0U;
    }

    // 同一次持锁更新运行状态和初始剩余时长，其他任务不会读到一半结果
    if (s_appState.runState == APP_RUN_IDLE)
    {
        s_appState.remainingSeconds = s_appState.targetDurationSeconds;
        s_appState.runState = APP_RUN_RUNNING;
    }
    else if (s_appState.runState == APP_RUN_RUNNING)
    {
        s_appState.runState = APP_RUN_IDLE;
    }
    else
    {
        success = 0U;
    }

    (void)xSemaphoreGive(s_stateMutex);
    return success;
}

/** @brief 清空用户设置，保留实时测量、UID和故障状态。 */
uint8_t App_StateClearSettings(void)
{
    if (App_StateLock() == 0U)
    {
        return 0U;
    }

    // 1.只清除设置值和剩余时长，实时测量由采集任务继续维护
    s_appState.targetTemperatureCentiC = 0;
    s_appState.targetSpeedRpm = 0U;
    s_appState.targetDurationSeconds = 0U;
    s_appState.remainingSeconds = 0U;
    s_appState.uiFocus = APP_UI_FOCUS_TEMPERATURE;
    if (s_appState.runState != APP_RUN_FAULT)
    {
        s_appState.runState = APP_RUN_IDLE;
    }

    (void)xSemaphoreGive(s_stateMutex); // 2.全部完成后释放状态锁
    return 1U;
}
