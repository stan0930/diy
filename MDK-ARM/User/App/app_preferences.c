#include "app_preferences.h"
#include "app_state.h"
#include "drv_m24c02.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define PREFS_MAGIC        0x5453U
#define PREFS_VERSION      1U
#define PREFS_RECORD_BYTES 32U
#define PREFS_CRC_OFFSET   28U
#define PREFS_POLL_MS      50U
#define PREFS_RETRY_MS     1000U

// 两条记录分别从0x00和0x20开始，固定小端编码，不直接保存C结构体内存
// 字节0~1 Magic，2 Version，3长度，4~7序号，8~11温度，12~15转速，
// 16~19时长，20~27保留，28~31 CRC32。温度保持0.01℃、转速rpm、时长秒。
typedef struct
{
    int32_t temperatureCentiC;
    uint32_t speedRpm;
    uint32_t durationSeconds;
} PreferencesValues_t;

typedef struct
{
    PreferencesValues_t values;
    uint32_t sequence;
    uint8_t slot;
    uint8_t valid;
} PreferencesRecord_t;

volatile AppPreferencesStatus_t g_preferencesStatus = APP_PREFS_STARTING;
volatile uint32_t g_preferencesSaveCount = 0U;

static TaskHandle_t s_preferencesTask = NULL;
static volatile uint8_t s_restoreFinished = 0U;

/** @brief 将32位值按小端写入字节数组，避免编译器对齐和字节序影响记录格式。 */
static void Preferences_Put32(uint8_t *buffer, uint32_t value)
{
    uint8_t index;
    for (index = 0U; index < 4U; index++)
    {
        buffer[index] = (uint8_t)(value >> (index * 8U));
    }
}

/** @brief 从小端字节数组读取32位值。 */
static uint32_t Preferences_Get32(const uint8_t *buffer)
{
    return (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8U) |
           ((uint32_t)buffer[2] << 16U) | ((uint32_t)buffer[3] << 24U);
}

/** @brief CRC32/ISO-HDLC校验版本、长度、序号、设置和保留字段，返回校验值。 */
static uint32_t Preferences_Checksum(const uint8_t *buffer)
{
    uint32_t crc = UINT32_MAX;
    uint8_t index;
    uint8_t bit;

    // Magic单独校验，CRC覆盖字节2~27，校验字段自身不参与计算
    for (index = 2U; index < PREFS_CRC_OFFSET; index++)
    {
        crc ^= buffer[index];
        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc = (crc >> 1U) ^ 0xEDB88320UL;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }
    return crc ^ UINT32_MAX;
}

/** @brief 比较三个设置字段是否完全相同，1相同、0不同。 */
static uint8_t Preferences_Equal(const PreferencesValues_t *left,
                                const PreferencesValues_t *right)
{
    return (left->temperatureCentiC == right->temperatureCentiC) &&
           (left->speedRpm == right->speedRpm) &&
           (left->durationSeconds == right->durationSeconds);
}

/** @brief 从状态中心取得本次设置快照，1成功、0失败，不保留状态锁做I2C操作。 */
static uint8_t Preferences_GetTargets(PreferencesValues_t *values)
{
    AppState_t snapshot;
    if (App_StateGetSnapshot(&snapshot) == 0U)
    {
        return 0U;
    }
    values->temperatureCentiC = snapshot.targetTemperatureCentiC;
    values->speedRpm = snapshot.targetSpeedRpm;
    values->durationSeconds = snapshot.targetDurationSeconds;
    return 1U;
}

/** @brief 校验并解析记录，1有效、0无效；0xFF出厂内容会在Magic检查处失败。 */
static uint8_t Preferences_Decode(const uint8_t buffer[PREFS_RECORD_BYTES],
                                 PreferencesRecord_t *record)
{
    uint32_t rawTemperature;

    // 1.Magic 0x5453按小端存为53 54，Version和记录长度必须与本固件一致
    if ((buffer[0] != (uint8_t)PREFS_MAGIC) || (buffer[1] != (uint8_t)(PREFS_MAGIC >> 8U)) ||
        (buffer[2] != PREFS_VERSION) || (buffer[3] != PREFS_RECORD_BYTES))
    {
        return 0U;
    }
    // 2.CRC不一致表示数据不完整或发生位翻转，不将其恢复进状态中心
    if (Preferences_Get32(&buffer[PREFS_CRC_OFFSET]) != Preferences_Checksum(buffer))
    {
        return 0U;
    }
    record->sequence = Preferences_Get32(&buffer[4]);
    rawTemperature = Preferences_Get32(&buffer[8]);
    // 用64位还原二进制补码负温度，覆盖INT32_MIN而不依赖窄化转换行为
    if (rawTemperature > INT32_MAX)
    {
        record->values.temperatureCentiC = (int32_t)((int64_t)rawTemperature - 0x100000000LL);
    }
    else
    {
        record->values.temperatureCentiC = (int32_t)rawTemperature;
    }
    record->values.speedRpm = Preferences_Get32(&buffer[12]);
    record->values.durationSeconds = Preferences_Get32(&buffer[16]);
    record->valid = 1U;
    return 1U;
}

