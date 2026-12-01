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

## 2026-11-01 LAN8720 实体网口接入 lwIP

- 用户确认上一版 GT911 触摸测试已正常。按实验61和硬件文档核对 RMII、PHY地址0、
  PCF8574 P7复位及PA2/PB11跳线冲突；独立实现当前HAL/lwIP适配，未复制厂家旧版协议栈。
- 新增 `fct run ethernet`、`fct net status` 和电脑端UDP载荷校验脚本。
  固定地址192.168.1.30/24，UDP端口5001；原 `fct run lwip` 仍仅测试软件回环。
- ETH DMA描述符和缓冲由链接器放入SRAM3，配置非缓存，共14016B；
  RX复制后归还DMA缓冲，TX同步发送有界等待，错误停止MAC并禁止复用。
  lwIP核心线程负责netif注册和链路变更，Zephyr原生ETH/IP驱动保持关闭。
- 测试结束后接口仍工作，可继续ping和查看插拔状态；停止测试只关闭UDP测试会话。
  当前是RX轮询和同步TX功能验证，不代表中断或吞吐量优化完成。
- 普通版、F5调试版、Zephyr/Linux骨架构建通过，compile_commands.json已生成。
  主机测试10/10通过，最后一次RX错误处理调整后重跑网口测试通过。
  电脑脚本本机UDP回环10包通过，并验证错误回包被拒绝。
- 普通固件Flash423096B、片内主RAM216048B、SRAM3 14016B、SDRAM3999744B；
  调试版Flash557044B、片内主RAM217448B。软件模拟不验证真实PHY或网线收发。
- 本阶段未烧录、未提交。待新版固件板端ping、UDP回显载荷核对和插拔链路验证通过，
  并由用户明确确认后提交；详细步骤见 [ethernet-tests.md](ethernet-tests.md)。

- 网口板端测试前按用户要求，将静态地址改为192.168.88.210/24；电脑示例地址改为192.168.88.10，UDP端口仍为5001。

## 2026-11-01 网口超时清理触发邮箱断言修复

- 板端已识别LAN8720 0007:c0f1，并协商100M全双工；尚未验证ping和UDP通过。
  UDP等待30秒后出现mailbox tryfetch断言，lwip_tcpip线程触发系统panic。
- 核对本地Zephyr kernel.h：k_msgq_get/put非阻塞空/满返回-ENOMSG，
  原OSAL只转换-EAGAIN/-EBUSY，导致lwIP清理空邮箱时断言。
  队列专用结果转换补齐-ENOMSG到OSAL_ERR_TIMEOUT，不改变互斥锁等对象的错误处理。
- 新增队列错误合同回归，主机11/11通过；普通与F5调试固件构建通过。
  未提交，需下载新版验证超时不再崩溃；ping不通仍需RX/TX状态定位，不宣称已经修复。

- 后续板端状态link=1/100M全双工，RX=0、TX=1且无已记录错误，仍不能确认物理收发成功。
  增加fct net status的实时MACCR、DMACSR、DMACRCR和四个RX DESC3快照；
  原HAL/DMA错误字段仅为故障快照，零值不能排除轮询模式下的DMA停滞。
  普通/调试构建和11项主机测试通过，待新版诊断日志，不提前认定根因或提交。
- 新版板端DMACSR=0x404（TBU/ETI），无RBU/RPS/FBE；MACCR接收和DMACRCR启动位均开启，
  四个RX DESC3=0x81000000仍归DMA。该快照不足以认定DMA卡死或RMII硬件故障。
  再增加MAC有效单播、CRC/对齐错误、MTL丢帧和MAC过滤配置诊断；普通/调试构建及网口主机回归通过。
  注意有效单播计数不包括ARP广播，需结合Ping、ARP表和错误计数分析。待板端日志，保持未提交。

## 2026-11-01 MAC内部回环分层诊断

- PC抓到自己发出的ARP，但无板端回复；用户随后提供的状态仍RX=0、TX=1。
  尚未收到明确的P8/P9拔下确认，不将此前建议当成已完成的硬件操作。
- 新增 `fct net loopback`，需接口已初始化且链路up、FCT空闲；互斥锁暂停其他MAC操作，
  切换100M全双工MAC内部回环，发送带序号100字节帧并完整比对，接收等待上限200ms。
  正常超时/成功均恢复原配置，HAL故障复位隔离；不经过PHY，不标记实体网口测试通过。
- 主机11项测试通过，补充回环成功、无回包、错误载荷和配置恢复路径；
  普通/调试固件构建通过。等待板端回环结果，未提交。

## 2026-11-01 MAC回环板端通过与PHY回环诊断

- 用户新版板端 `fct net loopback` PASS，RX从0变1且MAC有效单播计数1，证明此次内部DMA/MAC收发完整通过。
  尚无真实ARP或UDP通过结果，P8/P9具体处理状态仍未明确。
