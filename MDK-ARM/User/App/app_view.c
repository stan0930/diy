#include "app_view.h"
#include <stdio.h>
#include <string.h>

/** @brief 将运行状态转换为OLED和串口共用的ASCII文字。 */
const char *App_ViewRunName(AppRunState_t state)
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
static void App_ViewNumber(char text[9], int64_t value, uint8_t decimalPlaces)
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
uint8_t App_ViewBuild(const AppState_t *state,
                       char lines[APP_VIEW_ROWS][APP_VIEW_COLUMNS + 1U])
{
    char target[9];
    char actual[9];
    uint32_t shortId;

    if ((state == NULL) || (lines == NULL))
    {
        return 0U;
    }

    // 1.固定表头，左列SET是目标值，右列ACT是实际值或剩余时间
    (void)memset(lines, 0, APP_VIEW_ROWS * (APP_VIEW_COLUMNS + 1U));
    (void)snprintf(lines[0], APP_VIEW_COLUMNS + 1U, "STATE:%s", App_ViewRunName(state->runState));
    (void)strcpy(lines[1], "        SET      ACT");

    // 2.每个参数的目标和实际值放同一行，列宽固定8字符
    App_ViewNumber(target, state->targetTemperatureCentiC, 2U);
    App_ViewNumber(actual, state->actualTemperatureCentiC, 2U);
    if (state->adc.online == 0U)
    {
        (void)strcpy(actual, "NO DATA");
    }
    else if (state->adc.liquidStatus != APP_NTC_VALID)
    {
        (void)strcpy(actual, App_AdcNtcStatusName(state->adc.liquidStatus));
    }
    (void)snprintf(lines[2], APP_VIEW_COLUMNS + 1U, " T %8s %8s", target, actual);
    App_ViewNumber(target, state->targetSpeedRpm, 0U);
    App_ViewNumber(actual, state->actualSpeedRpm, 0U);
    (void)snprintf(lines[3], APP_VIEW_COLUMNS + 1U, " R %8s %8s", target, actual);
    App_ViewNumber(target, state->targetDurationSeconds, 0U);
    App_ViewNumber(actual, state->remainingSeconds, 0U);
    (void)snprintf(lines[4], APP_VIEW_COLUMNS + 1U, " S %8s %8s", target, actual);
    if ((state->uiFocus == APP_UI_FOCUS_TEMPERATURE) ||
        (state->uiFocus == APP_UI_FOCUS_SPEED) ||
        (state->uiFocus == APP_UI_FOCUS_DURATION))
    {
        lines[2U + (uint8_t)state->uiFocus][0] = '>';
    }

    // 3.日历只有在线且校准后显示；未校时和离线明确标记，不显示假时间
    if (state->rtcOnline == 0U)
    {
        (void)strcpy(lines[5], "RTC:OFFLINE");
    }
    else if (state->rtcTimeValid == 0U)
    {
        (void)strcpy(lines[5], "RTC:SET TIME");
    }
    else
    {
        (void)snprintf(lines[5], APP_VIEW_COLUMNS + 1U,
                       "%04u-%02u-%02u %02u:%02u:%02u",
                       (unsigned int)state->dateTime.year, (unsigned int)state->dateTime.month,
                       (unsigned int)state->dateTime.day, (unsigned int)state->dateTime.hour,
                       (unsigned int)state->dateTime.minute, (unsigned int)state->dateTime.second);
    }
    // 4.T为温度℃，R为转速rpm，S为秒；时间右列显示LEFT剩余时长
    (void)strcpy(lines[6], "T:C R:RPM S:SET/LEFT");
    // 5.三段UID折合为固定短编号，仅用于界面辨认，不代替完整唯一标识
    shortId = state->deviceId[0] ^ state->deviceId[1] ^ state->deviceId[2];
    (void)snprintf(lines[7], APP_VIEW_COLUMNS + 1U, "ID:%08lX", (unsigned long)shortId);
    return 1U;
}

/** @brief 闪烁隐藏阶段仅用空格覆盖当前目标列，保持实际值和焦点标记可见。 */
void App_ViewHideSelected(AppUiFocus_t focus,
                           char lines[APP_VIEW_ROWS][APP_VIEW_COLUMNS + 1U])
{
    if ((lines == NULL) ||
        ((focus != APP_UI_FOCUS_TEMPERATURE) && (focus != APP_UI_FOCUS_SPEED) &&
         (focus != APP_UI_FOCUS_DURATION)))
    {
        return;
    }
    (void)memset(&lines[2U + (uint8_t)focus][3], ' ', 8U);
}
