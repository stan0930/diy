#ifndef MENU_VIEW_H
#define MENU_VIEW_H

#include "app_state.h"

#define MENU_VIEW_ROWS 8U
#define MENU_VIEW_COLUMNS 21U

/**
 * @brief 从单份快照生成OLED的8行文字，目标和实际值并排，1成功、0参数错误。
 * @note 本函数始终生成完整文字；闪烁只在OLED刷新前隐藏选中目标列。
 */
uint8_t Menu_ViewBuild(const AppState_t *state,
                       char lines[MENU_VIEW_ROWS][MENU_VIEW_COLUMNS + 1U]);

/** @brief 隐藏选中的目标值，实现闪烁；实际值、标签和其他行保持可见。 */
void Menu_ViewHideSelected(AppUiFocus_t focus,
                           char lines[MENU_VIEW_ROWS][MENU_VIEW_COLUMNS + 1U]);

/** @brief 读取运行状态的显示文字，未知枚举返回UNKNOWN。 */
const char *Menu_ViewRunName(AppRunState_t state);

#endif /* MENU_VIEW_H */