- 新增 `fct net phy-loopback`，复用完整载荷校验，关闭MAC内部回环、启用LAN8720近端回环，
  强制100M全双工，回读控制字确认，再测试RMII往返；恢复原PHY控制和MAC设置并重启原有自动协商。
- 核对Microchip LAN8720A手册Basic Control Register（https://ww1.microchip.com/downloads/en/DeviceDoc/00002165B.pdf）。
  主机11项通过，包括PHY回环成功/超时后控制字恢复；普通/调试构建通过，未提交，待实板PHY回环结果。

## 2026-11-01 PHY回环超时与调试器寄存器核验

- 用户实板再次MAC回环PASS，PHY近端回环-116；实体RX仍为0（总RX=1仅为内部回环）。
  尚不能直接归因于硬件损坏或软件引脚配置。
- 复用现有VS Code OpenOCD TCL 50001连接，只读GPIOA/B/C/G和SYSCFG：
  所有9个RMII/MDIO引脚均AF11、复用模式；PMCR=0x03800000，EPIS_SEL=4即RMII。
  未重新烧录或复位。为避免固件MDIO并发，短暂halt后读取PHY，再在finally中resume。
- PHY读取：BMCR=0x1100、BSR=0x782d、reg17=0x2、reg18=0x6000、reg26=0x2、
  reg27=0xa、reg31=0x1058。BMCR无隔离/掉电/回环位，恢复后链路up。
  数据手册近端回环和RMII定义复核自Microchip DS00002165C（2024版），
  https://ww1.microchip.com/downloads/aemDocuments/documents/UNG/ProductDocuments/DataSheets/LAN8720A-LAN8720Ai-Data-Sheet-DS00002165.pdf 。
- 此轮未改固件；优先确认P8/P9实际拔下结果，再通过TX_EN/REF_CLK/CRS_DV测量或厂家固件对照验证外部路径。
  保持未提交，不将PHY回环失败写成已经确诊的硬件故障。


## 2026-11-01 厂家实验61收发处理审查

- 用户确认厂家固件DHCP可到电脑、ARP仅有电脑请求。审查发现IRQ内直接进入lwIP与主循环重入、TX零等待忽略错误导致pbuf/RX缓冲提前复用风险，以及DHCP双定时器/未停止回退等问题。
- ARP接收分发、ETHARP标志、ICMP和静态netif地址写入均存在，不需要先选择TCP/UDP模式。尚无IRQ/RX/ARP处理的板端计数，不能把源码问题或厂家同样失败等同于硬件损坏。
- 未修改厂家源工程和当前固件，未提交。证据与定位点见 [vendor-ethernet-review.md](vendor-ethernet-review.md)。

## 2026-11-01 厂家固件寄存器观察点

- H743 ETH MACCR=0x40028000（RE bit0），DMACRCR=0x40029108（SR bit0），
  DMACIER=0x40029134（RIE bit6），DMACSR=0x40029160（RI bit6、RBU bit7、RPS bit8、FBE bit12）。
- 厂家RX表符号DMARxDscrTab，DESC3 bit31为OWN；清零说明CPU可取描述符，但要结合FD/LD和错误位判断完整有效帧。
  地址0x30040000，由厂家lan8720.c指定；当前Zephyr版本地址由链接器决定，不能沿用厂家固定地址假设。
- ETH_IRQn=61，NVIC ISER1地址0xe000e104的bit29应置位（厂家中断方案）；当前Zephyr轮询方案不需要该中断。
  若RI已置位但无IRQ，检查RIE/NVIC/CPU中断屏蔽；若OWN始终DMA且无RI，仅为收帧未被软件观察的证据，仍需排除被IRQ迅速处理。
- 有效单播计数MMCRUPGR不统计ARP广播，不能用其为零认定没收到ARP。此次未读实板数值。

## 2026-11-01 GitHub阿波罗以太网参考检索

- 找到独立同板工程 https://github.com/whj4674672/stm32h743-atk-apollo-lwip （RT-Thread+lwIP）。
  实读board/phy_reset.c：I2C2、PCF8574@0x20、P7高100ms再低100ms，与当前复位序列一致。
  存在lan8742.c、应用固定地址192.168.1.30；未编译/实测，不能作为已验证可烧录固件。
  issue/1报告lwip/netif.h找不到，需检查构建配置和适配文件完整性。
- RT-Thread主仓同板BSP README仍标记以太网暂不支持，不能混同上述独立lwIP分支。
- https://github.com/CatJourney/stm32h743IIT6-lwip-yt8512c-cubemx 是阿波罗V2、YT8512C，不能直接套用本板V1 LAN8720。
- https://github.com/stm32-hotspot/STM32H7-LwIP-Examples 含H743 Nucleo等平台，适合对照HAL/DMA/cache收发策略；硬件引脚/PHY复位需按本板重配。
- 本轮仅检索和阅读公开仓库，未拉取替换代码、编译、烧录或提交。


## 2026-11-01 原版网络实验使用说明核验

