# 阿波罗开发板调试笔记

## 2026-10-25：Zephyr 直接启动构建

- 硬件依据：`hardware.md`，STM32H743IIT6 / 阿波罗 V1。
- 环境：Zephyr 4.4.2，ARM GCC 14.3.1，Ninja，SDK 1.0.1 主机工具。
- 本机 `apollo_stm32h743` 设备树的 DS0/DS1 与文档相反；项目 overlay 修正为 DS0=PB1、DS1=PB0。有效电平暂沿用基线的低有效，待实板核对。
- 无 boot 需求：删除所有 Flash 分区和 chosen 中的 code-partition，关闭 MCUboot 与 DT 分区装载，Flash 装载偏移为 0。
- 暂关闭 CAN 与未经 FMC 初始化的外部 SDRAM；USART1 使用 PA9/PA10、115200。
- 最小应用打印启动提示，尚未接入 OSAL/HAL/support 的真实实现。
- 构建：`cmake -G Ninja -DZEPHYR_FIRMWARE=ON -DBOARD=apollo_stm32h743 -S . -B build-firmware`，随后 `cmake --build build-firmware -j`。
- 验证：真实固件链接通过；ELF 的 `rom_start` 位于 `0x08000000`；Flash 区域为 2MB；生成 DTS 无分区与 code-partition，LED 引脚符合文档；生成 `compile_commands.json`。
- 未执行烧录和实板启动，HSE 25MHz、480MHz 时钟和 LED 有效电平仍需实板确认。

## 2026-10-25：串口测试程序首版

- 真实固件启用 Zephyr UART Shell 和 Shell 日志后端；独立 UART 日志后端关闭，避免破坏提示符。
- FCT 使用 OSAL 工作任务、互斥量和消息队列，GPIO/I2C 使用 HAL；Shell 与设备树转换集中在平台适配中。
- 引脚逐项按 hardware.md 核对：LED PB1/PB0；按键 PA0/PC13/PH2/PH3；I2C PH4/PH5。PH4/PH5 的 AF4 另与 H743IIT6 pinctrl 源码核对。
- 文档未说明按键有效电平和偏置：先使用浮空输入采集稳定释放电平，以变化和恢复判定；不能据此宣称有效电平已验证。
- LED 各闪三次，须人工确认；按键依次完成按下与释放；自动项只验证 GPIO 和 I2C 控制器就绪。
- OSAL 模板硬编码 Linux errno，Zephyr ETIMEDOUT/ENOTSUP 数值不同；改为目标 libc 的负 errno 常量，调用方不得依赖数值。
- 真实后端与骨架通过 CMake 选文件分离；runtime 仅支持一个长期任务，不提供非空任务删除。真实后端尚未进行实板时序验证。
- ARM GCC 首次高并行构建在 picolibc 数学库内部崩溃，降低至 -j2 后完成；主机 GCC 也曾出现临时系统头解析失败，-j1 重编通过，源文件未因此修改。
- 已有主机逻辑测试覆盖忙状态、批量过滤、错误后继续、人工确认、超时、取消、LED 清理、按键消抖、32位时间回绕和探测地址边界。
- 尚未进行烧录、串口 Shell 实际输入、LED/按键实测、I2C ACK 波形、真实 OSAL 等待/调度时序验证。

## 2026-10-26：lwIP 系统适配与软件回环

- 使用本地 lwip-2.2.1 源码，213 个 vendor 文件逐一比对 SHA256，无源码修改；保留 COPYING，移植文件与源码分离。vendor 禁止 Git 行尾转换以保证来源校验。
- 配置 NO_SYS=0，tcpip 独立线程；OSAL 扩为 4 个固定 4096B 任务槽，新增带句柄启动、当前任务与可嵌套单核 IRQ 临界区，实现信号量。任务槽不回收。
- 处理 lwIP timeout=0 与 OSAL 无等待语义差异，邮箱允许 NULL 消息。系统失败必须返回错误或按上游契约断言；ISR 邮箱投递尚不支持，后续 RX 需任务化。
- 上游 LWIP_PROVIDE_ERRNO 使用 ifdef 判断，不能定义成 0；保持未定义并启用 LWIP_ERRNO_STDINCLUDE，避免覆盖目标 libc errno。
- 原生 Zephyr 网络栈关闭；开启片内 RNG 与 HSI48 提供随机数。硬件资料中的 Ethernet 引脚已核对，但 PHY 地址、复位/strap 和 PG14 文本矛盾尚未核实，不启用 MAC/PHY。
- 新增 fct run lwip 自动项，实际运行 IPv4 UDP 127.0.0.1 软件回环并核对完整载荷；不宣称物理网口通过。
- 主机测试运行真实 lwIP/sys_arch：41 次 netconn UDP 回环、lwip_ 前缀 UDP socket 收发、收包超时、分配失败、满/空邮箱、NULL 消息、信号量等待、嵌套保护与资源回收。FCT 回归包含网络失败不能标记通过。
- Zephyr 固件已链接，未烧录验证；主机 OSAL 仅为 pthread 测试夹具，不代表 Linux 生产后端已实现。RNG 时钟、IRQ 临界区和实际调度还需实板确认。

