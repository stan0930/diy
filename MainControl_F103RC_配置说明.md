# 主控板 CubeMX 配置说明

打开同目录的 `MainControl_F103RC.ioc` 即可查看和修改配置。本文件依据所提供的单页主控原理图建立，主控为 STM32F103RCT6，LQFP64。

## 使用方法

1. 使用 STM32CubeMX 打开 `.ioc` 文件。
2. 在 Project Manager 中确认工程保存位置。工程默认选择 Keil MDK-ARM；如果使用 STM32CubeIDE，可在 Toolchain / IDE 中切换。
3. 点击 GENERATE CODE 生成 HAL 初始化工程。需要 STM32Cube FW_F1 V1.8.7 固件包，本机已安装。
4. 添加应用程序和外部器件驱动后，再进行板上调试。

该文件由本机 STM32CubeMX 6.19.0 保存，并已重新加载、生成代码核对。旧版本 CubeMX 可能要求迁移，建议使用相同或更新版本。

## 时钟与默认软件参数

原理图确定了引脚连接和 MCU 外部晶振；以下通信速率和 PWM 频率属于可修改的软件默认值，并非原理图给定值。

| 项目 | 配置 |
| --- | --- |
| MCU 时钟 | X2：8 MHz HSE 晶体，PLL ×9，SYSCLK/HCLK 72 MHz |
| 总线 | APB1 36 MHz；APB2 72 MHz；TIM1/2/3/4 时钟 72 MHz |
| ADC 时钟 | APB2 ÷6 = 12 MHz |
| USART1/2/3 | 115200 bit/s，8 数据位，无校验，1 停止位，无硬件流控 |
| CAN | 正常模式，500 kbit/s，分频 4，BS1=15 TQ，BS2=2 TQ，SJW=1 TQ；采样点约 88.9% |
| I2C1/2 | 100 kHz，7 位地址 |
| SPI2 | 全双工主机，8 位，MSB 优先，Mode 3，软件片选，2.25 MHz |
| 加热 PWM | TIM2_CH1，20 kHz，PSC=0、ARR=3599，初始 CCR=0 |
| 电机 PWM | TIM4_CH3/CH4，20 kHz，PSC=0、ARR=3599，初始 CCR=0 |
| 蜂鸣器 PWM | TIM1_CH1，4 kHz，PSC=71、ARR=249，初始 CCR=0 |
| 编码器 | TIM3，TI12 双通道编码器模式，16 位计数，输入滤波 6 |

蓝牙模块上的 X1=16 MHz 是蓝牙芯片自身的晶振，不作为 STM32 的 HSE。

## 引脚对照

| MCU 引脚 | 原理图网络 | CubeMX 功能 |
| --- | --- | --- |
| PA0 | PIDPWM | TIM2_CH1，加热 PWM |
| PA1 | MOTOR_ON | 推挽输出，初始低电平；原理图中实际控制风扇 MOS 管 |
| PA2 | BL-RXD | USART2_TX，发送至蓝牙模块 RXD |
| PA3 | BL-TXD | USART2_RX，接收蓝牙模块 TXD |
| PA4 | HEAT_I_ADC | ADC1_IN4，加热电流 |
| PA8 | BUZZ | TIM1_CH1 |
| PA9 / PA10 | UART1_TX / UART1_RX | USART1_TX / RX |
| PA11 / PA12 | MCU_CAN_RX / MCU_CAN_TX | CAN_RX / TX |
| PA13 / PA14 | SWDIO / SWCLK | SWD 调试下载 |
| PB0 | BOARD_ADC | ADC1_IN8，板温 NTC |
| PB1 | LIQUID_ADC | ADC1_IN9，液温 NTC |
| PB4 / PB5 | M1_ENC_A / M1_ENC_B | TIM3_CH1 / CH2，部分重映射 |
| PB6 / PB7 | OLED_SCL / OLED_SDA | I2C1_SCL / SDA |
| PB8 / PB9 | MOTOR1 / MOTOR2 | TIM4_CH3 / CH4，DRV8870 输入 |
| PB10 / PB11 | I2C2_SCL / I2C2_SDA | I2C2，共接 EEPROM 和 DS3231M |
| PB12 | LSM_NSS | 推挽输出，初始高电平，SPI 片选无效 |
| PB13 / PB14 / PB15 | SPI2_CLK / SPI2_MISO / SPI2_MOSI | SPI2_SCK / MISO / MOSI |
| PC0 | 24V_ADC | ADC1_IN10；代码标签使用 VIN24_ADC，避免数字开头的宏名称 |
| PC2 | FAULT_RST_N | 开漏输出，初始释放为高电平，外部 R36 上拉 |
| PC3 | HEAT_FAULT_N | EXTI3，下降沿，无内部上下拉 |
| PC4 / PC5 | LSM_INT1 / LSM_INT2 | EXTI4 / EXTI5，上升沿 |
| PC6 / PC7 / PC8 / PC9 | KEY1 / KEY2 / KEY3 / KEY4 | 输入上拉，按下为低电平，轮询读取 |
| PC10 / PC11 | MCU_485_TX / MCU_485_RX | USART3_TX / RX，部分重映射 |
| PC12 | DS_INT | EXTI12，下降沿，外部 R12 上拉 |
| PD0 / PD1 | X2 晶振 | HSE 输入 / 输出 |