- 按PDF阅读技能核验HAL指南网络章硬件设计和下载验证、LWIP手册及实验61 README。没有“必须拔P8/P9”的实验要求，纠正先前笼统建议。
- 原版README提醒7寸屏USB供电可能不足，建议外接12V/1A。原理图确认P9的1-3会连接PB11到SP3232输出，3-5则接ATK模块；P8通向串口收发器输入，不能等同为输出争用。
- LWIP手册第15页示意图与第16页表格引脚不一致，表格和用户源码/实际原理图均指PB11及PCF8574_P7；未据旧图修改代码。
- 来源、页码及判断边界详见 [vendor-ethernet-test-setup.md](vendor-ethernet-test-setup.md)。仅补正文档，未提交。

## 2026-11-02 连续UDP广播发送诊断

- 按用户要求增加 `fct run ethernet-tx`，链路建立后每约1秒向255.255.255.255:5002发送128字节UDP广播，
  源192.168.88.210:5001，APOLLO-ETH-TX载荷含递增序号与uptime；广播不依赖ARP回包。
  独立命令保留原有ethernet回显测试，fct stop主动结束、结果CANCELLED，不自动判断通过。
- FCT超时0定义为仅显式停止，无自动时间上限；其他用例原有限时行为保留。
  发送/内存错误或断链退出并释放netbuf/netconn；板端submitted日志仅说明调用成功，需PC抓包证实到达。
- 主机12/12通过，包括广播目标/端口、序号和间隔、取消、断链和发送/分配失败清理，以及无超时仍可取消。
  普通/F5调试版构建通过，compile_commands.json已导出。
  普通Flash425628B、主RAM216200B；调试Flash559852B、主RAM217600B，SRAM3仍14016B。
- 未烧录，等待用户Wireshark有线网卡过滤udp.dstport == 5002的板端验证；保持未提交。

## 2026-11-02 原始接收与错误帧打印

- 用户要求不按协议筛选收到的数据。默认启用混杂/ReceiveAll和错误/短帧转发，关闭校验错误自动丢弃。
  HAL完整交付并复制到pbuf后，释放硬件锁，再直接向串口Shell逐行打印长度、RX错误码、MAC/EtherType及全部DMA可见字节。
- 带硬件RX错误的帧dump后丢弃，不交给lwIP；回环匹配也新增错误标志检查，避免错误帧误判PASS。
  增加rx_frames/error-frames/last-error状态，以及每秒检查一次、仅变化时输出的CRC/对齐/FIFO计数。
  `fct net rx-log on|off`只控制日志，当前诊断固件保留宽松MAC过滤；默认on。
- 主机12/12通过，新增链式帧完整dump、7字节短帧、错误帧记录、日志开关、硬件计数变化及CRC错误回环拒绝的验证。
  普通/调试构建通过；最后新增CRC回环回归后，定向网口测试通过。
  普通Flash427088B、主RAM216232B；调试Flash561608B、主RAM217632B，SRAM3仍14016B。
- 限制：PHY提前丢弃或未形成DMA完整帧的数据无法打印原始字节；内存不足等只报告无法dump。
  串口低速输出会影响接收吞吐，可能增加高流量丢包。未烧录、未提交，待用户低流量Ping/ARP日志确认。

## 2026-11-02 官方HAL网络例程增加诊断

- 用户指定先用 `E:\temp_file\实验61 网络通信实验` 验证。在该副本的 lan8720.c/.h、ethernetif.c、lwip_comm.c 增加诊断；原文件精确备份至该目录 eth-diag-backup，保存 SHA256 与 changes.diff。
- 版本标识 `[ETH-DIAG v1]`。每约2秒由主循环输出 PHY、实际IP、ETH中断/RX/TX/ARP计数、HAL返回、MAC/DMA寄存器和RX描述符；收到新帧时输出最近一帧前64字节及ARP目标IP。中断内只记录，保留原版引脚、网络处理和配置。
- Keil ARMCC V5.06 update 7 build 960 编译通过，0错误、0警告。固件 `E:\temp_file\实验61 网络通信实验\OBJ\Template.hex`，SHA256 `279742bc98f590e8323f041625cbf17829f944f486dc4e4394148cc123eff980`。
- 官方例程直连无DHCP时回退192.168.1.30/24，PC可设192.168.1.100/24，用 `ping -t -S 192.168.1.100 192.168.1.30`；不运行FCT命令。步骤和日志含义见该例程 ethernet-diagnostics.md。
- 发送仍保留原版timeout=0，HAL非成功返回不单独作为物理发送失败证据；本次未修复原例程的其他潜在问题。尚未烧录、板端验证待用户完成，未提交。

### 官方诊断v1板端反馈（22:56）

