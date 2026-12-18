#include "app_ui.h"
#include "app_key.h"
#include "app_view.h"
#include "app_state.h"
#include "app_preferences.h"
#include "app_buzzer.h"
#include "bsp_key.h"
#include "bsp_oled.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>
#include <string.h>

#define APP_KEY_STACK_WORDS 256U
#define APP_DISPLAY_STACK_WORDS 768U
#define APP_DISPLAY_PERIOD_MS 50U
#define APP_FOCUS_BLINK_MS 500U // 选中的目标值显示500ms，再隐藏500ms
#define APP_OLED_RETRY_MS 2000U

static TaskHandle_t s_keyTaskHandle = NULL;
static TaskHandle_t s_displayTaskHandle = NULL;

/**
 * @brief 将物理按键事件转换为状态中心操作，1成功、0未处理或失败。
 * @param keyNumber 原理图编号1~4，event为短按或长按。
 */
static uint8_t App_UiHandleKey(uint8_t keyNumber, AppKeyEvent_t event)
{
    int32_t steps = 1;

    if (event == APP_KEY_EVENT_LONG)
    {
        steps = 5;
    }
    switch (keyNumber)
    {
        case 1U:
            // KEY1只处理短按，不分配长按功能
            if (event == APP_KEY_EVENT_SHORT)
            {
                return App_StateNextFocus();
            }
            return 0U;
        case 2U:
            return App_StateAdjustFocus(steps); // KEY2短按+1，长按连续+5
        case 3U:
            return App_StateAdjustFocus(-steps); // KEY3短按-1，长按连续-5
        case 4U:
            if (event == APP_KEY_EVENT_LONG)
            {
                return App_StateClearSettings(); // KEY4长按只清空一次
            }
            return App_StateToggleRunning(); // KEY4短按切换空闲和运行
        default:
            return 0U;
    }
}

/** @brief 每10ms扫描四个按键，消抖后修改状态，任务内不打印或刷新OLED。 */
static void App_UiKeyTask(void *argument)
{
    AppKeyTracker_t keys[BSP_KEY_COUNT];
    AppKeyEvent_t event;
    TickType_t lastWakeTick;
    uint8_t keyIndex;

    (void)argument;
    // 上电先恢复偏好设置，再接受按键，防止EEPROM旧设置覆盖用户刚输入的新值
    while (App_PreferencesIsReady() == 0U)
    {
        vTaskDelay(pdMS_TO_TICKS(10U));
    }
    // 1.KEY2和KEY3允许长按重复，KEY1和KEY4长按只生成一次事件
    for (keyIndex = 0U; keyIndex < BSP_KEY_COUNT; keyIndex++)
    {
        (void)App_KeyTrackerInit(&keys[keyIndex],
                                 (keyIndex == 1U) || (keyIndex == 2U));
    }
    // 恢复等待可能耗时数百毫秒，从此刻建立扫描节拍，避免补跑过期扫描
    lastWakeTick = xTaskGetTickCount();

    for (;;)
    {
        // 2.先延时到下一次扫描周期，固定周期让消抖和长按计数有确定单位
        vTaskDelayUntil(&lastWakeTick, pdMS_TO_TICKS(APP_KEY_SCAN_MS));
        for (keyIndex = 0U; keyIndex < BSP_KEY_COUNT; keyIndex++)
        {
            event = App_KeyUpdate(&keys[keyIndex], BSP_KeyIsPressed(keyIndex + 1U));
            if (event == APP_KEY_EVENT_NONE)
            {
                continue;
            }
            if (App_UiHandleKey(keyIndex + 1U, event) == 1U)
            {
                // 3.有效操作后给出短鸣反馈，报警期间蜂鸣器会拒绝短鸣
                (void)App_BuzzerKeyBeep();
            }
        }
    }
}

/**
 * @brief 在串口输出同一份显示快照，含完整UID。
 * @param state 当前快照，clockText为同一快照生成的时钟文字，oledOnline表示屏幕状态。
 * @return 1：输出成功；0：串口输出失败。
 */
