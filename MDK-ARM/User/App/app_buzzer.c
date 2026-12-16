#include "app_buzzer.h"
#include "bsp_buzzer.h"
#include "FreeRTOS.h"
#include "task.h"

// 任务通知标志：按位保存请求，两个标志可以同时存在，相同请求会合并
#define BUZZER_EVENT_KEY_BEEP      (1UL << 0U) /* 收到一次按键短鸣请求。 */
#define BUZZER_EVENT_ALARM_CHANGED (1UL << 1U) /* 报警开启或清除，需要重新检查状态。 */

#define BUZZER_TASK_STACK_WORDS 256U /* 栈深度单位为字，Cortex-M3 上为 1024 字节。 */
#define BUZZER_TASK_PRIORITY    (tskIDLE_PRIORITY + 3U)

static TaskHandle_t s_buzzerTaskHandle = NULL; /* 创建成功后由 FreeRTOS 填入句柄。 */
static uint8_t s_alarmEnabled = 0U;           /* 1：持续报警；0：允许按键短鸣。 */

/**
 * @brief 蜂鸣器任务，接收按键和报警请求，控制短鸣、持续鸣叫和静音。
 * @param argument 任务参数，当前未使用。
 * @note 报警优先于按键短鸣，等待期间让出 CPU，由其他任务运行。
 */
static void App_BuzzerTask(void *argument)
{
    uint32_t notificationEvents; // 保存本次收到的通知标志
    TickType_t notificationWaitTicks = portMAX_DELAY; // 初始一直等待通知
    TickType_t keyBeepDurationTicks = pdMS_TO_TICKS(APP_BUZZER_KEY_BEEP_MS); // 60ms转换为tick

    (void)argument; /* 此任务不使用创建时传入的参数。 */

    // 1.时长转换可能向下取整，保证短鸣至少持续1个tick
    if (keyBeepDurationTicks == 0U)
    {
        keyBeepDurationTicks = 1U;
    }

    for (;;)
    {
        notificationEvents = 0U;

        // 2.等待请求；收到通知提前唤醒，短鸣超时且没有通知时，事件值仍为0
        // 两种情况都需要更新声音，所以不根据返回值另作判断
        (void)xTaskNotifyWait(0U,                    // 开始等待时不清除已有通知
                              UINT32_MAX,            // 取出通知后清除所有标志
                              &notificationEvents,   // 保存取出的通知标志
                              notificationWaitTicks);// 最长等待时间，单位为tick

        // 3.进入临界区，防止其他任务在判断报警和更新输出之间改变报警状态
        // 临界区内只处理状态和寄存器，等待通知放在临界区外
        taskENTER_CRITICAL();
        if (s_alarmEnabled != 0U)
        {
            // 3.1 有故障：持续发声，等待后续的报警清除请求
            BSP_BuzzerSetActive(1U);
            notificationWaitTicks = portMAX_DELAY;
        }
        else if ((notificationEvents & BUZZER_EVENT_ALARM_CHANGED) != 0U)
        {
            // 3.2 报警已清除：静音，同一批通知中即使有按键请求也不补响
            BSP_BuzzerSetActive(0U);
            notificationWaitTicks = portMAX_DELAY;
        }
        else if ((notificationEvents & BUZZER_EVENT_KEY_BEEP) != 0U)
        {
            // 3.3 有按键请求：发声并等待60ms，再收到按键请求会重新计时
            BSP_BuzzerSetActive(1U);
            notificationWaitTicks = keyBeepDurationTicks;
        }
        else
        {
            // 3.4 没有新通知，说明短鸣超时：静音，等待下一次请求
            BSP_BuzzerSetActive(0U);
            notificationWaitTicks = portMAX_DELAY;
        }
        taskEXIT_CRITICAL(); // 4.退出临界区，允许其他任务更新报警状态
    }
}

