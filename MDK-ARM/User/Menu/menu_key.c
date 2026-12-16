#include "menu_key.h"
#include <stddef.h>

/** @brief 清空跟踪状态，设置是否允许长按重复，返回1成功、0失败。 */
uint8_t Menu_KeyTrackerInit(MenuKeyTracker_t *tracker, uint8_t repeatEnabled)
{
    if ((tracker == NULL) || (repeatEnabled > 1U))
    {
        return 0U;
    }

    *tracker = (MenuKeyTracker_t){0};
    tracker->repeatEnabled = repeatEnabled;
    return 1U;
}

/** @brief 按10ms固定周期消抖和计时，不调用延时或任何硬件接口。 */
MenuKeyEvent_t Menu_KeyUpdate(MenuKeyTracker_t *tracker, uint8_t pressed)
{
    if ((tracker == NULL) || (pressed > 1U))
    {
        return MENU_KEY_EVENT_NONE;
    }

    // 1.采样变化后重新累计稳定时间，毛刺不会马上产生事件
    if (pressed != tracker->lastSample)
    {
        tracker->lastSample = pressed;
        tracker->debounceCount = 0U;
    }
    else if (tracker->debounceCount < MENU_KEY_DEBOUNCE_MS / MENU_KEY_SCAN_MS)
    {
        tracker->debounceCount++;
    }

    // 2.电平稳定30ms后确认边沿，短按只在确认松开时触发
    if ((tracker->debounceCount >= MENU_KEY_DEBOUNCE_MS / MENU_KEY_SCAN_MS) &&
        (pressed != tracker->stablePressed))
    {
        tracker->stablePressed = pressed;
        if (pressed != 0U)
        {
            tracker->holdCount = 0U;
            tracker->repeatCount = 0U;
            tracker->longTriggered = 0U;
        }
        else if (tracker->longTriggered == 0U)
        {
            return MENU_KEY_EVENT_SHORT;
        }
    }

    // 3.仅在物理按下且已确认按下时计时，松手消抖期间不再连发
    if ((tracker->stablePressed == 0U) || (pressed == 0U))
    {
        return MENU_KEY_EVENT_NONE;
    }
    if (tracker->longTriggered == 0U)
    {
        tracker->holdCount++;
        if (tracker->holdCount >= MENU_KEY_LONG_MS / MENU_KEY_SCAN_MS)
        {
            tracker->longTriggered = 1U;
            return MENU_KEY_EVENT_LONG;
        }
    }
    else if (tracker->repeatEnabled != 0U)
    {
        // 4.进入长按后每200ms重复一次，计数循环复位，不会长期累加溢出
        tracker->repeatCount++;
        if (tracker->repeatCount >= MENU_KEY_REPEAT_MS / MENU_KEY_SCAN_MS)
        {
            tracker->repeatCount = 0U;
            return MENU_KEY_EVENT_LONG;
        }
    }

    return MENU_KEY_EVENT_NONE;
}
