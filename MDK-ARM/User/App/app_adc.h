#ifndef APP_ADC_H
#define APP_ADC_H

#include <stdint.h>

// 用户提供的两张商品规格截图均选中10kΩ、B3950；参数分别保留，方便独立校准
// 第二张：耐高温贴片探头测加热板温，接BOARD_ADC（PB0 / ADC1_IN8）
#define APP_ADC_BOARD_R25_OHMS 10000.0f // 25℃标称阻值10kΩ
#define APP_ADC_BOARD_BETA_K   3950.0f  // 标称B值3950K
// 第一张：金属探头测水温，接LIQUID_ADC（PB1 / ADC1_IN9）
#define APP_ADC_LIQUID_R25_OHMS 10000.0f
#define APP_ADC_LIQUID_BETA_K   3950.0f

// 数值表示测量状态，并非成功/失败返回值；开路/短路提示依据接近ADC两端的读数
typedef enum
{
    APP_NTC_NO_DATA = 0,   // 尚无完整采样，或ADC硬件采样失败
    APP_NTC_UNCONFIGURED, // 尚未确认R25和B值
    APP_NTC_VALID,        // 完成温度换算
    APP_NTC_LOW,          // ADC接近0，疑似探头短路，也可能超出有效测量范围
    APP_NTC_HIGH,         // ADC接近4095，疑似探头开路
    APP_NTC_INVALID       // 换算结果不可表示或参数错误
} AppNtcStatus_t;

// 顺序严格对应ADC1 Rank1~4，与Core/Src/adc.c一致
typedef enum
{
    APP_ADC_HEAT_CURRENT = 0, // PA4 / ADC1_IN4，加热电流原始值
    APP_ADC_BOARD_NTC,        // PB0 / ADC1_IN8，加热板温探头
    APP_ADC_LIQUID_NTC,       // PB1 / ADC1_IN9，水温探头
    APP_ADC_SUPPLY,           // PC0 / ADC1_IN10，电源分压原始值
    APP_ADC_CHANNEL_COUNT
} AppAdcChannel_t;

/** @brief 启动前创建ADC任务，1成功、0失败；启动后才执行校准、DMA和取锁。 */
uint8_t App_AdcInit(void);

/**
 * @brief 将滤波后的ADC值换算为0.01℃，返回测量状态；失败时不修改输出。
 * @param resistance25Ohms 探头25℃阻值；betaK是对应B值，0表示未确认。
 * @note 原理图为3V3经10k上拉、NTC接地，公式使用比例，不假设VDDA精确为3.3V。
 */
AppNtcStatus_t App_AdcConvertNtc(uint16_t raw, float resistance25Ohms,
                                float betaK, int32_t *temperatureCentiC);

/** @brief 任务/显示共用测量状态文字，返回常量字符串，不访问硬件。 */
const char *App_AdcNtcStatusName(AppNtcStatus_t status);

/** @brief DMA1_Channel1优先级5的ADC回调使用，只发任务通知，0完成、非0错误。 */
void App_AdcNotifyFromISR(uint8_t error);

#endif /* APP_ADC_H */