## 2026-10-26：CAN1 首版测试

- 以 hardware.md 为准，overlay 从评估板 PD0/PD1 改为 PA11 RX、PA12 TX，AF9 已与 H743IIT6 pinctrl 核对；P10 选择 CAN，与 USB OTG 数据线互斥。USART1 USB 转串口继续作为管理通道。
- FDCAN 域时钟显式选择现有 25MHz HSE，clk-divider=1，默认经典 CAN 500kbit/s；该速率是测试默认，不是厂家硬件规定。关闭 CAN FD，开启 RTR 接收以匹配 HAL 帧契约。
- 内部回环使用 M_CAN LOOPBACK|LISTENONLY 组合，验证标准/扩展帧的 ID、格式、长度及变化载荷，不把结果当作收发器或物理总线通过。
- 外部 TX/RX 需要显式命令。TX 等待对端 ACK，RX 正常模式参与 ACK，超时/取消均停止控制器并清理过滤器和待发送项；RX 不把同 ID 的另一格式或 RTR 当作匹配数据帧。
- 新增 HAL 配置/启动/停止与 STOPPED/WARNING 状态；固定异步 TX/RX 上下文，IRQ 回调只更新静态事件，避免使用已经结束的测试栈。排队等待上限 1000ms，FCT 使用 20ms，防止无限排队阻塞停止。
- 主机 FCT 测试覆盖载荷/格式错误、无 ACK/收包超时、取消、bus-off、队列/过滤器错误、清理失败及参数边界。独立编译实际 HAL 后端，以 Zephyr API shim 测试转换、异步完成、池耗尽回收、部分过滤器回滚及旧 token 拒绝。
- 固件编译通过，尚未烧录实板。主机模拟不证明真实 IRQ 时序、内部回环、P10 跳线、电平、终端或外部对端通过。完整重编译可见上游 lwIP sockets.c 的条件编译 unused-function 警告，未修改上游源码。

## 2026-10-28：RGB LCD 初步接入

- 依据实验15与 hardware.md 配置 RGB565 引脚、1024×600 时序和 PB5 背光。
- FMC 独立 200MHz 内核时钟，SDCLK100MHz；启用 MPU 正常 RAM 属性与外部 NOLOAD 帧缓存。
- 保留厂家刷新计数677，记录其注释算术错误；此计数比64ms目标更保守。
- 新增 `fct run lcd` 七幅图案、人工确认、停止/超时及背光清理。
- 主机模拟不等于真实硬件结果；需接屏烧录检查颜色、时序、边框及稳定性。
- 验证：真实 Zephyr 固件、Zephyr/Linux 骨架编译、CTest 4/4 通过。
- 最终占用：Flash 130004B，内部 RAM 129840B，SDRAM 显存1228800B@0xC0000000；入口0x08000000。
- 全部新增 AF12/AF14 引脚已与 STM32H743IITx pinctrl 核对；保留上游 lwIP sockets.c 原有 unused-function 警告。

## 2026-10-28：DMA2D 接入与测试

- 新增RGB565 R2M填充、M2M行复制和CPU行读回HAL接口；Zephyr后端直接操作CMSIS寄存器。
- 使用32字节对齐AXI SRAM源暂存，显存整行clean/invalidate，避免DTCM源和缓存一致性问题。
- 每次传输100ms上限，检查TC/TE/CE，所有传输结束后复位，支持错误后再次使用。
- `dma2d` 自动验证全屏填充、非对齐矩形跨度及M2M数据；`lcd-dma2d` 人工显示图案。
- 真实固件编译、Zephyr/Linux骨架与CTest 5/5通过；Flash131480B，RAM136200B，SDRAM1228800B。
- 新增寄存器与cache主机shim验证，但尚未实板测试，不能宣称硬件DMA或点屏成功。