/**
 * @brief 初始化蜂鸣器并创建任务，在 MX_TIM1_Init 后、调度器启动前调用。
 * @return 1：成功；0：调用时机错误、硬件初始化失败或任务创建失败。
 */
uint8_t App_BuzzerInit(void)
{
    BaseType_t taskCreateResult;

    // 1.检查调用环境：IPSR非0表示在中断中；调度器必须尚未启动
    // xTaskGetSchedulerState 可以在 vTaskStartScheduler 之前调用
    if ((__get_IPSR() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        return 0U;
    }
    // 2.任务句柄已存在，说明初始化完成，直接返回成功
    if (s_buzzerTaskHandle != NULL)
    {
        return 1U;
    }
    // 3.启动蜂鸣器PWM，初始占空比为0，保持静音
    if (BSP_BuzzerInit() == 0U)
    {
        return 0U;
    }

    // 4.创建任务：调度器启动前允许分配任务资源，任务函数将在启动后执行
    taskCreateResult = xTaskCreate(App_BuzzerTask,         // 任务函数
                                   "Buzzer",              // Keil调试时显示的任务名
                                   BUZZER_TASK_STACK_WORDS,// 栈深度256字，即1024字节
                                   NULL,                  // 不传入任务参数
                                   BUZZER_TASK_PRIORITY,  // 任务优先级为3
                                   &s_buzzerTaskHandle);  // 保存任务句柄，供发送通知使用
    if (taskCreateResult != pdPASS)
    {
        return 0U;
    }

    return 1U;
}

/**
 * @brief 请求一次按键短鸣，发送通知后立即返回。
 * @return 1：请求已接收；0：调用环境错误、未初始化或报警正在占用。
 * @note 多个尚未处理的短鸣请求会合并，不逐个排队播放。
 */
uint8_t App_BuzzerKeyBeep(void)
{
    uint8_t requestAccepted = 0U;

    // 1.检查当前处于任务中、蜂鸣器已初始化、调度器正在运行
    if ((__get_IPSR() != 0U) || (s_buzzerTaskHandle == NULL) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING))
    {
        return 0U;
    }

    // 2.保护报警状态，防止检查后又被其他任务开启报警
    taskENTER_CRITICAL();
    if (s_alarmEnabled == 0U)
    {
        // 3.给蜂鸣器任务发送按键通知，eSetBits表示合入标志位，保留其他标志
        if (xTaskNotify(s_buzzerTaskHandle, BUZZER_EVENT_KEY_BEEP, eSetBits) == pdPASS)
        {
            requestAccepted = 1U;
        }
    }
    taskEXIT_CRITICAL();
    return requestAccepted; // 4.对外统一返回1成功、0失败
}

/**
 * @brief 设置故障报警状态，通知蜂鸣器任务更新声音。
 * @param active 1：开启持续报警；0：清除报警。
 * @return 1：请求已接收；0：参数或调用环境错误、尚未初始化。
 * @note 连续设置时以最新状态为准，通知用于唤醒任务重新检查状态。
 */
uint8_t App_BuzzerSetAlarm(uint8_t active)
{
    uint8_t requestAccepted = 0U;

    // 1.检查参数和调用环境，中断中不调用本接口
    if ((__get_IPSR() != 0U) || (active > 1U) || (s_buzzerTaskHandle == NULL) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING))
    {
        return 0U;
    }

    // 2.进入临界区，将状态更新和发送通知作为一个完整操作
    taskENTER_CRITICAL();
    s_alarmEnabled = active; // 保存最新报警状态，1开启、0清除
    // 3.通知蜂鸣器任务重新检查报警状态，eSetBits保留已有的按键通知
    if (xTaskNotify(s_buzzerTaskHandle, BUZZER_EVENT_ALARM_CHANGED, eSetBits) == pdPASS)
    {
        requestAccepted = 1U;
    }
    taskEXIT_CRITICAL();
    return requestAccepted;
}
