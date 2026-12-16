#include "menu_view.h"
#include <stdio.h>
#include <string.h>

/** @brief 将运行状态转换为OLED和串口共用的ASCII文字。 */
const char *Menu_ViewRunName(AppRunState_t state)
{
    switch (state)
    {
        case APP_RUN_IDLE: return "IDLE";
        case APP_RUN_RUNNING: return "RUNNING";
        case APP_RUN_PAUSED: return "PAUSED";
        case APP_RUN_FAULT: return "FAULT";
        default: return "UNKNOWN";
    }
}

/** @brief 格式化数值，每列最多8字符；超大值用E指数缩写，完整值由串口输出。 */
static void Menu_ViewNumber(char text[9], int64_t value, uint8_t decimalPlaces)
{
    char fullText[24];
    int64_t magnitude = value;
    int32_t exponent = 0;
    const char *sign = "";

    if (magnitude < 0)
    {
        sign = "-";
        magnitude = -magnitude; // 先扩展到64位，兼容INT32_MIN
    }
    if (decimalPlaces == 2U)
    {
        (void)snprintf(fullText, sizeof(fullText), "%s%lu.%02lu", sign,
                       (unsigned long)(magnitude / 100), (unsigned long)(magnitude % 100));
        exponent = -2;
    }
    else
    {
        (void)snprintf(fullText, sizeof(fullText), "%s%lu", sign, (unsigned long)magnitude);
    }

    // 常用范围显示完整数字，不会因超长值挤掉右侧的实际值
    if (strlen(fullText) <= 8U)
    {
        (void)strcpy(text, fullText);
        return;
    }
    while (magnitude > 99999)
    {
        magnitude /= 10;
        exponent++;
    }
    (void)snprintf(text, 9U, "%s%luE%ld", sign, (unsigned long)magnitude, (long)exponent);
}

/** @brief 将同一份状态快照转换成文字，只渲染，不修改系统状态。 */
uint8_t Menu_ViewBuild(const AppState_t *state,
                       char lines[MENU_VIEW_ROWS][MENU_VIEW_COLUMNS + 1U])
{
    char target[9];
    char actual[9];
    uint32_t shortId;

    if ((state == NULL) || (lines == NULL))
    {
        return 0U;
    }

    // 1.固定表头，左列SET是目标值，右列ACT是实际值或剩余时间
    (void)memset(lines, 0, MENU_VIEW_ROWS * (MENU_VIEW_COLUMNS + 1U));
    (void)snprintf(lines[0], MENU_VIEW_COLUMNS + 1U, "STATE:%s", Menu_ViewRunName(state->runState));
    (void)strcpy(lines[1], "        SET      ACT");

    // 2.每个参数的目标和实际值放同一行，列宽固定8字符
    Menu_ViewNumber(target, state->targetTemperatureCentiC, 2U);
    Menu_ViewNumber(actual, state->actualTemperatureCentiC, 2U);
    (void)snprintf(lines[2], MENU_VIEW_COLUMNS + 1U, " T %8s %8s", target, actual);
    Menu_ViewNumber(target, state->targetSpeedRpm, 0U);
    Menu_ViewNumber(actual, state->actualSpeedRpm, 0U);
    (void)snprintf(lines[3], MENU_VIEW_COLUMNS + 1U, " R %8s %8s", target, actual);
    Menu_ViewNumber(target, state->targetDurationSeconds, 0U);
    Menu_ViewNumber(actual, state->remainingSeconds, 0U);
    (void)snprintf(lines[4], MENU_VIEW_COLUMNS + 1U, " S %8s %8s", target, actual);
    if ((state->uiFocus == APP_UI_FOCUS_TEMPERATURE) ||
        (state->uiFocus == APP_UI_FOCUS_SPEED) ||
        (state->uiFocus == APP_UI_FOCUS_DURATION))
    {
        lines[2U + (uint8_t)state->uiFocus][0] = '>';
    }

    // 3.T为温度℃，R为转速rpm，S为秒；时间右列显示LEFT剩余时长
    (void)strcpy(lines[6], "T:C R:RPM S:SET/LEFT");
    // 4.三段UID折合为固定短编号，仅用于界面辨认，不代替完整唯一标识
    shortId = state->deviceId[0] ^ state->deviceId[1] ^ state->deviceId[2];
    (void)snprintf(lines[7], MENU_VIEW_COLUMNS + 1U, "ID:%08lX", (unsigned long)shortId);
    return 1U;
}

/** @brief 闪烁隐藏阶段仅用空格覆盖当前目标列，保持实际值和焦点标记可见。 */
void Menu_ViewHideSelected(AppUiFocus_t focus,
                           char lines[MENU_VIEW_ROWS][MENU_VIEW_COLUMNS + 1U])
{
    if ((lines == NULL) ||
        ((focus != APP_UI_FOCUS_TEMPERATURE) && (focus != APP_UI_FOCUS_SPEED) &&
         (focus != APP_UI_FOCUS_DURATION)))
    {
        return;
    }
    (void)memset(&lines[2U + (uint8_t)focus][3], ' ', 8U);
}
