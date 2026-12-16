#ifndef APP_FREERTOS_HOOKS_H
#define APP_FREERTOS_HOOKS_H

#include "FreeRTOS.h"
#include "task.h"

typedef enum
{
    APP_RTOS_FAULT_NONE = 0,       // 0：尚未记录故障
    APP_RTOS_FAULT_MALLOC_FAILED,  // 1：FreeRTOS内存分配失败
    APP_RTOS_FAULT_STACK_OVERFLOW  // 2：检测到任务栈溢出
} AppRtosFaultType;

typedef struct
{
    AppRtosFaultType type; // 最近一次记录的故障类型
    TaskHandle_t task;    // 栈溢出任务的句柄，内存分配失败时为NULL
    const char *task_name;// 栈溢出任务的名称地址，损坏后可能无法读取
} AppRtosFaultInfo;

// 在Keil的Watch窗口添加 g_appRtosFault，可查看记录；复位后清空
extern volatile AppRtosFaultInfo g_appRtosFault;

#endif /* APP_FREERTOS_HOOKS_H */