## 2026-10-29：Mbed TLS 3.6.6 加入编译

- 原生Zephyr模块适配4.x，故单独构建west的mbedtls-3.6，禁止同时开启原生Mbed TLS/PSA。
- 客户端编译TLS1.2/1.3，接入硬件熵源、k_calloc/k_free与单调毫秒时钟，保留证书时间验证。
- 上游CMake会建立MBEDTLS_CONFIG_FILE缓存，需显式设置缓存以确保专用配置生效。
- `fct run tls` 检查版本、SHA256、DRBG及SSL上下文创建，无网络握手。
- 堆改为96KiB，保留16KiB收发缓冲区；主机真实库测试覆盖失败清理和重试，CTest6/6通过。
- 固件Flash158704B/RAM204960B，显存不变；尚未实板运行，未验证服务器连接。

## 2026-10-29：切换 Zephyr 原生 Mbed TLS

- 按新选择移除独立3.6.6构建，改用Zephyr原生4.1.0与TF-PSA-Crypto。
- 原生配置通过Kconfig启用TLS1.2/1.3、PSA算法与硬件RNG，应用取消自定义平台钩子。
- `fct run tls` 改用PSA SHA256与随机数API；保持无网络握手的自检范围。
- Mbed TLS专用堆64KiB，系统堆32KiB，保留标准大小的收发缓冲区。
- 删除3.6专用真实库主机测试，保留FCT调度测试；原生库需通过固件编译与板端自检验证。
- 验证：原生固件、两平台骨架、CTest5/5通过；116个加密库编译项均不含3.6。Flash142184B、RAM202904B，显存不变。

## 2026-11-01：VS Code ST-Link 调试配置

- 新增Cortex-Debug下载/附加入口、顺序构建任务与独立debug.conf，输出到build-debug。
- 使用环境变量定位SDK OpenOCD及ARM GDB；SWD为1MHz，软件复位，不依赖NRST。
- OpenOCD0.12配置解析通过，Zephyr RTOS插件可识别hla_target；未连接实际硬件。
- 调试配置已启用-Og、线程感知与断言，编译数据库默认导出。
- build-debug固件编译通过（Flash205128B/RAM204288B），GDB批处理可解析main与_kernel符号；保留上游lwIP既有unused-function警告。

## 2026-11-01：修复 ST-Link V2 的 GDB 连接断开

- 复现GDB remote connection closed，服务端日志为Cortex-M PARTNO0、halt timeout、Flash auto_probe失败。
- ST-Link V2J37S7、目标电压约3.21V、SWD DPIDR0x6ba02477；降低至100kHz仍失败。
- 确认NRST接线后，复位下连接可读到Cortex-M7 r1p1与CPUID0x411fc271。
- 仅connect_assert_srst仍会在GDB连接前重新运行；补充OpenOCD init/reset halt后GDB连接成功。
- 下载入口改用DAP SWD、NRST复位下连接与提前暂停；保留不主动复位的独立附加入口。
- 最终请求1MHz（V2实际950kHz），GDB读取CPUID、PC/SP并detach成功；未擦写Flash，未验证main断点。
- 已关闭诊断OpenOCD服务，避免占用下一次VS Code调试连接。

## 2026-11-01：EEPROM 有限读写测试

- 用户报告LCD实板通过，I2C0x50已ACK；新增AT24C02只读与显式写入/恢复测试。
- 固定0xf8..0xff，备份后写55/AA/地址图案，最后恢复并验证，自动批次跳过。
- 错误或取消后仍恢复；恢复失败结果保留原始8字节备份。
- 主机覆盖部分写入、写保护、超时、恢复失败与取消；5/5通过，普通/调试固件编译通过。
- 未执行新固件烧录或板端EEPROM读写；测试期间掉电或复位仍可能丢失原页。

## 2026-11-01：LCD 显示 FCT 日志