/** @brief 读两份记录并选择最新有效记录，1读取完成、0总线失败。 */
static uint8_t Preferences_Load(PreferencesRecord_t *newest)
{
    uint8_t buffer[PREFS_RECORD_BYTES];
    PreferencesRecord_t candidate = {0};
    uint8_t slot;
    uint32_t difference;

    *newest = (PreferencesRecord_t){0};
    for (slot = 0U; slot < 2U; slot++)
    {
        if (M24C02_Read(slot * PREFS_RECORD_BYTES, buffer, sizeof(buffer)) == 0U)
        {
            return 0U; // 未读全两份记录时不决定覆盖哪一份
        }
        if (Preferences_Decode(buffer, &candidate) == 1U)
        {
            candidate.slot = slot;
            // 序号无符号相减兼容UINT32_MAX到0的回绕，最多相差半个序号空间
            difference = candidate.sequence - newest->sequence;
            if ((newest->valid == 0U) || ((difference != 0U) && (difference < 0x80000000UL)))
            {
                *newest = candidate;
            }
        }
    }
    return 1U;
}

/** @brief 写备用槽并最后提交Magic，1完成、0失败，原有效槽保持不动。 */
static uint8_t Preferences_Save(const PreferencesValues_t *values)
{
    PreferencesRecord_t current;
    PreferencesRecord_t checked = {0};
    uint8_t buffer[PREFS_RECORD_BYTES] = {0};
    uint8_t readback[PREFS_RECORD_BYTES];
    uint8_t invalidMagic[2] = {0U, 0U};
    uint16_t address = 0U;
    uint32_t sequence = 0U;

    // 1.每次重试先重新选槽，处理上次提交成功但最终读取失败的情况
    if (Preferences_Load(&current) == 0U)
    {
        return 0U;
    }
    if (current.valid != 0U)
    {
        if (Preferences_Equal(&current.values, values) == 1U)
        {
            return 1U; // EEPROM已是相同值，不再产生写入
        }
        address = (1U - current.slot) * PREFS_RECORD_BYTES;
        sequence = current.sequence + 1U;
    }

    // 2.显式序列化记录，字节20~27保留为0供后续版本扩展
    buffer[0] = (uint8_t)PREFS_MAGIC;
    buffer[1] = (uint8_t)(PREFS_MAGIC >> 8U);
    buffer[2] = PREFS_VERSION;
    buffer[3] = PREFS_RECORD_BYTES;
    Preferences_Put32(&buffer[4], sequence);
    Preferences_Put32(&buffer[8], (uint32_t)values->temperatureCentiC);
    Preferences_Put32(&buffer[12], values->speedRpm);
    Preferences_Put32(&buffer[16], values->durationSeconds);
    Preferences_Put32(&buffer[PREFS_CRC_OFFSET], Preferences_Checksum(buffer));

    // 3.先使备用槽无效，并读回确认，避免旧Magic配合写了一半的新数据
    if ((M24C02_Write(address, invalidMagic, sizeof(invalidMagic)) == 0U) ||
        (M24C02_Read(address, readback, 2U) == 0U) ||
        (readback[0] != 0U) || (readback[1] != 0U))
    {
        return 0U;
    }
    // 4.写内容和CRC，分页由器件驱动处理，读回全部确认后才允许提交
    if ((M24C02_Write(address + 2U, &buffer[2], sizeof(buffer) - 2U) == 0U) ||
        (M24C02_Read(address, readback, sizeof(readback)) == 0U) ||
        (readback[0] != 0U) || (readback[1] != 0U) ||
        (memcmp(&readback[2], &buffer[2], sizeof(buffer) - 2U) != 0))
    {
        return 0U;
    }
    // 5.Magic最后写入作为提交标志，成功后再读回整条记录确认
    if ((M24C02_Write(address, buffer, 2U) == 0U) ||
        (M24C02_Read(address, readback, sizeof(readback)) == 0U) ||
        (Preferences_Decode(readback, &checked) == 0U) ||
        (checked.sequence != sequence) || (Preferences_Equal(&checked.values, values) == 0U))
    {
        return 0U;
    }
    g_preferencesSaveCount++;
    return 1U;
}