- 用户日志确认运行ETH-DIAG v1，HAL init/start均0，PHY读成功，BSR=782D、SCSR=1058，100M全双工；DHCP超时后实际IP为192.168.1.30。
- 约32秒观测窗口内IRQ/RI/RX/ARP均0，四个RX DESC3始终C1000000（OWN、IOC、BUF1V置位）；未见完整帧交付。MACCR低两位为3，MAC收发均开启；PFR=0未禁止广播。RX相关PA1/PA7、PC4/PC5的AF均11。
- DMACSR=404仅ETI/TBU，未置RI/RBU/RPS/FBE。MMC单播、CRC、对齐、missed均0；单播为0不能单独排除广播到达，CRC为0也不证明物理接收路径正常。
- TX-attempt增长至8，HAL-not-OK同为8，error=4。核对本例程HAL源码：HAL_ETH_Transmit(...,0)启动DMA后若OWN未立即清除就返回HAL_ERROR并置TIMEOUT，此返回不能代替PC抓包判断物理发送是否成功。
- 现象与Zephyr版本接收停滞相似，优先排查有效帧进入MAC/DMA之前的路径和共同硬件配置，但尚不能仅凭日志判定硬件损坏。附件未含本轮PC网卡/抓包记录，需确保此次PC请求针对1.30且走对应有线接口。板端功能未通过，不提交。

### 官方诊断v2：PA7接收活动捕获

- 按用户要求，在官方副本的lan8720.c/.h和main.c加入EXTI7上升沿捕获，PA7保持AF11；ETH初始化后才使能，避开PHY复位过程。软件触发验证NVIC/向量/处理函数，自检事件不计入真实活动、不点亮LED，也不等于物理线路验证。
- PA7首次实际触发后锁存点亮DS0/PB1，至复位清除。取消main.c原DS0闪烁；DS1/PB0被RTC使用，保持原行为。中断无printf。
- 触发后屏蔽EXTI7至少100ms，由主循环重新使能，避免高速信号中断风暴。日志新增events、latched、first-ms、last-ms、当前level、自检及MODER/AF/EXTI路由。events为限频观测活动次数，不是精确边沿数或帧数。
- Keil ARMCC5构建0错误、0警告；map确认startup向量引用新EXTI9_5_IRQHandler。最终 `E:\temp_file\实验61 网络通信实验\OBJ\Template.hex` SHA256为 `776ae5ce73344d219e282c9fa18b9310f8e45f5b086c2b4773df1a1feed37b88`，启动标识ETH-DIAG v2。
- 版本前备份及差异在官方副本eth-diag-backup/before-v2，完整原版差异为eth-diag-backup/changes.diff，指南ethernet-diagnostics.md已更新。尚未烧录，捕获功能和自检的板端结果均待用户验证，未提交。

### 官方诊断v2反馈与v3定位升级

- 用户v2日志：selftest=FAIL、events=0、latched=0、level=1；MODER=2、AF=11、EXTI路由0、RTSR=80、IMR位7置位，RX仍0，DS0未亮。自检未通过，不能用无捕获推断无物理活动；单次/持续高电平也不能等同于有效数据帧。用户暂不具备测电压条件，不以此阻断诊断。
- v2失败原因尚未确定。v3将直接NVIC_SetPendingIRQ与EXTI SWIER触发拆为两阶段，分别记录中断是否到达；软件触发前清SWIER，边沿检测启用，屏蔽CPU中断期间读取SWIER/PR及NVIC挂起/使能位，再恢复中断。打印VTOR/实际向量/期望函数地址和CPU中断屏蔽状态。
- NVIC直接触发分支不依赖EXTI pending。真实捕获改双边沿，仍限频100ms，DS0仅真实事件锁存；增加约10ms电平采样统计（高/低次数、采样变化次数），不将低速采样未变化当作无短脉冲证据。自检不计入真实活动和LED。
- Keil构建0错误、0警告，map确认新增handler被启动向量引用。最终官方副本OBJ/Template.hex SHA256 `2d589c026ba0b646e5efe9c2b80a66fd3ba2e1a26d09a32a249a4b354d9ad043`，启动标识ETH-DIAG v3。备份与增量差异在eth-diag-backup/before-v3，指南已更新。
- 本版只完成软件验证，未烧录，待用户提供启动两阶段自检及Ping时日志；未确认v2失败根因或以太网修复，不提交。

### 官方诊断v3板端反馈（23:27—23:28）

- 用户日志selftest=PASS、IRQ-entries=2，真实events=0、latched=0；两次入口为自检，没有额外捕获事件。此PASS验证软件触发中断路径，仍不能代替物理GPIO边沿测试。
- t=14000至22002ms期间poll-high从1202增至1969，poll-low与poll-changes始终0，采样level持续1。表明这些采样均读到高电平，且未捕获到真实变化，不代表持续收到有效数据，也不能排除所有采样间短脉冲。
- DHCP回退192.168.1.30前后现象一致，RX/RI/ARP均0、RX描述符全OWN，MMC各项仍0。下一步在程序运行时拔除网线、不复位，比较PA7的level/poll-low/events与PHY BSR，以区分随接收介质变化的信号和持续常高/线路异常；不能仅凭日志认定PHY或MCU损坏。
- 本轮只记录板端诊断结果，无固件变更；以太网功能未通过，保持未提交。