- 用户报告EEPROM实板测试通过；新增 `fct lcd-log on/off/clear/test`。
- USART1输出同时镜像到LCD，ASCII64列29行，PASS绿色、FAIL红色，长行折行与历史滚动。
- LCD/DMA2D用例占用屏幕时暂停绘制但继续记日志，结束后恢复；开关命令只在idle受理。
- 字体提取自Public Domain Unscii-8，不引入LVGL运行时；仅镜像FCT输出，不含启动横幅/Zephyr LOG。
- 普通/调试固件、两平台骨架和主机测试6/6通过；本次未烧录或重新写入EEPROM。


## 2026-11-01 LVGL 与 DMA2D 刷新对比

- 用户确认 LCD 日志实际显示通过。
- 接入工作区 LVGL 9.5.0，新增 `fct run lvgl-cpu` / `fct run lvgl-dma2d`。
  相同 60 帧卡片文字场景，软件绘制不变，只切换显存拷贝路径；输出总耗时与 flush 耗时，
  完成后逐行回读比对像素，再等待人工确认。测试期间暂停 LCD 日志。
- 绘制缓冲 1200KiB、LVGL 堆 64KiB 放入 SDRAM；普通固件 Flash 385500B、
  片内 RAM 209976B、SDRAM 2523136B。链接器重新安排显存位置，不能继续假设它固定在 SDRAM 基址。
- DMA2D 新增整宽多行拷贝；完成等待从 1ms 睡眠改为 1us 轮询，保留错误/超时复位。
  轮询不等于异步释放 CPU，单显存也不保证无撕裂。
- 主机测试 6/6、Zephyr/Linux 骨架通过；板端画面和性能待下载新固件验证。
- 操作、测量边界与资源分布见 [lvgl-dma2d.md](lvgl-dma2d.md)。


## 2026-11-01 LVGL 屏幕帧计数与 FPS

- 用户反馈 CPU/DMA2D 体感区别不明显，新增屏幕模式、Frame 当前帧/60、Processing FPS、
  平均 frame/flush 微秒显示。运行时显示此前完成帧的均值；完成后保留 DONE 汇总直到人工确认。
- 汇总额外绘制一次，不计入 60 帧耗时；仍校验汇总画面与显存像素一致。串口同步输出 Processing FPS。
- FPS 仅表示软件绘制和同步搬运处理速度，不代表面板刷新率；本阶段仍仅对比显存搬运加速。
- 普通版/调试版固件编译通过，尚未下载验证新统计栏。普通版 Flash 386096B，RAM 209976B。


## 2026-11-01 LVGL 原生 DMA2D 填充/混合绘制对照

- 用户实测旧搬运对比：CPU 20.0 FPS（平均 frame 49892us / flush 27014us），
  DMA2D 19.6 FPS（50847us / 27880us），当前搬运路径未见收益。
- 新增 `lvgl-draw-cpu` / `lvgl-draw-dma2d`，相同矩形和半透明背景场景，均 CPU flush；
  原生绘制单元在 FCT worker 中切换，打印计时阶段实际 DMA2D transfer 次数。
  原有两个搬运命令保持软件绘制。
- 原生后端增加同步包装，检查硬件错误及 100ms 超时，复位停止后续写入；
  处理目标缓存边缘保护，绘制缓冲多预留一行 guard。未修改外部 LVGL 源码。
- 额外软件参考帧放 SDRAM，计时后比较软件/硬件画面（RGB565 每通道容许一量化步），
  然后恢复 DONE 统计并回读显存验证。不把校验计入性能数据。
- 普通版 Flash 389580B，片内 RAM 210200B，SDRAM 3753984B；
  普通版/调试版编译通过，主机测试 7/7 通过。保留既有 lwIP 未使用函数告警。
  从固件反汇编确认四条原生 fill/image 调用路径均经过超时包装。
- 本次未烧录，新测试尚无板端画面和性能结果。调用私有 LVGL 9.5 结构，升级需复核。


## 2026-11-01 LVGL 局部刷新与中断 DMA2D

- 新增 lvgl-partial-cpu / lvgl-partial-dma2d：PARTIAL 模式、两块 80KiB SDRAM 绘制缓冲，
  初始化画面不计时；300 次小卡片移动只重绘脏区，统计文字每30次更新。
- IRQ DMA2D 异步矩形搬运，回调启动即返回；LVGL 等待时通过信号量阻塞，ISR 不调用 LVGL。
  绘制另一缓冲可与搬运重叠，每次更新最后一块显式排空，计时包含完成等待。
