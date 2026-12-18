#ifndef APP_KEY_H
#define APP_KEY_H

#include <stdint.h>

#define APP_KEY_SCAN_MS   10U  // 扫描周期
#define APP_KEY_DEBOUNCE_MS 30U // 按下、松开均需要稳定30ms
#define APP_KEY_LONG_MS   800U // 长按阈值
#define APP_KEY_REPEAT_MS 200U // KEY2/KEY3长按重复间隔

typedef enum
{
    APP_KEY_EVENT_NONE = 0, // 尚未形成有效事件
    APP_KEY_EVENT_SHORT,    // 松开时形成短按事件
    APP_KEY_EVENT_LONG      // 达到长按时间或长按重复触发
} AppKeyEvent_t;

// 每个物理按键独立维护消抖、按下计时和长按状态，只由扫描任务访问
typedef struct
{
    uint8_t lastSample;
    uint8_t stablePressed;
    uint8_t debounceCount;
    uint8_t longTriggered;
    uint8_t repeatEnabled;
    uint16_t holdCount;
    uint16_t repeatCount;
} AppKeyTracker_t;

/** @brief 初始化单个按键跟踪器；1成功、0参数错误。 */
uint8_t App_KeyTrackerInit(AppKeyTracker_t *tracker, uint8_t repeatEnabled);

/**
 * @brief 每10ms输入一次物理按键状态，返回短按或长按事件。
 * @param pressed 1按下、0松开；tracker不能为空。
 * @note 长按触发后松开不再触发短按；只启用KEY2/KEY3的长按重复。
 */
AppKeyEvent_t App_KeyUpdate(AppKeyTracker_t *tracker, uint8_t pressed);

#endif /* APP_KEY_H */