### 官方诊断v3拔网线反馈（23:31）

- 用户在程序运行中拔线后BSR=7809（Link位0）、SCSR=0040，PHY可识别断链；PA7仍level=1、poll-high=4454、poll-low=0、poll-changes=0，events=0、IRQ-entries=2、自检PASS。RX仍0。
- 断链后继续采到高电平，不能解释为PC持续发送有效数据。优先核查PHY CRS_DV到PA7的电气路径、连接和GPIO偏置/读入配置，仍不能单凭此认定PHY损坏。
- 再核对母板V1.7第1页：LAN8720 U1的11脚为CRS_DV/MODE2，网名RMII_CRS_DV；该页未画该线外部上拉。核心板V1.0第1页确认该网连接PA7/芯片53脚；母板与核心板连接也需纳入检查。HAL_ETH_MspInit将PA7设置AF11、GPIO_NOPULL。
- 下一项可用软件弱上拉/下拉对比辅助区分悬空/弱偏置与较强高电平来源；仅此不能定位到具体损坏器件。本轮未变更固件、未提交。

### 官方诊断v4：断链后的PA7弱偏置对比

- 按用户“继续”要求，仅在官方副本lan8720.c增加一次自动偏置测试：初始化并启用捕获后，连续两次PHY采样读到断链、时间相隔至少2秒且读取成功时执行。上电先接好网线以满足原版初始化流程，再拔线触发；同一次启动只执行一次。
- PA7保持AF11，仅变更PUPDR两位，依次NOPULL/PULLDOWN/PULLUP/恢复原偏置。每组等待5ms、每1ms采样一次共64次，打印高/低次数、偏置实际读回值及恢复后的MODER/AF/PULL；结束再读取PHY BSR。总延时约276ms。
- 测试窗口屏蔽本线EXTI并暂停活动捕获，采样时全局中断保持可用；结束恢复原触发/使能/偏置、清本线pending。人为偏置变化不计入events、不触发DS0，已有活动记录不清零；保留其他GPIO/EXTI位。
- 软件验证：`python tmp/test_vendor_pa7_bias.py` 抽取实际函数执行主机模拟，通过四种电平模型、三种原偏置、捕获屏蔽/恢复、其他配置位并发变化保留、PHY错误/重连门控、一次执行及时间回绕检查。模拟不验证真实硬件上下拉。日志复制到官方副本OBJ/eth-diag-host-tests.log。
- Keil ARMCC5编译0错误、0警告；备份/差异与新增行空白检查通过。启动标识ETH-DIAG v4，最终官方副本OBJ/Template.hex SHA256 `f96f38312a27fe52ba8891a356b14836b46edaa1cda5fba21c3713192bb3d908`。before-v4保存版本前源码，指南已更新。
- 结果仅辅助区分弱偏置可影响的读数与持续高/低来源，不能单独判定断线或器件损坏。本版未烧录，等待用户提供PA7 BIAS日志，未提交。

### v4用户反馈未见PA7日志：核查输出路径

- 用户报告“没有pa7打印”，尚待区分全部PA7日志缺失还是仅BIAS结果缺失，已请求复位后的启动日志与版本标识。
- 检查最终HEX校验和及内容，确认ETH-DIAG v4、PA7 events、BIAS ready/begin/PULLDOWN字符串均在固件中；map确认main引用capture_init、diag_poll引用bias_probe，未见漏编译证据。
- main中的capture_init位于lwip_comm_init成功之后；若上电未建立链路、原版初始化仍在重试，PA7初始化与定期日志尚不会执行。需接线启动至BIAS ready后再拔线。另BIAS结果每次启动仅输出一次，应从复位开始记录。
- 此为基于源码的候选原因，未取得本轮启动日志前不认定根因；无固件变更，未提交。

### v4弱偏置板端结果（23:46）

- 用户随后找到完整BIAS日志，前述“未见打印”问题已澄清。NOPULL=64高/0低，PULLDOWN=0高/64低，PULLUP=64高/0低，RESTORED=64高/0低；各PULL读回0/2/1，restore=OK，MODER=2、AF=11、PULL=0。结束PHY-read=0、BSR=7809、link=0。
- 真实偏置测试成功输出并恢复配置，人为切换未计入events/亮灯，IRQ-entries仍2。验证范围仅为此诊断功能，不代表以太网收包通过。
- PA7数字输入能读0和1，电平可由MCU内部弱偏置改变。相较“PHY强输出持续拉高或硬短接3.3V”，现象更支持悬空/弱偏置/输出高阻等方向，不能单独证明断线或定位损坏器件。
- BCR=1100的标准Isolate(0400)和PowerDown(0800)位均0；其他PHY状态尚需单独核查。下一步可对PC4/RXD0、PC5/RXD1作同类断链偏置对比，区分单独CRS_DV连接异常与整组PHY接收输出异常；有条件再检查PHY11脚至MCU PA7及板间连接导通。
- 本轮无固件变更，不提交。