/** @brief 上电恢复后监测设置，安静1秒后保存，失败后至少隔1秒重试。 */
static void Preferences_Task(void *argument)
{
    PreferencesRecord_t restored;
    PreferencesValues_t observed;
    PreferencesValues_t current;
    PreferencesValues_t saved;
    TickType_t changedAt;
    TickType_t lastAttempt;
    TickType_t now;
    uint8_t attempt;
    uint8_t loaded = 0U;
    uint8_t savedConfirmed = 1U; // 写入失败后结果可能不确定，必须重新读EEPROM确认

    (void)argument;
    // 1.启动时最多尝试3次，UI在此期间等待，不会产生“恢复覆盖用户新设置”
    for (attempt = 0U; attempt < 3U; attempt++)
    {
        if (Preferences_Load(&restored) == 1U)
        {
            loaded = 1U;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(100U));
    }
    if (loaded == 0U)
    {
        // 启动读取失败先使用默认值，不在UI开放后突然恢复旧设置
        // 保持监测任务运行，用户后续修改时可通过Preferences_Save重新读取并安全选槽
        g_preferencesStatus = APP_PREFS_IO_ERROR;
    }
    else if (restored.valid != 0U)
    {
        if (App_StateRestoreTargets(restored.values.temperatureCentiC,
                                     restored.values.speedRpm,
                                     restored.values.durationSeconds) == 0U)
        {
            g_preferencesStatus = APP_PREFS_STATE_ERROR;
            s_restoreFinished = 1U;
            vTaskDelete(NULL);
            return;
        }
        g_preferencesStatus = APP_PREFS_RESTORED;
    }
    else
    {
        g_preferencesStatus = APP_PREFS_DEFAULTS; // 新片0xFF、版本不符或两槽校验失败
    }

    // 2.保存上次确认的三个设置值，仅用于变化比较，不作为业务状态来源
    while (Preferences_GetTargets(&observed) == 0U)
    {
        vTaskDelay(pdMS_TO_TICKS(PREFS_POLL_MS));
    }
    saved = observed;
    changedAt = xTaskGetTickCount();
    lastAttempt = changedAt - pdMS_TO_TICKS(PREFS_RETRY_MS);
    s_restoreFinished = 1U; // 3.完成恢复和基线记录后，允许按键/显示任务访问

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(PREFS_POLL_MS));
        if (Preferences_GetTargets(&current) == 0U)
        {
            continue;
        }
        now = xTaskGetTickCount();
        if (Preferences_Equal(&current, &observed) == 0U)
        {
            observed = current;
            changedAt = now; // 每次检测到设置变化重新计时，长按连发期间不写
        }
        if (((savedConfirmed == 0U) || (Preferences_Equal(&observed, &saved) == 0U)) &&
            ((TickType_t)(now - changedAt) >= pdMS_TO_TICKS(APP_PREFERENCES_SAVE_DELAY_MS)) &&
            ((TickType_t)(now - lastAttempt) >= pdMS_TO_TICKS(PREFS_RETRY_MS)))
        {
            lastAttempt = now;
            // 写入期间不持状态锁，用户仍可调整；后续轮询会检测到新的值
            if (Preferences_Save(&observed) == 1U)
            {
                saved = observed;
                savedConfirmed = 1U;
                g_preferencesStatus = APP_PREFS_SAVED;
            }
            else
            {
                // 可能已提交成功但读回失败；即使用户改回旧值，也需重新确认并同步
                savedConfirmed = 0U;
                g_preferencesStatus = APP_PREFS_IO_ERROR;
            }
        }
    }
}

/** @brief 启动前创建持久化任务，所有I2C读写和取锁都在任务运行后执行。 */
uint8_t App_PreferencesInit(void)
{
    if ((__get_IPSR() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED))
    {
        return 0U;
    }
    if (s_preferencesTask != NULL)
    {
        return 1U;
    }
    if (xTaskCreate(Preferences_Task, "Preferences", 512U, NULL,
                    tskIDLE_PRIORITY + 1U, &s_preferencesTask) != pdPASS)
    {
        return 0U;
    }
    return 1U;
}

/** @brief 查询启动恢复是否结束，允许UI在等待时用vTaskDelay让出CPU。 */
uint8_t App_PreferencesIsReady(void)
{
    return s_restoreFinished;
}
