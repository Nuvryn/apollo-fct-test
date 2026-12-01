# apollo-fct-test

正点原子阿波罗 V1（STM32H743IIT6）硬件功能测试与 Zephyr 学习工程。当前已接入串口 Shell、统一测试调度、LED/按键交互测试、GPIO/I2C 控制器诊断及经典 CAN 内部/外部测试。全部硬件覆盖仍在逐项实现中。

## 固件构建

环境变量：`ZEPHYR_BASE` 指向源码；`ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb`；`GNUARMEMB_TOOLCHAIN_PATH` 指向 ARM GCC；`ZEPHYR_SDK_INSTALL_DIR` 提供 SDK 主机工具。本机验证环境为 Zephyr 4.4.2、ARM GCC 14.3.1、SDK 1.0.1。

```powershell
cmake -G Ninja -DZEPHYR_FIRMWARE=ON -DBOARD=apollo_stm32h743 -S . -B build-firmware
cmake --build build-firmware -j 2
```

板级定义随工程保存在 `boards/alientek/apollo_stm32h743/`，固件构建在加载 Zephyr 前将工程根目录加入 `BOARD_ROOT`，无需向 Zephyr 源码目录复制板级文件。这 6 个文件直接来自用户另一台 PC 使用的板级目录，保留原始内容；工程级 `boards/apollo_stm32h743.overlay` 根据 `docs/hardware.md` 覆盖其引脚和分区，并配置 SDRAM、显示等测试资源。无 boot，应用从内部 Flash `0x08000000` 直接启动。固件位于 `build-firmware/zephyr/zephyr.elf`、`zephyr.hex`、`zephyr.bin`；bin 烧录地址为 `0x08000000`。

默认导出 `build-firmware/compile_commands.json`，`.clangd` 使用此目录。真实固件不使用假 SDK 头。编译成功不代表实板测试通过。

真实固件的 CMake 配置会自动生成 `<构建目录>/apollo-fct-test.code-workspace`。使用上面的命令时，生成文件为 `build-firmware/apollo-fct-test.code-workspace`；在 VS Code 中选择“文件 → 从文件打开工作区”打开它，即可同时浏览应用、Zephyr 源码和依赖模块。生成逻辑从当前 CMake 配置读取工程、Zephyr、West 模块和实际编译器路径，并为 clangd 指定本次构建的编译数据库及后台索引，无需固定应用和 Zephyr 的相对位置。常规 West `modules/` 目录合并为一个根目录，位于其外的模块单独加入。

换电脑后先设置本机 Zephyr/工具链环境变量，再重新运行固件 CMake 配置并打开新生成的工作区，不要复制旧电脑的构建目录。工作区生成文件位于已忽略的构建目录内；Git 只保存 `cmake/vscode_workspace.cmake` 和模板。首次打开可执行 `clangd: Restart language server` 并等待后台索引完成。工作区生成不会改写 VS Code 全局配置；此前提到的 GCC 专用参数过滤仍由 clangd 配置处理。

生成的工作区将 CMake Tools 活动工程固定为应用目录，并通过 `cmake.exclude` 排除用于阅读的 Zephyr、modules 等根目录，避免浏览内核文件时误切换构建工程。它还把本次成功配置所用的 Zephyr、GNU ARM 和 SDK 环境保存到本机工作区的 `cmake.configureEnvironment`，后续通过 UI 配置时沿用这些路径；这些值不会写入仓库的通用设置。

应用文件夹和生成的多根工作区均将 CMake Tools 构建并行数限制为 2，与调试任务一致。若 Windows 下出现 `internal compiler error: Segmentation fault`，先用 `cmake --build build-firmware -j 2` 重试；这表示编译器异常退出，报出的头文件行号不一定是源码缺陷。若低并行仍在同一处稳定复现，保留完整编译命令和日志，再以 `-j 1` 检查并收集预处理源码，继续排查工具链。低并行构建通过只能说明当前未复现，不能单独证明原因为内存不足。

## 使用

USART1 PA9/PA10，115200、8N1、无流控；串口终端关闭本地回显。进入 `apollo:~$` 后：

```text
fct list
fct run all
fct results
fct run led
fct confirm pass
fct run keys
fct run lwip
fct run can-loopback
fct stop
```

批量执行只运行自动项；LED 需要观察确认，按键需要先释放全部按键再按提示操作。当前自动项只证明控制器就绪，不证明器件和线路功能正常。

命令、接线依据、覆盖边界和测试方法见 [test-program.md](docs/test-program.md)，调试过程见 [调试笔记](docs/apollo开发板调试笔记.md)。尚未烧录验证。