- 缓存维护限于矩形触及的缓存行，100ms 超时/错误停止并复位，释放源缓冲前确保写入终止。
  应用 Kconfig 为 H743 保留150个外部中断向量，以接入 IRQ90；未改动硬件引脚。
- 开启线程运行统计，输出 UI 线程执行时间、CPU 空闲占比、传输块数/字节数及阻塞等待时间。
  优先级18、周期20ms的轻量探针统计采样数、错过周期和最坏延迟；线程退出后再读取共享统计。
  未被调度的期限也计入 missed，避免 CPU 路径零采样掩盖饥饿情况。
- 最终全屏校验不计时，逐块比对源数据和显存；测试期间暂停日志，结束后保持原恢复行为。
- 普通版 Flash 394988B、片内 RAM 211944B、SDRAM 3917824B；普通版和调试版构建通过。
  主机测试8/8通过（新增IRQ提前完成、错误/超时复位、窄矩形步长及缓存边界等）。
- 本次未烧录，性能和显示效果待板端验证；操作见 [lvgl-partial-refresh.md](lvgl-partial-refresh.md)。


## 2026-11-01 RGB 屏触摸与 LVGL 指针输入

- 用户确认局部刷新 IRQ-DMA2D 像素校验与画面通过：300次更新298ms、UI线程206743us、
  CPU空闲30.4%，后台14次/零错过/最大迟到2ms；CPU对照310.2ms、空闲0%、后台零次/错过15次。
- 按硬件表和厂家实验31核对触摸：PH6 SCL、PI3 SDA、PI8低有效复位、PH7中断输入，
  独立GPIO-I2C，与PH4/PH5 EEPROM总线分开。增加开漏GPIO-I2C和控制引脚设备树绑定。
- 新增 hal_touch FT兼容0x38识别与GT产品ID0x14/0x5d识别；按厂家0x7016横屏约定和
  GT现存分辨率转换坐标，不改控制器持久配置，未知/越界/总线错误不判通过。
- 新增 `fct run touch`：先松手，再点四角和中心5个靶点；必须触发LVGL CLICKED，
  最后等待串口人工确认。输入设备仅存在于本测试中，结束前删除以免影响性能测试。
- FT/GT协议主机测试覆盖识别、方向、按下松开、ready确认、两个GT地址、写失败和越界等。
  全部9项主机测试通过，普通/调试固件与Zephyr/Linux骨架构建通过；既有lwIP告警保留。
- 普通固件Flash408692B，片内RAM212136B，SDRAM3999744B；本次未烧录，触摸实际型号及坐标方向待验证。
  详见 [touch-tests.md](touch-tests.md)。


## 2026-11-01 GT911 范围检查修复

- 板端识别到GT911@0x14，但初始化返回-134（picolibc ENOTSUP）。
  对应代码是配置分辨率不等于1024x600/600x1024时拒绝，原生坐标空间与显示像素数绑定过严。
  实际原生范围尚未知，补充成功/失败日志的raw尺寸。
- 允许有效GT原生范围（每轴2..4096），按长轴对应横轴的方向约定交换后，
  用端点比例映射到1024x600；先检查原始越界，不改触摸控制器配置。
  原生范围为零或异常时仍返回ENOTSUP，必须根据新日志继续排查。
- 主机增加800x480与480x800缩放、中心/边缘/原点和原生越界回归验证。
  板端识别、实际尺寸与五靶点映射效果待重新下载验证。


## 2026-11-01 GT911 配置区0x0诊断与当前范围读取

- 新板端日志GT911@0x14的raw=0x0，证明前次尺寸放宽不是这次零值问题的解决办法。
- 核对Goodix编程手册：0x8048是配置尺寸，0x8146/0x8148是当前输出X/Y尺寸，0x8144是固件版本。
  原代码只读取配置区，改成优先读取当前输出区，最多3次、间隔20ms；保留配置区有效值作后备。
- 输出runtime、selected、cfg、source、cfg_error及FW，便于确认是配置区零值还是当前输出也异常。
  不假定1024x600作为零值后备，不上传配置表，不照搬例程控制命令。
- 主机补充配置区零/当前范围有效、两边都零拒绝、当前区零/有效配置后备及有限重试回归。
  普通和调试构建通过。尚未烧录，当前输出尺寸和触摸工作状态待新版板端日志确认。