## 2026-11-15 按用户要求整理提交与远程推送

- 用户明确要求推送当前工作，按规范中的用户提前提交例外执行；本次提交不代表以太网板端收包验证通过。
- 保存Zephyr LAN8720/lwIP接入、UDP回显与连续广播、原始接收/寄存器/MAC与PHY回环诊断、OSAL消息队列超时映射及相应测试文档。
- 仓库外官方例程的ETH-DIAG v4增量保存为tools/vendor-ethernet-diagnostics.json，应用工具按原版和输出SHA256验证五个源文件，保留GB18030/CRLF与备份；不包含完整厂家工程及固件产物。临时脚本、渲染图片和模拟产物留在tmp并忽略。
- 推送前检查：主机12/12测试通过；普通及F5调试固件构建通过，两个compile_commands.json均存在；差异空白检查通过。官方补丁在原版副本验证仅检查、精确重现v4、备份、重复执行与任一源文件不匹配时拒绝写入。
- 历史板端局部结果包括电脑抓到发送数据、MAC内部回环通过及官方v4弱偏置测试运行/恢复成功；当前最终Zephyr版本的实网RX、ARP/Ping、UDP回显仍待排查与重新验证。PC4/PC5偏置对比尚未实现。

## 2026-11-27：接入仓库内板级定义

- 按用户要求直接使用 `D:/BaiduSyncdisk/apollo_stm32h743` 中另一台 PC 使用的板级定义，将 6 个板级文件复制至 `boards/alientek/apollo_stm32h743/`；逐文件 SHA256 比较与源文件一致，未修改原始 DTS、默认配置或调试 runner。基础 DTS SHA256：`10ed6dbd9fbc28e35076f34ad1ceff799be8c42fab8ebc126277e6c33579bfcb`。
- 固件分支在 `find_package(Zephyr ...)` 前将工程根目录加入 `BOARD_ROOT`。构建日志及缓存确认基础 DTS 来自本仓库，不再依赖 Zephyr 源码树中的同名板级目录；继续自动加载现有 `boards/apollo_stm32h743.overlay`。
- 验证版本为 `852a994` 之上的未提交板级接入工作区。工具环境：Zephyr 4.4.2、ARM GCC 14.3.1、Zephyr SDK 主机工具 1.0.1；构建进程设置 `ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb`、`GNUARMEMB_TOOLCHAIN_PATH=D:/software/arm-gcc`、`ZEPHYR_SDK_INSTALL_DIR=D:/software/zephyr-sdk-1.0.1`。
- 软件验证：`cmake -G Ninja -DZEPHYR_FIRMWARE=ON -DBOARD=apollo_stm32h743 -S . -B build-firmware` 配置成功；`cmake --build build-firmware -j 4` 完整编译链接成功，生成 ELF/HEX/BIN。Flash 占用 427088 字节，RAM 占用 216232 字节；`compile_commands.json` 存在，包含真实应用编译命令且未使用离线 `zephyr_stubs`。
- 检查生成的 `edt.pickle`、`zephyr.dts` 和配置：CAN1 为 PA11 RX/PA12 TX、500kbit/s；DS0/DS1 分别为 PB1/PB0；Shell 使用 USART1；SDRAM 为 `0xc0000000` 的 32MB；LCD 为 1024×600；无 `zephyr,code-partition`，Flash 加载偏移为 0。ELF 首个加载段为 `0x08000000`。
- `ctest --test-dir build-tests --output-on-failure` 通过 12/12；导入文件尾随空白检查和 `git diff --check` 通过。上述仅为软件和构建验证，未烧录本次固件，板端启动、显示、CAN、触摸及以太网测试仍待用户确认。
- 固件 SHA256：ELF `c83924b94d245b9ba033978a1762c06d8d43744b63902392088fcaab7917641b`；HEX `b1f1bfd27ac025795e42464bcb9115688e1223ccb1e2713a1a9f48acc9e78884`；BIN `756c8e1c87189ec29810f8f9ab1ae3d34e86a8c514b88647be2f274252911d9c`。BIN 烧录地址为 `0x08000000`。
- 本次仅保存接入改动与验证记录，未提交或推送。开始任务前已有 `.vscode/settings.json` 将固件开关设为 ON 的用户修改，本次未改写该文件。

### CMake Tools 多根工作区与工具链配置修正