保留 SWD，关闭 JTAG，释放 PB4 供编码器使用。未连接的普通 I/O 保持未分配。BOOT0、NRST 和电源连接由硬件电路决定；未启用内部 RTC 或 LSE，时钟器件 DS3231M 通过 I2C2 访问。

## ADC 与中断

ADC1 配置为四通道连续扫描，DMA1_Channel1 循环模式，存储宽度为 16 位、地址递增，每个通道采样 239.5 个 ADC 周期。缓冲区顺序如下：

| 下标 | 通道 | 网络 |
| --- | --- | --- |
| 0 | ADC1_IN4 | HEAT_I_ADC |
| 1 | ADC1_IN8 | BOARD_ADC |
| 2 | ADC1_IN9 | LIQUID_ADC |
| 3 | ADC1_IN10 | VIN24_ADC |

已启用 ADC DMA、三个 USART、CAN RX0/错误、传感器和故障输入的中断。HEAT_FAULT_N 的 EXTI3 抢占优先级为 0，其余上述外设中断为 5。未加入 FreeRTOS。

## 应用代码仍需实现

`.ioc` 提供引脚、时钟及外设初始化，不包含温控、调速和通信协议程序，也不包含 OLED、EEPROM、DS3231M、LSM6DSM 或蓝牙模块驱动。

- ADC 使用前需执行校准，并通过 `HAL_ADC_Start_DMA` 启动采样；缓冲区至少包含 4 个 `uint16_t` 元素。
- 编码器需通过 `HAL_TIM_Encoder_Start` 启动；PWM 需通过 `HAL_TIM_PWM_Start` 启动。生成代码不会自动启动这些功能，所有 PWM 初始比较值为 0。
- CAN 需配置接收过滤器、启动 CAN，并按需启用接收通知；串口接收也需由应用启动。RS485 使用 MAX13487 自动方向器件，原理图没有 MCU 控制的 DE 引脚。
- LSM6DSM 中断脚的输出极性需与本配置的上升沿触发一致。
- 加热故障回调、停止加热逻辑和故障复位策略需在应用中实现。PC2 初始释放，不在启动时自动清除硬件故障锁存。此处按原理图选择开漏输出，实际复位时序需结合保护电路调试。
- NTC 温度换算需依据实际热敏电阻的阻值曲线；不能仅由该原理图确定。

## 验证范围

已使用 CubeMX 重新打开最终文件并生成 HAL 初始化代码，核对四路 ADC Rank、DMA、72 MHz 时钟、USART3/TIM3 重映射、SWD、PWM 零占空比及 GPIO 初始状态。没有进行目标板实测或完整工程编译。
