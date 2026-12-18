#include "app_adc.h"
#include "app_state.h"
#include "adc.h"
#include "FreeRTOS.h"
#include "task.h"
#include <math.h>
#include <string.h>

#define ADC_EVENT_COMPLETE (1UL << 0U)
#define ADC_EVENT_ERROR    (1UL << 1U)
#define ADC_PERIOD_MS      10U
#define ADC_TIMEOUT_MS     20U
#define ADC_AVERAGE_SCANS  20U // 20次完整扫描平均，约200ms发布一次
#define NTC_PULLUP_OHMS 10000.0f // 原理图R14/R15，上拉到3V3，探头另一端接地

static TaskHandle_t s_adcTask = NULL;
// DMA按半字写入，使用两个32位字确保首地址4字节对齐，任务通过移位取出四个样本
static volatile uint32_t s_dmaWords[2];

/** @brief 解释测量状态，用于OLED和串口，故障时不把上一次温度当作新测量。 */
const char *App_AdcNtcStatusName(AppNtcStatus_t status)
{
    switch (status)
    {
        case APP_NTC_UNCONFIGURED: return "UNSET";
        case APP_NTC_VALID: return "OK";
        case APP_NTC_LOW: return "LOW";
        case APP_NTC_HIGH: return "HIGH";
        case APP_NTC_INVALID: return "INVALID";
        default: return "NO DATA";
    }
}

/** @brief 按10k上拉分压和B值公式换算，只在任务中执行浮点计算。 */
AppNtcStatus_t App_AdcConvertNtc(uint16_t raw, float resistance25Ohms,
                                float betaK, int32_t *temperatureCentiC)
{
    float resistance;
    float inverseKelvin;
    float centiC;

    if ((temperatureCentiC == NULL) || (raw > 4095U))
    {
        return APP_NTC_INVALID;
    }
    // 1.接近电源轨时不能直接用于对数换算，保留原始值供接线排查
    if (raw <= 4U)
    {
        return APP_NTC_LOW;
    }
    if (raw >= 4091U)
    {
        return APP_NTC_HIGH;
    }
    // 2.没有确认的探头参数时只发布ADC，不套用别的探头温度曲线
    if ((resistance25Ohms == 0.0f) || (betaK == 0.0f))
    {
        return APP_NTC_UNCONFIGURED;
    }
    if (!(resistance25Ohms > 0.0f) || !(betaK > 0.0f) ||
        (resistance25Ohms > 100000000.0f) || (betaK > 1000000.0f))
    {
        return APP_NTC_INVALID;
    }

    // 3.Rntc=10000*ADC/(4095-ADC)，串联1k滤波电阻不在直流分压支路中
    resistance = NTC_PULLUP_OHMS * raw / (4095.0f - raw);
    // 4.1/T=1/298.15+ln(R/R25)/B，T为开尔文，再减273.15转换成摄氏度
    inverseKelvin = 1.0f / 298.15f + logf(resistance / resistance25Ohms) / betaK;
    if (!(inverseKelvin > 0.0f))
    {
        return APP_NTC_INVALID;
    }
    centiC = (1.0f / inverseKelvin - 273.15f) * 100.0f;
    if (!(centiC >= -27315.0f) || !(centiC < 2147483520.0f))
    {
        return APP_NTC_INVALID;
    }
    // 5.四舍五入到0.01℃，正负温度分别处理
    if (centiC >= 0.0f)
    {
        *temperatureCentiC = (int32_t)(centiC + 0.5f);
    }
    else
    {
        *temperatureCentiC = (int32_t)(centiC - 0.5f);
    }
    return APP_NTC_VALID;
}

/** @brief 停止DMA后读取完整4通道数据，返回1成功、0超时或HAL错误。 */
static uint8_t Adc_ReadScan(uint16_t raw[APP_ADC_CHANNEL_COUNT])
{
    uint32_t events = 0U;
    uint32_t discarded;
    HAL_StatusTypeDef stopResult;

    // 1.清除上一轮遗留通知，只有本轮DMA完成后才能使用缓冲区
    (void)xTaskNotifyWait(0U, UINT32_MAX, &discarded, 0U);
    if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)s_dmaWords, APP_ADC_CHANNEL_COUNT) != HAL_OK)
    {
        (void)HAL_ADC_Stop_DMA(&hadc1);
        return 0U;
    }
    // 2.一次只扫描4路，DMA_NORMAL结束后不会回卷覆盖，等待时让出CPU
    (void)xTaskNotifyWait(0U, UINT32_MAX, &events, pdMS_TO_TICKS(ADC_TIMEOUT_MS));
    stopResult = HAL_ADC_Stop_DMA(&hadc1); // 成功或超时都停止本轮传输
    if ((stopResult != HAL_OK) || ((events & ADC_EVENT_COMPLETE) == 0U) ||
        ((events & ADC_EVENT_ERROR) != 0U))
    {
        return 0U;
    }
    __DMB(); // 确认DMA写入完成后再读取内存
    raw[0] = (uint16_t)s_dmaWords[0];
    raw[1] = (uint16_t)(s_dmaWords[0] >> 16U);
    raw[2] = (uint16_t)s_dmaWords[1];
    raw[3] = (uint16_t)(s_dmaWords[1] >> 16U);
    return 1U;
}

