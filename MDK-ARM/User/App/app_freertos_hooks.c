#include "app_freertos_hooks.h"

// 故障记录：在Keil的Watch窗口查看，复位后恢复为无故障
volatile AppRtosFaultInfo g_appRtosFault = { APP_RTOS_FAULT_NONE, NULL, NULL };

/**
 * @brief FreeRTOS分配内存失败时自动调用，记录原因后返回。
 * @note 调用者仍需检查创建任务、队列等操作的返回值。
 */
void vApplicationMallocFailedHook(void)
{
    // 1.记录故障类型为内存分配失败
    g_appRtosFault.type = APP_RTOS_FAULT_MALLOC_FAILED;

    // 2.内存分配可能发生在调度器启动前，此时不查询当前任务
    g_appRtosFault.task = NULL;
    g_appRtosFault.task_name = NULL;
}

/**
 * @brief FreeRTOS检测到任务栈溢出时自动调用，保存故障和任务信息。
 * @param task 栈溢出的任务句柄。
 * @param task_name FreeRTOS提供的任务名称地址。
 */
void vApplicationStackOverflowHook(TaskHandle_t task, char *task_name)
{
    // 1.记录故障类型和任务句柄，方便调试时定位对应任务
    g_appRtosFault.type = APP_RTOS_FAULT_STACK_OVERFLOW;
    g_appRtosFault.task = task;

    // 2.只保存任务名地址；栈溢出可能损坏任务信息，不在这里读取字符串
    g_appRtosFault.task_name = task_name;
}