网络协议栈采用 lwIP 2.2.1，已实现基于 OSAL 的系统适配和 UDP/IPv4 软件回环自检；`fct run lwip` 不验证 MAC/PHY 或网线。Zephyr 原生 IP 栈保持关闭，物理网口新增 `fct run ethernet` 接入，待板端验证；连续发送抓包使用 `fct run ethernet-tx`（每秒UDP广播，`fct stop`结束），操作见 [ethernet-tests.md](docs/ethernet-tests.md)。来源、配置与后续硬件核对项见 [lwip-integration.md](docs/lwip-integration.md)。

CAN1 已按文档使用 PA11/PA12（P10），当前固件不可同时使用这些引脚的 USB OTG；USART1 USB 转串口不受影响。`fct run can-loopback` 只验证控制器内部标准/扩展帧；外部收发通过 `fct can tx/rx` 显式指定参数，不会自动执行。命令、接线及判定范围见 [can-tests.md](docs/can-tests.md)，尚未实板验证。

## 分层

接口来源：`D:/BaiduSyncdisk/coding-test/platform-framwork-template`。

- `osal/`、`hal/`、`support/` 为公共契约，不含 Zephyr 类型。
- 测试调度与测试步骤通过 HAL/OSAL 访问硬件和系统能力。
- `app/fct/shell.c` 使用 Zephyr 原生 Shell；fixture 适配将设备树转换为普通引脚描述。
- 真实固件通过 CMake 选择 `*_runtime.c` 后端；未覆盖的能力继续保留骨架，Linux 不提供真实测试运行环境。

架构细节及相对模板的适配边界见测试文档；模板架构、编码和提交规范位于 `docs/`。

## 离线骨架校验

以下产物为三个静态库，不是固件。未实现接口返回不支持、NULL 或文档说明的空操作，不能用于真实硬件测试。

```powershell
cmake -G Ninja -DPLATFORM=zephyr '-DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/arm-none-eabi.cmake' -S . -B build-zephyr
cmake --build build-zephyr -j 2
cmake -G Ninja -DPLATFORM=linux -S . -B build-linux
cmake --build build-linux -j 2
```

每个构建目录均导出 `compile_commands.json`；切换工具链时必须使用不同目录。Zephyr 离线校验使用 `cmake/zephyr_stubs/`，不可将其加入真实固件。

VS Code CMake Tools 默认按 `.vscode/settings.json` 在 `build-firmware` 中构建真实固件，指定 `ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb`，由 Zephyr 选择交叉工具链；不再加载仅用于骨架校验的 `cmake/toolchains/arm-none-eabi.cmake`。首次打开应用文件夹时，先让 VS Code 继承已配置好的 Zephyr、GNU ARM 和 SDK 环境，再通过 UI 执行 `CMake: Configure`；打开生成的多根工作区后，工作区会保存上述环境供 UI 使用。已有窗口需重新加载工作区以读取新设置，活动工程应为 `apollo-fct-test`。离线骨架校验使用上面的显式命令，并通过 `-DZEPHYR_FIRMWARE=OFF` 区分真实固件。

## 主机逻辑测试

```powershell
cmake -G Ninja -S tests -B build-tests
cmake --build build-tests -j 1
ctest --test-dir build-tests --output-on-failure
```

主机测试使用假时间和假硬件，只验证调度、状态及测试序列，不替代实板验证。

RGB LCD（7 寸 1024×600）：`fct run lcd`，详见 [LCD 测试](docs/lcd-tests.md)。

DMA2D：`fct run dma2d` 自动读回校验，`fct run lcd-dma2d` 显示图案并人工确认，详见 [LCD 测试](docs/lcd-tests.md)。

Zephyr 原生 Mbed TLS 4.1.0：`fct run tls` 验证库初始化，详见 [TLS 集成](docs/tls-integration.md)。

VS Code＋ST-Link：选择 `ST-Link: Build, flash and debug` 后按F5，见 [调试说明](docs/debugging-stlink.md)。

EEPROM：`fct eeprom read 0 32` 只读，`fct eeprom test` 测试最后一页并恢复，见 [EEPROM 测试](docs/eeprom-tests.md)。

LCD 测试日志：`fct lcd-log test` 查看示例，`fct lcd-log on|off|clear` 控制，详见 [LCD 日志](docs/lcd-log.md)。

LVGL 演示与 CPU/DMA2D 刷新对比见 [lvgl-dma2d.md](docs/lvgl-dma2d.md)。

局部刷新与异步 DMA2D 优化见 [lvgl-partial-refresh.md](docs/lvgl-partial-refresh.md)。

RGB 屏触摸测试见 [touch-tests.md](docs/touch-tests.md)。