/** @brief 校准、周期采样、任务内平均滤波，将状态原子发布到中心。 */
static void Adc_Task(void *argument)
{
    uint16_t raw[APP_ADC_CHANNEL_COUNT];
    uint32_t sums[APP_ADC_CHANNEL_COUNT] = {0};
    uint8_t channel;
    uint8_t scans = 0U;
    uint8_t calibrated = 0U;
    AppAdcMeasurements_t result = {0};

    (void)argument;
    for (;;)
    {
        if (calibrated == 0U)
        {
            // STM32F1在转换前先校准ADC偏移；只在任务中调用阻塞式HAL校准
            if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK)
            {
                (void)App_StatePublishAdc(&result);
                vTaskDelay(pdMS_TO_TICKS(1000U));
                continue;
            }
            calibrated = 1U;
        }
        if (Adc_ReadScan(raw) == 0U)
        {
            result.online = 0U;
            result.boardStatus = APP_NTC_NO_DATA;
            result.liquidStatus = APP_NTC_NO_DATA;
            (void)App_StatePublishAdc(&result);
            (void)memset(sums, 0, sizeof(sums));
            scans = 0U;
            calibrated = 0U;
            vTaskDelay(pdMS_TO_TICKS(1000U));
            continue;
        }

        // 每轮是完整扫描，任务里累加20次；DMA中断不做滤波、换算或打印
        for (channel = 0U; channel < APP_ADC_CHANNEL_COUNT; channel++)
        {
            sums[channel] += raw[channel];
        }
        scans++;
        if (scans >= ADC_AVERAGE_SCANS)
        {
            for (channel = 0U; channel < APP_ADC_CHANNEL_COUNT; channel++)
            {
                result.raw[channel] = (uint16_t)((sums[channel] + ADC_AVERAGE_SCANS / 2U) /
                                                 ADC_AVERAGE_SCANS);
                sums[channel] = 0U;
            }
            scans = 0U;
            result.online = 1U;
            result.boardStatus = App_AdcConvertNtc(result.raw[APP_ADC_BOARD_NTC],
                APP_ADC_BOARD_R25_OHMS, APP_ADC_BOARD_BETA_K, &result.boardTemperatureCentiC);
            result.liquidStatus = App_AdcConvertNtc(result.raw[APP_ADC_LIQUID_NTC],
                APP_ADC_LIQUID_R25_OHMS, APP_ADC_LIQUID_BETA_K, &result.liquidTemperatureCentiC);
            (void)App_StatePublishAdc(&result);
        }
        vTaskDelay(pdMS_TO_TICKS(ADC_PERIOD_MS)); // 下一轮扫描前等待10ms
    }
}

/** @brief 启动前只创建采集任务，返回1成功、0失败。 */
uint8_t App_AdcInit(void)
{
    if ((__get_IPSR() != 0U) || (hadc1.Instance != ADC1) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        return 0U;
    }
    if (s_adcTask != NULL)
    {
        return 1U;
    }
    if (xTaskCreate(Adc_Task, "ADC", 512U, NULL,
                    tskIDLE_PRIORITY + 2U, &s_adcTask) != pdPASS)
    {
        return 0U;
    }
    return 1U;
}

/** @brief ADC1 DMA中断只通知任务，DMA1_Channel1优先级5符合FromISR限制。 */
void App_AdcNotifyFromISR(uint8_t error)
{
    BaseType_t higherPriorityTaskWoken = pdFALSE;
    uint32_t event = ADC_EVENT_COMPLETE;

    if ((__get_IPSR() == 0U) || (s_adcTask == NULL) ||
        (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED))
    {
        return;
    }
    if (error != 0U)
    {
        event = ADC_EVENT_ERROR;
    }
    (void)xTaskNotifyFromISR(s_adcTask, event, eSetBits, &higherPriorityTaskWoken);
    portYIELD_FROM_ISR(higherPriorityTaskWoken);
}
