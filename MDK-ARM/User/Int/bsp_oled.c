#include "bsp_oled.h"
#include "i2c.h"
#include "driver_ssd1315.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>


// 5x7点阵字库，每字5列，最低位对应顶部像素，第6列留空分隔
// 字符顺序与下方字符表一致，只收纳当前界面需要的字符
static const char s_fontCharacters[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-.:/>?";
static const uint8_t s_fontColumns[][5] =
{
    {0x00,0x00,0x00,0x00,0x00}, // 空格
    {0x3E,0x51,0x49,0x45,0x3E}, // 0
    {0x00,0x42,0x7F,0x40,0x00}, // 1
    {0x42,0x61,0x51,0x49,0x46}, // 2
    {0x21,0x41,0x45,0x4B,0x31}, // 3
    {0x18,0x14,0x12,0x7F,0x10}, // 4
    {0x27,0x45,0x45,0x45,0x39}, // 5
    {0x3C,0x4A,0x49,0x49,0x30}, // 6
    {0x01,0x71,0x09,0x05,0x03}, // 7
    {0x36,0x49,0x49,0x49,0x36}, // 8
    {0x06,0x49,0x49,0x29,0x1E}, // 9
    {0x7E,0x11,0x11,0x11,0x7E}, // A
    {0x7F,0x49,0x49,0x49,0x36}, // B
    {0x3E,0x41,0x41,0x41,0x22}, // C
    {0x7F,0x41,0x41,0x22,0x1C}, // D
    {0x7F,0x49,0x49,0x49,0x41}, // E
    {0x7F,0x09,0x09,0x09,0x01}, // F
    {0x3E,0x41,0x49,0x49,0x7A}, // G
    {0x7F,0x08,0x08,0x08,0x7F}, // H
    {0x00,0x41,0x7F,0x41,0x00}, // I
    {0x20,0x40,0x41,0x3F,0x01}, // J
    {0x7F,0x08,0x14,0x22,0x41}, // K
    {0x7F,0x40,0x40,0x40,0x40}, // L
    {0x7F,0x02,0x0C,0x02,0x7F}, // M
    {0x7F,0x04,0x08,0x10,0x7F}, // N
    {0x3E,0x41,0x41,0x41,0x3E}, // O
    {0x7F,0x09,0x09,0x09,0x06}, // P
    {0x3E,0x41,0x51,0x21,0x5E}, // Q
    {0x7F,0x09,0x19,0x29,0x46}, // R
    {0x46,0x49,0x49,0x49,0x31}, // S
    {0x01,0x01,0x7F,0x01,0x01}, // T
    {0x3F,0x40,0x40,0x40,0x3F}, // U
    {0x1F,0x20,0x40,0x20,0x1F}, // V
    {0x3F,0x40,0x38,0x40,0x3F}, // W
    {0x63,0x14,0x08,0x14,0x63}, // X
    {0x07,0x08,0x70,0x08,0x07}, // Y
    {0x61,0x51,0x49,0x45,0x43}, // Z
    {0x08,0x08,0x08,0x08,0x08}, // -
    {0x00,0x60,0x60,0x00,0x00}, // .
    {0x00,0x36,0x36,0x00,0x00}, // :
    {0x20,0x10,0x08,0x04,0x02}, // /
    {0x00,0x41,0x22,0x14,0x08}, // >
    {0x02,0x01,0x51,0x09,0x06}  // ?
};

static ssd1315_handle_t s_oledHandle; // 开源驱动的唯一显存及回调句柄

static uint16_t s_oledAddress = 0U; // HAL使用左移一位后的地址，0x78或0x7A

/** @brief 在I2C1上探测OLED，仅由显示任务访问总线。 */
uint8_t BSP_OledProbe(void)
{
    uint16_t address;

    s_oledAddress = 0U;
    if ((__get_IPSR() != 0U) || (hi2c1.Instance != I2C1))
    {
        return 0U;
    }
    // 1.依次检查7位地址0x3C和0x3D，HAL接口的设备地址需要左移一位
    for (address = 0x78U; address <= 0x7AU; address += 2U)
    {
        if (HAL_I2C_IsDeviceReady(&hi2c1, address, 1U, 10U) == HAL_OK)
        {
            s_oledAddress = address;
            return 1U;
        }
    }
    return 0U;
}

/** @brief 通过I2C1发送命令或数据，HAL返回值转换为1成功、0失败。 */
uint8_t BSP_OledWrite(uint8_t control, const uint8_t *data, uint16_t size)
{
    if ((__get_IPSR() != 0U) || (s_oledAddress == 0U) ||
        (data == NULL) || (size == 0U))
    {
        return 0U;
    }

    // 将控制字节作为8位地址前缀发送，然后发送数据；只由显示任务调用
    if (HAL_I2C_Mem_Write(&hi2c1,                // OLED连接的I2C1
                          s_oledAddress,        // 已探测到的设备地址
                          control,              // 命令0x00或像素数据0x40
                          I2C_MEMADD_SIZE_8BIT,  // 控制字节长度为8位
                          (uint8_t *)data,      // HAL签名非const，发送过程不修改数据
                          size,                 // 待发送字节数
                          30U) != HAL_OK)       // 最多等待30ms
    {
        return 0U;
    }
    return 1U;
}

/** @brief 上游I2C初始化回调，总线由CubeMX初始化；遵循上游0成功约定。 */
static uint8_t Oled_IicInit(void)
{
    if ((s_oledAddress != 0U) && (hi2c1.Instance == I2C1))
    {
        return 0U;
    }
    return 1U;
}

/** @brief 上游要求的资源回调，本模块不反初始化共享I2C或操作额外GPIO。 */
static uint8_t Oled_UnusedResource(void)
{
    return 0U;
}

/** @brief 四线OLED没有独立复位或SPI数据选择脚，此回调不操作硬件。 */
static uint8_t Oled_UnusedPin(uint8_t value)
{
    (void)value;
    return 0U;
}

/** @brief 本硬件不支持OLED SPI，误进入SPI路径时向上游返回失败。 */
static uint8_t Oled_UnusedSpiWrite(uint8_t *data, uint16_t size)
{
    (void)data;
    (void)size;
    return 1U;
}

/** @brief 上游I2C写回调，检查地址并把项目1成功转换为上游0成功。 */
static uint8_t Oled_IicWrite(uint8_t address, uint8_t control, uint8_t *data, uint16_t size)
{
    if ((address == s_oledAddress) && (BSP_OledWrite(control, data, size) == 1U))
    {
        return 0U;
    }
    return 1U;
}

/** @brief 上游延时回调，仅在运行中的显示任务内调用，让出CPU。 */
static void Oled_DelayMs(uint32_t milliseconds)
{
    TickType_t ticks = pdMS_TO_TICKS(milliseconds);

    if (ticks == 0U)
    {
        ticks = 1U;
    }
    vTaskDelay(ticks);
}

/** @brief 上游调试回调不额外打印，OLED状态统一交给菜单串口输出。 */
static void Oled_DebugPrint(const char *const format, ...)
{
    (void)format;
}

/** @brief 上游配置函数0成功，本项目适配层返回1成功、0失败。 */
static uint8_t Oled_Configure(void)
{
    // 1.关闭显示后设置时钟、64行扫描和起始行，防止配置期间闪屏
    if ((ssd1315_set_display(&s_oledHandle, SSD1315_DISPLAY_OFF) != 0U) ||
        (ssd1315_set_display_clock(&s_oledHandle, 8U, 0U) != 0U) ||
        (ssd1315_set_multiplex_ratio(&s_oledHandle, 63U) != 0U) ||
        (ssd1315_set_display_offset(&s_oledHandle, 0U) != 0U) ||
        (ssd1315_set_display_start_line(&s_oledHandle, 0U) != 0U))
    {
        return 0U;
    }

    // 2.使用内部电荷泵、页寻址和128x64屏对应的行列扫描方向
    if ((ssd1315_set_charge_pump(&s_oledHandle, SSD1315_CHARGE_PUMP_ENABLE,
                                 SSD1315_CHARGE_PUMP_MODE_9P0V) != 0U) ||
        (ssd1315_set_memory_addressing_mode(&s_oledHandle,
                                            SSD1315_MEMORY_ADDRESSING_MODE_PAGE) != 0U) ||
        (ssd1315_set_segment_remap(&s_oledHandle, SSD1315_SEGMENT_COLUMN_ADDRESS_127) != 0U) ||
        (ssd1315_set_scan_direction(&s_oledHandle, SSD1315_SCAN_DIRECTION_COMN_1_START) != 0U) ||
        (ssd1315_set_com_pins_hardware_conf(&s_oledHandle, SSD1315_PIN_CONF_ALTERNATIVE,
                                            SSD1315_LEFT_RIGHT_REMAP_DISABLE) != 0U))
    {
        return 0U;
    }

    // 3.设置对比度和驱动电压，关闭滚动、闪烁和放大，保持稳定文本显示
    if ((ssd1315_set_contrast(&s_oledHandle, 0xCFU) != 0U) ||
        (ssd1315_set_precharge_period(&s_oledHandle, 1U, 15U) != 0U) ||
        (ssd1315_set_deselect_level(&s_oledHandle, SSD1315_DESELECT_LEVEL_0P77) != 0U) ||
        (ssd1315_deactivate_scroll(&s_oledHandle) != 0U) ||
        (ssd1315_set_fade_blinking_mode(&s_oledHandle, SSD1315_FADE_BLINKING_MODE_DISABLE, 0U) != 0U) ||
        (ssd1315_set_zoom_in(&s_oledHandle, SSD1315_ZOOM_IN_DISABLE) != 0U) ||
        (ssd1315_set_entire_display(&s_oledHandle, SSD1315_ENTIRE_DISPLAY_OFF) != 0U) ||
        (ssd1315_set_display_mode(&s_oledHandle, SSD1315_DISPLAY_MODE_NORMAL) != 0U))
    {
        return 0U;
    }
    return 1U;
}

/** @brief 任务中连接上游驱动回调、配置显示并清屏，返回1成功、0失败。 */
uint8_t BSP_OledInit(void)
{
    uint8_t row;

    // 1.上游初始化会延时，只允许在调度器运行后的任务里执行
    if ((__get_IPSR() != 0U) ||
        (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING))
    {
        return 0U;
    }
    (void)memset(&s_oledHandle, 0, sizeof(s_oledHandle));
    if (BSP_OledProbe() == 0U)
    {
        return 0U;
    }

    // 2.上游会检查全部回调，未使用的SPI和复位脚也必须提供明确实现
    s_oledHandle.iic_init = Oled_IicInit;
    s_oledHandle.iic_deinit = Oled_UnusedResource;
    s_oledHandle.iic_write = Oled_IicWrite;
    s_oledHandle.spi_init = Oled_UnusedResource;
    s_oledHandle.spi_deinit = Oled_UnusedResource;
    s_oledHandle.spi_write_cmd = Oled_UnusedSpiWrite;
    s_oledHandle.spi_cmd_data_gpio_init = Oled_UnusedResource;
    s_oledHandle.spi_cmd_data_gpio_deinit = Oled_UnusedResource;
    s_oledHandle.spi_cmd_data_gpio_write = Oled_UnusedPin;
    s_oledHandle.reset_gpio_init = Oled_UnusedResource;
    s_oledHandle.reset_gpio_deinit = Oled_UnusedResource;
    s_oledHandle.reset_gpio_write = Oled_UnusedPin;
    s_oledHandle.debug_print = Oled_DebugPrint;
    s_oledHandle.delay_ms = Oled_DelayMs;

    // 3.地址已由BSP探测，驱动内保持相同的8位地址，不新增硬件地址假设
    if ((ssd1315_set_interface(&s_oledHandle, SSD1315_INTERFACE_IIC) != 0U) ||
        (ssd1315_set_addr_pin(&s_oledHandle, (ssd1315_address_t)s_oledAddress) != 0U) ||
        (ssd1315_init(&s_oledHandle) != 0U) || (Oled_Configure() == 0U))
    {
        s_oledHandle.inited = 0U;
        return 0U;
    }

    // 4.保持8行小字布局，每页批量发送128字节，而不是逐字节刷新全屏
    for (row = 0U; row < 8U; row++)
    {
        if (BSP_OledWriteLine(row, "") == 0U)
        {
            s_oledHandle.inited = 0U;
            return 0U;
        }
    }
    if (ssd1315_set_display(&s_oledHandle, SSD1315_DISPLAY_ON) != 0U)
    {
        s_oledHandle.inited = 0U;
        return 0U;
    }
    return 1U;
}

/** @brief 用开源驱动的显存绘点接口生成当前行，再按页批量刷新。 */
uint8_t BSP_OledWriteLine(uint8_t row, const char *text)
{
    uint8_t column;
    uint8_t index;
    uint8_t bit;
    uint8_t glyph;
    uint8_t x;
    uint8_t pixels[128];

    if ((__get_IPSR() != 0U) || (s_oledHandle.inited == 0U) ||
        (row >= 8U) || (text == NULL))
    {
        return 0U;
    }

    // 1.只清除当前页，不影响其他行；保持上次布局和字形不变
    for (x = 0U; x < 128U; x++)
    {
        s_oledHandle.gram[x][row] = 0U;
    }
    for (column = 0U; (column < 21U) && (text[column] != '\0'); column++)
    {
        for (glyph = 0U; s_fontCharacters[glyph] != '\0'; glyph++)
        {
            if (s_fontCharacters[glyph] == text[column])
            {
                break;
            }
        }
        if (s_fontCharacters[glyph] == '\0')
        {
            glyph = sizeof(s_fontCharacters) - 2U; // 字库末尾为问号
        }
        for (index = 0U; index < 5U; index++)
        {
            for (bit = 0U; bit < 7U; bit++)
            {
                if ((s_fontColumns[glyph][index] & (1U << bit)) != 0U)
                {
                    if (ssd1315_gram_write_point(&s_oledHandle, column * 6U + index,
                                                  row * 8U + bit, 1U) != 0U)
                    {
                        return 0U;
                    }
                }
            }
        }
    }

    // 2.上游显存按列存储，提取当前页后使用既有总线接口批量发送
    for (x = 0U; x < 128U; x++)
    {
        pixels[x] = s_oledHandle.gram[x][row];
    }
    if ((ssd1315_set_page_address(&s_oledHandle, row) != 0U) ||
        (ssd1315_set_low_column_start_address(&s_oledHandle, 0U) != 0U) ||
        (ssd1315_set_high_column_start_address(&s_oledHandle, 0U) != 0U))
    {
        return 0U;
    }
    return BSP_OledWrite(0x40U, pixels, sizeof(pixels));
}
