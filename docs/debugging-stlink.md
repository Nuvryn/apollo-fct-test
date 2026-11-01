# VS Code / ST-Link 调试

本配置面向阿波罗V1、STM32H743IIT6，使用 Cortex-Debug + Zephyr SDK OpenOCD。
启动固件没有bootloader，Flash入口为0x08000000。

## 准备

1. 安装VS Code扩展 `marus25.cortex-debug`（工程已加入推荐扩展）。
2. 在VS Code中打开仓库根目录，不要只打开单个C文件。
3. 安装可正常使用的ST-Link USB驱动，给板子正常供电。
4. 系统环境变量需包含：
   - `ZEPHYR_BASE`：Zephyr源码目录。
   - `ZEPHYR_SDK_INSTALL_DIR`：SDK根目录，含 `hosttools/openocd`。
   - `GNUARMEMB_TOOLCHAIN_PATH`：ARM GCC根目录，含 `bin/arm-none-eabi-gdb.exe`。
   - 使用现有 `ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb`；cmake和ninja在PATH中。
   修改系统环境变量后需要完全退出并重新启动VS Code。

## 接线

| ST-Link 信号 | 板端连接 |
|---|---|
| SWDIO | PA13 / SWDIO |
| SWCLK | PA14 / SWCLK |
| GND | GND |
| VTref | 板端3.3V参考电压，具体按调试器型号说明连接 |
| NRST | 可连接复位信号，当前默认使用软件复位 |

开发板独立供电，VTref是否为输入需按调试器型号确认。
PA9/PA10连接的CH340仍作为Shell串口，与SWD分开。

## F5：构建、烧录并调试

1. 在“运行和调试”中选择 **ST-Link: Build, flash and debug**。
2. 设置断点，按F5。
3. VS Code先运行configure任务合并 `prj.conf` 和 `debug.conf`，再运行build任务。
4. Cortex-Debug启动OpenOCD，连接ST-Link、下载ELF并复位运行，停在 `main`。
5. F10单步跳过、F11单步进入、Shift+F11跳出、F5继续。

首次构建较慢，后续增量编译。也可Ctrl+Shift+B只构建而不连接硬件。
调试ELF：`build-debug/zephyr/zephyr.elf`。
`build-debug/compile_commands.json`自动导出，`-Og`优化、断言和Zephyr线程信息已启用。
现有 `build-firmware` 和 `.clangd` 默认索引设置保留；如需索引调试配置，
可将 `.clangd` 的 CompilationDatabase 改为 `build-debug`。

串口终端保持115200/8N1/无流控。CPU停在断点时Shell和线程也会暂停，继续运行后再输入命令。
例如在 `fct_run_led`、`fct_run_dma2d` 或 `support_tls_selftest` 设置断点，再通过串口触发对应测试。
注意暂停会影响外部通信及超时测量，单步过程不用于判断实时性能。

## 附加到已有固件

选择 **ST-Link: Attach (matching debug ELF required)**。
此入口不触发构建、不下载、不主动复位，但连接后会暂停CPU，需F5继续。
必须保证板内程序与 `build-debug/zephyr/zephyr.elf` 完全匹配，通常先用上述F5入口烧录一次。
若板内是另一构建的固件，需修改附加配置的executable指向对应ELF，不能混用符号。

## 配置说明与排查

- `.vscode/launch.json`：下载调试与附加两个入口，启用OpenOCD的Zephyr线程插件。
- `.vscode/tasks.json`：process任务，configure成功后才编译，构建失败不会继续烧录。
- `debug.conf`：调试用Kconfig片段。
- `debug/stlink-stm32h743.cfg`：ST-Link HLA SWD、单核、双Flash bank、1MHz SWD。
  通过覆盖reset-init速度，避免上游脚本复位时自动升到4MHz。
- 当前使用 `reset_config none`，不依赖NRST；如程序进入低功耗等导致无法连接，
  可在连接NRST后将其改为 `reset_config srst_only srst_nogate connect_assert_srst`，尝试复位下连接。
- 找不到OpenOCD/GDB：检查上述环境变量及SDK目录结构；本配置使用SDK自带OpenOCD，不依赖PATH中的openocd。
- 找不到ST-Link：检查USB驱动、电缆、接地与板端供电，关闭其他占用调试器的程序。
- 不停在main：Zephyr驱动初始化发生在main之前，先查看串口启动日志；
  可以临时移除runToEntryPoint、设置breakAfterReset=true，从复位开始排查。
- 线程列表需要内核已经初始化；早期启动阶段没有完整线程信息属于正常现象。

该入口直接调用工程内OpenOCD配置，不依赖外部板级目录不完整的默认west OpenOCD runner。
未执行硬件连接、实际烧录或断点命中验证；已完成OpenOCD配置解析及Zephyr插件识别检查。