static uint8_t App_UiPrint(const AppState_t *state,
                           const char *clockText,
                           uint8_t oledOnline)
{
    // 串口始终输出完整数值，不跟随OLED闪烁，不因屏幕列宽而截断
    if (printf("[UI] STATE:%s FOCUS:%u | TEMP_0.01C SET:%ld ACT:%ld | RPM SET:%lu ACT:%lu\r\n",
                App_ViewRunName(state->runState), (unsigned int)state->uiFocus,
                (long)state->targetTemperatureCentiC, (long)state->actualTemperatureCentiC,
                (unsigned long)state->targetSpeedRpm, (unsigned long)state->actualSpeedRpm) < 0)
    {
        return 0U;
    }
    if (printf("[UI] SECONDS SET:%lu LEFT:%lu | UID:%08lX%08lX%08lX | OLED:%s\r\n",
                (unsigned long)state->targetDurationSeconds, (unsigned long)state->remainingSeconds,
                (unsigned long)state->deviceId[0], (unsigned long)state->deviceId[1],
                (unsigned long)state->deviceId[2], oledOnline ? "ONLINE" : "OFFLINE") < 0)
    {
        return 0U;
    }
    if (printf("[RTC] %s\r\n", clockText) < 0)
    {
        return 0U;
    }
    // 原始值顺序与ADC Rank一致，参数未确认时显示状态而非伪造温度
    if (printf("[ADC] ONLINE:%u RAW I:%u BOARD:%u LIQUID:%u VIN:%u | BOARD:%s %ld LIQUID:%s %ld (0.01C)\r\n",
                (unsigned int)state->adc.online,
                (unsigned int)state->adc.raw[APP_ADC_HEAT_CURRENT],
                (unsigned int)state->adc.raw[APP_ADC_BOARD_NTC],
                (unsigned int)state->adc.raw[APP_ADC_LIQUID_NTC],
                (unsigned int)state->adc.raw[APP_ADC_SUPPLY],
                App_AdcNtcStatusName(state->adc.boardStatus), (long)state->adc.boardTemperatureCentiC,
                App_AdcNtcStatusName(state->adc.liquidStatus), (long)state->adc.liquidTemperatureCentiC) < 0)
    {
        return 0U;
    }
    return 1U;
}

/** @brief 比较影响界面和串口的字段，避免结构体填充字节造成误判。 */
static uint8_t App_UiStateChanged(const AppState_t *current, const AppState_t *previous)
{
    return (current->targetTemperatureCentiC != previous->targetTemperatureCentiC) ||
           (current->actualTemperatureCentiC != previous->actualTemperatureCentiC) ||
           (current->targetSpeedRpm != previous->targetSpeedRpm) ||
           (current->actualSpeedRpm != previous->actualSpeedRpm) ||
           (current->targetDurationSeconds != previous->targetDurationSeconds) ||
           (current->remainingSeconds != previous->remainingSeconds) ||
           (current->runState != previous->runState) || (current->uiFocus != previous->uiFocus) ||
           (current->deviceId[0] != previous->deviceId[0]) ||
           (current->deviceId[1] != previous->deviceId[1]) ||
           (current->deviceId[2] != previous->deviceId[2]) ||
           (current->rtcOnline != previous->rtcOnline) ||
           (current->rtcTimeValid != previous->rtcTimeValid) ||
           (current->dateTime.year != previous->dateTime.year) ||
           (current->dateTime.month != previous->dateTime.month) ||
           (current->dateTime.day != previous->dateTime.day) ||
           (current->dateTime.hour != previous->dateTime.hour) ||
           (current->dateTime.minute != previous->dateTime.minute) ||
           (current->dateTime.second != previous->dateTime.second) ||
           (current->adc.online != previous->adc.online) ||
           (current->adc.boardStatus != previous->adc.boardStatus) ||
           (current->adc.liquidStatus != previous->adc.liquidStatus) ||
           (current->adc.boardTemperatureCentiC != previous->adc.boardTemperatureCentiC) ||
           (current->adc.liquidTemperatureCentiC != previous->adc.liquidTemperatureCentiC) ||
           (memcmp(current->adc.raw, previous->adc.raw, sizeof(current->adc.raw)) != 0);
}

