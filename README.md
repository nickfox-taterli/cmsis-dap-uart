# UART CMSIS-DAP 折腾项目

这是一个把 STM32L053 当作 **UART 后端 CMSIS-DAP 调试器** 的折腾项目.

目标不是做一个高速,稳定,量产级调试器,而是验证"用一个普通 MCU 通过 GPIO bitbang SWD,再用 UART 和 OpenOCD 通信"这条路能不能跑通.结论是:能跑,能识别 STM32F407VG,能读写 SRAM,能擦写和校验 Flash,但是速度很慢,只适合折腾玩.

## 对应的 OpenOCD

需要配套使用这个 OpenOCD 仓库:

```text
https://github.com/nickfox-taterli/openocd
```

本工程依赖里面的 `cmsis-dap` UART backend.上游 OpenOCD 默认没有这个 UART 后端,直接拿官方 OpenOCD 跑是不行的.

## 当前硬件

探针 MCU:

```text
STM32L053R8
```

目标 MCU:

```text
STM32F407VG
```

SWD 接线:

| 信号 | 探针 GPIO |
| --- | --- |
| SWCLK | PC3 |
| SWDIO | PC2 |
| nRESET | PC0 |
| GND | 共地 |
| 目标电压 | 3.3V |

主机和探针之间通过 UART 通信.当前配置默认串口是:

```text
/dev/ttyACM0
```

## 使用方式

先编译并烧录探针固件:

```sh
cmake --build build -j
st-flash --reset write build/firmware.bin 0x08000000
```

然后用配套 OpenOCD 连接目标板:

```sh
/root/code/openocd/src/openocd \
  -s /root/code/openocd/tcl \
  -f openocd-cmsis-dap-uart.cfg
```

冒烟测试:

```sh
/root/code/openocd/src/openocd \
  -s /root/code/openocd/tcl \
  -f openocd-cmsis-dap-uart.cfg \
  -c 'init' \
  -c 'halt' \
  -c 'mdw 0x08000000 1' \
  -c 'shutdown'
```

## 烧录示例

当前更可靠的流程是 `init -> halt -> flash`,不要依赖 `reset halt`.

示例:

```sh
/root/code/openocd/src/openocd \
  -s /root/code/openocd/tcl \
  -f openocd-cmsis-dap-uart.cfg \
  -c 'init' \
  -c 'halt' \
  -c 'flash probe 0' \
  -c 'flash write_image erase firmware.bin 0x08000000 bin' \
  -c 'verify_image firmware.bin 0x08000000 bin' \
  -c 'shutdown'
```

## 速度和限制

当前配置把 SWD 速度固定在:

```text
adapter speed 10
```

也就是 10 kHz.很慢,是真的很慢.

实测情况:

| 速度 | 状态 |
| --- | --- |
| 10 kHz | 稳定,能 init/halt/读写 SRAM/擦写 Flash |
| 50 kHz | 部分场景可 examine,但 reset/烧录路径不够稳 |
| 100 kHz | 会出现 DPIDR 读错 |

已知限制:

- 这是 GPIO bitbang SWD,不是高速硬件 SWD.
- UART CMSIS-DAP packet 目前是 64 字节.
- SWO 没有硬件设计,因此不实现.
- JTAG 不实现,只做 SWD.
- `reset halt` 当前不可靠,建议使用 `halt` 后烧录.
- 适合学习,验证,折腾,不适合生产烧录或日常高频调试.

## 移植提示

如果你要移植到自己的板子,需要替换这些地方:

1. `Core/Src/swd.c`
   - 替换 `SWCLK_PORT/SWCLK_PIN`
   - 替换 `SWDIO_PORT/SWDIO_PIN`
   - 替换 `RST_PORT/RST_PIN`
   - 如果不是 STM32 LL GPIO,需要替换 GPIO 输入/输出/模式切换实现

2. `Core/Src/init.c`
   - 替换 UART 外设,TX/RX 引脚,时钟配置和波特率配置
   - 当前 OpenOCD 配置默认 `cmsis_dap_uart baud 1000000`

3. `CMakeLists.txt`
   - 替换 MCU 型号宏
   - 替换启动文件
   - 替换 linker script
   - 替换 CMSIS/LL 驱动路径

4. `openocd-cmsis-dap-uart.cfg`
   - 替换串口路径:
   - 替换目标芯片配置:

## 当前验证状态

在当前硬件上已经验证:

- OpenOCD 能通过 UART CMSIS-DAP 打开探针
- 能读到 STM32F407VG 的 `SWD DPIDR 0x2ba01477`
- 能识别 Cortex-M4
- 能 halt
- 能读写 `0x20000000` SRAM
- 能擦除,写入,校验 STM32F407VG Flash

这是五一休假感觉也没什么做,手边只有几个杜邦线,那就折腾玩玩.