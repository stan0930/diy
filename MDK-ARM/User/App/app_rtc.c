#include "app_rtc.h"
#include "app_state.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#define RTC_NOTIFY_SECOND  (1UL << 0U)
#define RTC_NOTIFY_SET     (1UL << 1U)
#define RTC_POLL_MS 1100U // 中断缺失时仍轮询，不能以中断次数代替真实日历

static TaskHandle_t s_rtcTask = NULL;
static QueueHandle_t s_setTimeQueue = NULL;

volatile AppRtcStatus_t g_rtcStatus = APP_RTC_STARTING;
volatile uint32_t g_rtcSecondInterrupts = 0U;

/** @brief 单一RTC任务拥有芯片时间读写，其他任务通过队列提交校时。 */
static void Rtc_Task(void *argument)
{
    Ds3231mDateTime_t time;
    Ds3231mDateTime_t request;
    uint8_t initialized = 0U;
    uint8_t valid;
    uint8_t setFailed = 0U;
    uint32_t notifications;

    (void)argument;
    for (;;)
    {
        // 1.芯片离线时定期重新探测；Init只配置1Hz输出，不写日期、不清OSF
        if (initialized == 0U)
        {
            initialized = DS3231M_Init();
        }
        if (initialized != 0U)
        {
            // 2.队列接收使用0等待，收到校时通知后由本任务执行整次操作
            if (xQueueReceive(s_setTimeQueue, &request, 0U) == pdPASS)
            {
                if (DS3231M_SetTime(&request) == 0U)
                {
                    setFailed = 1U;
                }
                else
                {
                    setFailed = 0U;
                }
            }
            if (DS3231M_ReadTime(&time, &valid) == 1U)
            {
                if (setFailed != 0U)
                {
                    valid = 0U;
                    g_rtcStatus = APP_RTC_SET_FAILED;
                }
                else if (valid == 0U)
                {
                    g_rtcStatus = APP_RTC_NEEDS_SETTING;
                }
                else
                {
                    g_rtcStatus = APP_RTC_VALID;
                }
                (void)App_StatePublishRtc(&time, 1U, valid);
            }
            else
            {
                initialized = 0U;
            }
        }
        if (initialized == 0U)
        {
            g_rtcStatus = APP_RTC_OFFLINE;
            (void)App_StatePublishRtc(NULL, 0U, 0U);
        }

        // 3.收到1Hz下降沿或校时请求后唤醒；未收到也在1100ms后主动读取
        (void)xTaskNotifyWait(0U, UINT32_MAX, &notifications, pdMS_TO_TICKS(RTC_POLL_MS));
    }
}

/** @brief 启动前创建资源，I2C和状态取锁均在调度器启动后的RTC任务内进行。 */
uint8_t App_RtcInit(void)
{
    if ((__get_IPSR() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        return 0U;
    }
    if (s_setTimeQueue == NULL)
    {
        // 队列创建允许在调度器启动前调用，复制整条日期，避免传入局部变量失效
        s_setTimeQueue = xQueueCreate(1U, sizeof(Ds3231mDateTime_t));
        if (s_setTimeQueue == NULL)
        {
            return 0U;
        }
    }
    if (s_rtcTask == NULL)
    {
        if (xTaskCreate(Rtc_Task, "RTC", 384U, NULL,
                        tskIDLE_PRIORITY + 1U, &s_rtcTask) != pdPASS)
        {
            return 0U;
        }
    }
    return 1U;
}

/** @brief 将合法日期复制到队列，再通知RTC任务处理，返回1接收、0失败。 */
uint8_t App_RtcRequestSetTime(const Ds3231mDateTime_t *time)
{
    if ((__get_IPSR() != 0U) || (s_rtcTask == NULL) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) ||
        (DS3231M_ValidateTime(time) == 0U))
    {
        return 0U;
    }
    if (xQueueSend(s_setTimeQueue, time, 0U) != pdPASS)
    {
        return 0U;
    }
    (void)xTaskNotify(s_rtcTask, RTC_NOTIFY_SET, eSetBits);
    return 1U;
}

/** @brief 仅由PC12的中断入口调用，守卫调度器启动前可能到达的边沿。 */
void App_RtcSecondFromISR(void)
{
    BaseType_t higherPriorityTaskWoken = pdFALSE;

    if ((__get_IPSR() == 0U) || (s_rtcTask == NULL) ||
        (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED))
    {
        return;
    }
    // PC12的NVIC优先级是5，允许调用FromISR；不得从优先级0的故障中断调用
    g_rtcSecondInterrupts++;
    (void)xTaskNotifyFromISR(s_rtcTask, RTC_NOTIFY_SECOND, eSetBits, &higherPriorityTaskWoken);
    portYIELD_FROM_ISR(higherPriorityTaskWoken);
}
