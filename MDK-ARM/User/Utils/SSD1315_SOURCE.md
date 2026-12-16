# SSD1315 驱动来源

采用 [LibDriver/ssd1315](https://github.com/libdriver/ssd1315)，固定版本为
[`d0f0c80b5dd76207095292aa194741daa114fdf2`](https://github.com/libdriver/ssd1315/tree/d0f0c80b5dd76207095292aa194741daa114fdf2)。

`driver_ssd1315.c`、`driver_ssd1315.h` 和 `driver_ssd1315_font.h` 保持该版本原样，
许可证全文保存在 `SSD1315_LICENSE.txt`，原文件中的版权声明保留。

STM32 HAL 总线回调、128×64 配置、现有 5×7 菜单字库及页刷新封装位于
`User/Int/bsp_oled.c`。上游接口采用 0 成功，其回调沿用此约定；本项目公开的
`BSP_OledInit`、`BSP_OledWriteLine` 和总线接口均采用 1 成功、0 失败。

显示层保持每行 21 字符、8 行布局。通过上游 `ssd1315_gram_write_point` 将字形写入显存，
按页批量发送到 I2C1，避免逐像素发送和反复清屏。屏幕假定为 128×64，探测 7 位地址
0x3C 和 0x3D，硬件无独立复位线，驱动的复位回调不操作 GPIO。