/** @brief 每50ms检查画面，仅刷新变化行，目标值按系统tick每500ms交替显示和隐藏。 */
static void App_UiDisplayTask(void *argument)
{
    AppState_t snapshot;
    AppState_t consoleSnapshot = {0}; // 上次成功输出的快照，仅用于判断串口是否需要刷新
    char lines[APP_VIEW_ROWS][APP_VIEW_COLUMNS + 1U];
    char previousLines[APP_VIEW_ROWS][APP_VIEW_COLUMNS + 1U] = {{0}};
    uint8_t row;
    uint8_t oledOnline = 0U;
    uint8_t previousOnline = 0U;
    uint8_t consoleValid = 0U;
    uint8_t oledRowsValid = 0U;
    uint8_t focusVisible = 1U;
    AppUiFocus_t previousFocus = APP_UI_FOCUS_TEMPERATURE;
    TickType_t blinkStartTick = xTaskGetTickCount();
    TickType_t lastOledAttempt = xTaskGetTickCount() - pdMS_TO_TICKS(APP_OLED_RETRY_MS);
    TickType_t now;

    (void)argument;
    // 与按键任务使用同一恢复门槛，第一次显示的就是恢复后的状态
    while (App_PreferencesIsReady() == 0U)
    {
        vTaskDelay(pdMS_TO_TICKS(10U));
    }
    for (;;)
    {
        // 1.取快照后立即释放状态锁，OLED/I2C/printf都在状态锁外执行
        if (App_StateGetSnapshot(&snapshot) == 1U)
        {
            now = xTaskGetTickCount();
            if ((oledOnline == 0U) &&
                ((TickType_t)(now - lastOledAttempt) >= pdMS_TO_TICKS(APP_OLED_RETRY_MS)))
            {
                // OLED缺失或掉线时每2秒重试，按键扫描由另一个任务继续运行
                lastOledAttempt = now;
                oledOnline = BSP_OledInit();
                oledRowsValid = 0U;
            }

            // 2.切换焦点后从可见阶段重新计时；按实际tick计算，不依赖刷新次数
            if (snapshot.uiFocus != previousFocus)
            {
                blinkStartTick = now;
                previousFocus = snapshot.uiFocus;
            }
            focusVisible = (((TickType_t)(now - blinkStartTick) /
                              pdMS_TO_TICKS(APP_FOCUS_BLINK_MS)) % 2U) == 0U;
            (void)App_ViewBuild(&snapshot, lines);
            if (focusVisible == 0U)
            {
                App_ViewHideSelected(snapshot.uiFocus, lines);
            }

            // 3.OLED缓存只在对应行成功写入后更新，与串口输出成功与否无关
            for (row = 0U; row < APP_VIEW_ROWS; row++)
            {
                if ((oledOnline != 0U) &&
                    ((oledRowsValid == 0U) || (strcmp(lines[row], previousLines[row]) != 0)))
                {
                    if (BSP_OledWriteLine(row, lines[row]) == 0U)
                    {
                        oledOnline = 0U;
                        oledRowsValid = 0U;
                    }
                    else
                    {
                        (void)strcpy(previousLines[row], lines[row]);
                    }
                }
            }
            oledRowsValid = oledOnline;

            // 4.只有状态或连接状态变化才打印，500ms的闪烁不会导致串口刷屏
            if (((consoleValid == 0U) || (previousOnline != oledOnline) ||
                 (App_UiStateChanged(&snapshot, &consoleSnapshot) != 0U)) &&
                (App_UiPrint(&snapshot, lines[5], oledOnline) == 1U))
            {
                consoleSnapshot = snapshot;
                previousOnline = oledOnline;
                consoleValid = 1U;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(APP_DISPLAY_PERIOD_MS)); // 5.让出CPU等待下一次刷新
    }
}

/** @brief 创建人机交互任务，已有任务不重复创建，失败可重试。 */
uint8_t App_UiInit(void)
{
    if ((__get_IPSR() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        return 0U;
    }

    // 1.按键任务优先级2，扫描任务不会被优先级1的显示输出拖慢
    if (s_keyTaskHandle == NULL)
    {
        if (xTaskCreate(App_UiKeyTask, "Keys", APP_KEY_STACK_WORDS, NULL,
                        tskIDLE_PRIORITY + 2U, &s_keyTaskHandle) != pdPASS)
        {
            return 0U;
        }
    }
    // 2.显示任务内部才执行状态取锁和I2C访问，调度器启动前只创建资源
    if (s_displayTaskHandle == NULL)
    {
        if (xTaskCreate(App_UiDisplayTask, "Display", APP_DISPLAY_STACK_WORDS, NULL,
                        tskIDLE_PRIORITY + 1U, &s_displayTaskHandle) != pdPASS)
        {
            return 0U;
        }
    }
    return 1U;
}