- 用户报告 CMake 插件似乎无法识别应用。检查 VS Code 的 CMake 输出确认插件已使用应用目录作为 `-S`，实际失败为进程未设置 `ZEPHYR_TOOLCHAIN_VARIANT`，且无法发现 Zephyr SDK，导致 Configure 中断。旧 UI 设置还沿用骨架专用工具链与 `build-zephyr`。
- 将 `.vscode/settings.json` 调整为真实固件入口：应用目录为 source，构建目录为 `build-firmware`，启用固件并指定板名和 `gnuarmemb`；删除骨架工具链和 PLATFORM 参数。生成的工作区关闭随活动文件自动切换 CMake 工程，默认选择应用目录，并排除只供阅读的 SDK 根目录。
- 工作区生成逻辑把成功配置所用的 `ZEPHYR_BASE`、`ZEPHYR_TOOLCHAIN_VARIANT`、`GNUARMEMB_TOOLCHAIN_PATH`、`ZEPHYR_SDK_INSTALL_DIR` 写入本机生成文件的 `cmake.configureEnvironment`，使插件 UI 配置可复用这些路径。仓库模板不固定任何本机 SDK 路径，VS Code 全局设置未修改。
- 验证：按 UI 配置重新配置并构建 `build-firmware` 成功；使用生成的环境和 `.vscode` 配置，在全新的 `build-ui-config-check-veitiyq9` 中 Configure 成功。CMake File API 返回应用源目录、`apollo_fct_test` 项目、`app` 库和 `zephyr_final` 固件目标，证明插件所依赖的工程模型可生成。额外检查当前 CMake Tools 1.25.10 支持所用设置，以及任意带空格目录的活动工程和排除列表生成；`git diff --check` 通过。
- 固件 BIN SHA256 与本节前述板级接入构建一致。本次未在 VS Code UI 内点击 Configure/Build，未进行板端测试；用户需重新打开生成的 `build-firmware/apollo-fct-test.code-workspace` 以加载设置。改动仍未提交或推送。

### 提交前验证与待验证项

- 用户已在 VS Code UI 中完成固件构建，并于 2026-11-27 明确要求提交、推送当前工程；按该要求提前提交板级接入与工作区配置，板端功能仍未确认通过。
- 本次提交基于 `852a994`，包含仓库内板级文件、`BOARD_ROOT` 接入、CMake 生成多根工作区、CMake Tools 配置及相应说明。Zephyr 源码目录中的 HTML 文档构建调整不属于本仓库，不随本次提交推送。
- 提交前复核：`cmake --build build-firmware -j 4` 成功，Ninja 报告无需重新构建；使用 MinGW GCC 15.2.0 执行 `cmake -G Ninja -S tests -B build-tests -DCMAKE_C_COMPILER=D:/software/mingw64/bin/gcc.exe`、`cmake --build build-tests -j 4` 和 `ctest --test-dir build-tests --output-on-failure`，主机测试通过 12/12；差异空白检查通过。
- 板端启动、显示、CAN、触摸与以太网仍待对应固件版本的实板验证，以上软件验证不能替代板端测试。

## 2026-11-29 GCC异常退出与IDE构建并行数

- 用户报告touch_test.c包含STM32 HAL RCC头时，Arm GNU Toolchain 14.3.Rel1的GCC发生internal compiler error / Segmentation fault。头文件行号为异常发生位置，尚无证据表明该类型声明存在源码缺陷。
- 使用相同工具链执行 `cmake --build build-firmware -j 2`，touch_test.c编译成功，后续遇到旧构建目录缺少生成文件zephyr/syscall_list.h。重新执行固件CMake配置后，两路并行完成1510项构建步骤并链接成功，生成ELF/HEX/BIN和compile_commands.json，未再复现ICE。保留日志build-firmware/ice-recovery-build.log；有一条lwIP第三方未使用函数告警。
- 将应用.vscode/settings.json和生成工作区模板的cmake.parallelJobs都设为2，与原debug任务一致；已重新生成工作区并用JSON解析确认两个入口均生效。这是保守缓解，尚未确定崩溃与并行度或系统内存的因果关系；未更换工具链、未修改HAL头或板端代码。
- 本次产物Flash427088B、主RAM216232B、SRAM3为14016B，未烧录。差异检查通过，改动留在工作区，未提交推送。
- 按用户要求获取远程：初次连接GitHub失败，随后fetch及pull --ff-only成功；本地与origin/feature均为4aba6e0，远程没有新增提交需要合并。

## 2026-11-29 调试构建Invalid BOARD缓存迁移

- 用户F5配置任务报Invalid BOARD。复现并核查build-debug缓存：BOARD_DIR=BOARD_DIR-NOTFOUND，BOARD_DIRECTORIES仍指向Zephyr源码树中的旧Apollo目录；板级定义已经迁入本仓库。Zephyr boards.cmake会把缓存目录作为list_boards.py的显式筛选参数，故单纯追加BOARD_ROOT无法重新定位。
- 在工程find_package(Zephyr)之前，仅针对Apollo且缓存未含当前仓库板级目录时清除BOARD_DIRECTORIES/BOARD_DIR两项缓存，重新按BOARD_ROOT发现。保留其余调试配置，避免用户手工删除整个构建目录。
- 验证原失败缓存迁移后Configure成功，Found BOARD.dts及两项板级目录缓存均指向本仓库；build-debug以-j 2编译链接通过，生成调试ELF/HEX/BIN，Flash561608B、主RAM217632B。再次读取.vscode/tasks.json并用原process任务参数执行Configure成功，没有再次迁移；确认EXTRA_CONF_FILE=debug.conf、-Og、断言及compile_commands.json保留。普通build-firmware再次Configure也通过。
- 配置/构建日志保存于各构建目录的board-cache相关log，调试操作说明已补充。仅完成软件验证，未烧录、未提交推送。

## 2026-11-29 网络测试成功反馈与关闭默认RX日志

- 用户明确反馈当前网络测试成功，并提供14:43的ETH RX日志：无硬件错误、目标为本机MAC、IPv4/ICMP请求从192.168.88.100发往192.168.88.210。接收方向已有板端实测证据；用户未提供完整UDP脚本输出或此前硬件问题的具体修复原因，不据此补推根因。
- 按用户要求将Zephyr后端RX日志默认值改为关闭，Shell帮助和测试说明同步；`fct net rx-log off`可立即关闭已运行旧固件的打印，`on`仍可手动开启排障。显式状态查询和网络收发不依赖日志开启。
- 现有网口主机回归覆盖默认不输出、状态为off以及手动on/off，定向测试通过；普通和调试固件构建通过，compile_commands.json保留，差异检查通过。
- 新版尚未烧录，需复位后运行ethernet并验证无逐帧打印且网络仍可用。用户此前通过结论对应改动前版本，不沿用为本版板测通过；改动保留工作区，未提交推送。

## 2026-11-29 FCT命令发现与测试操作说明

- 验证版本：`4aba6e0` 之上的当前未提交工作区，包含前述IDE缓存恢复与默认关闭RX日志改动。为23个测试登记完整Command、Prepare、Action、Expect，覆盖接线/供电、CAN与USB互斥及有效ACK对端、EEPROM写入范围与恢复、电容触摸目标、显示预期和网口电脑地址/端口/发包时间。说明使用现有英文串口日志格式，硬件条件按仓库硬件与对应测试文档核对。
- `fct list`列出实际测试ID和启动命令；`fct run`不带参数等效列出，不会启动；根帮助和子命令帮助指向`fct list`/`fct info <id>`。`info`可在测试期间查询，显示完整说明及总超时；零超时明确提示使用stop。参数不全的CAN/EEPROM测试提示查阅专用命令。
- 测试START后先输出操作说明，再执行测试；说明输出不计入总超时，说明期间收到stop仍在进入测试函数前取消。说明不会额外等待用户确认，应先info并完成准备。MAC/PHY回环增加前置步骤和验证范围，后端返回ENOLINK时显示Not started与status检查提示，不再误显示已经执行后的FAIL。
- 软件验证：`cmake --build build-tests -j 2`、`ctest --test-dir build-tests --output-on-failure`通过13/13。新增Shell主机检查执行真实shell.c，覆盖命令注册/无参数run/带参数命令提示/info/回环准入与结果；FCT检查覆盖全部登记说明的完整性与192字节输出上限、打印顺序、说明延迟不触发超时，以及说明期间取消EEPROM测试时零读写。
- `cmake --build build-firmware -j 2`与`cmake --build build-debug -j 2`均通过，两个compile_commands.json均存在。普通固件Flash433272B、主RAM216240B；调试固件Flash567888B、主RAM217640B。相对本轮说明改动前主RAM不增加，说明常量占用Flash。
- 本次普通HEX SHA256：`df906c729b386434063a4b0e23e9e46aae34bbb95e9cb9d0365ef82c1fac3331`；调试HEX SHA256：`4099024de56692bc960d4271b3a82cb6d90b8b3bc984d26968918b33b40815cb`。
- 待板端验证：烧录对应固件，执行`fct --help`、`fct list`、`fct run`、`fct info ethernet`及`fct run ethernet`，核对完整说明、UDP回显与默认无逐帧RX日志；LED/LCD等核对启动提示与实际现象。以上仅软件验证通过，未烧录，尚无用户对新版的板测确认；保留工作区，不提交或推送。

## 2026-12-01 按用户要求提交与推送当前改动

- 用户明确要求将当前改动commit并推送，按项目提交规范的用户提前提交例外执行；本次提交不代表新版板端测试已通过。
- 内容按构建修复和FCT操作提示两类整理：迁移旧Apollo板级目录缓存、限制IDE构建并行数；23项测试的前置条件/操作/预期说明、命令发现、回环未开始提示、默认关闭网口逐帧RX日志，以及相关主机检查和文档。
- 提交前再次执行cmake --build build-tests -j 2和ctest --test-dir build-tests --output-on-failure，主机13/13通过；cmake --build build-firmware -j 2和cmake --build build-debug -j 2均成功且无需重新构建，固件对应2026-11-29本笔记记录的HEX版本。git diff --check通过。
- 当前网络历史成功反馈仍只对应用户当时运行的版本；新版提示流程、回环准入提示、关闭默认RX日志后的实网回归尚待用户确认。未新增NAND或其他外设实现。
- 提交身份使用仓库初始提交作者Neo <180612222+Nuvryn@users.noreply.github.com>，目标分支origin/feature，普通推送，不改写远程历史。
