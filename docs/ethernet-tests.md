# LAN8720 物理网口测试

## 连续发送诊断

下载新固件并接好网线后运行：

```text
fct run ethernet-tx
```

链路建立后，每约1秒发送一个128字节UDP广播包，直到执行 `fct stop`。
源地址192.168.88.210:5001，目标255.255.255.255:5002，载荷以
`APOLLO-ETH-TX seq=... uptime_ms=...` 开头，其余字节补零。
广播以太网目标MAC为ff:ff:ff:ff:ff:ff，不需要ARP回复，适合接收方向尚未调通时单独确认板端发送。
使用当前Zephyr/lwIP/HAL实际发送路径；日志submitted只说明栈发送调用成功，电脑抓到对应包才证明到达。

电脑Wireshark选择与开发板相连的有线网卡，显示过滤器：

```text
udp.dstport == 5002
```

若希望用UDP网络调试助手接收，将本地端口绑定5002、电脑地址设在192.168.88.0/24；
Wireshark抓包不依赖应用层接收成功，也不需要运行电脑脚本。
用 `fct net status` 查看MAC包计数；用 `fct stop` 停止后结果显示CANCELLED，这是主动结束诊断，
不会自动判为PASS，也不会等待人工confirm。链路丢失、HAL故障或分配/发送错误会退出并报告失败。
`fct run all`跳过本项，无自动时间上限（info中timeout=0）；停止仍会释放UDP连接和当前缓冲。
网口后台线程与netif保持运行，后续可继续ping或运行原ethernet回显测试。

## 原始接收诊断（当前固件默认关闭）

先 `fct run ethernet-tx` 或 `fct run ethernet` 初始化实体网口，然后电脑Ping或发任意以太网数据。
手动打开日志后，每个由HAL完整递交并成功复制到pbuf的帧，都会在送入lwIP前打印长度、错误码、源/目标MAC、
EtherType和全部DMA可见字节（每行16字节），不按目标IP、端口、ARP/ICMP/UDP或有效载荷类型筛选。
不足14字节的短帧也打印，不强行解析以太网头。

```text
fct net rx-log on
fct net rx-log off
```

默认off，日常测试不打印逐帧数据；排障时执行on，结束后执行off。开关在本次启动期间保留，复位后恢复off。
这两个命令只切换打印，停止FCT测试不会自动更改日志开关；`fct net status`仍可主动查看收发及错误计数。
当前诊断固件始终启用混杂/ReceiveAll、转发错误帧及短帧、关闭IP校验错误自动丢弃，
即使off也不恢复普通过滤。带HAL RX错误标志的帧会原样打印后丢弃，绝不当作正常数据交给lwIP；
MAC/PHY回环也不会把带错误标志的帧判断为通过。

输出例子：

```text
ETH RX len=60 errors=0x00000000 action=lwIP input
ETH RX dst=ff:ff:ff:ff:ff:ff src=... type=0x0806
ETH RX 0000: ff ff ff ff ff ff ...
ETH RX HW CRC=2 alignment=0 missed=0x0 DMACSR=0x404 (counters only, not raw bytes)
```

CRC/对齐/FIFO丢帧计数每秒检查一次，仅变化时打印。若数据在PHY中被丢弃、无法形成完整DMA帧，
软件拿不到原始字节，只能打印可获得的计数。内存不足/非法长度/复制失败也会报告无法dump。
DMA不提供前导码；FCS等可能已被MAC剥离，因此“原始字节”不等于网线上的全部比特。
完整串口打印会拖慢收包，高流量时仍可能溢出硬件FIFO或耗尽缓冲；本模式用于低速排障，不能据此做吞吐测试。

## 板端与电脑操作

先准备接线和电脑地址，再启动有时间限制的测试。

1. 核对板子跳线接法，原版网络实验章节没有要求统一拔掉P8/P9。
   P9若将1-3短接，会把PB11/TX_EN接到SP3232输出；接3-5则通向ATK模块TX，需确认模块是否插入。
   这是按原理图推导的共用风险，并非教程的“必须拔帽”指令；P8也不是必须拔除的网口跳线。
   USART1 PA9/PA10 的 USB 转串口继续使用，不受影响。使用7寸屏时按厂家README推荐外接12V/1A电源。
   原文页码与接法证据见 [vendor-ethernet-test-setup.md](vendor-ethernet-test-setup.md)。
2. 普通网线连接开发板与电脑的有线网口，或连接到同一交换机。
3. 在电脑有线网卡 IPv4 设置中配置 `192.168.88.10`，掩码 `255.255.255.0`，
   直连时网关和 DNS 留空。确认测试网络中没有其他设备使用板子地址 `192.168.88.210`。
   本阶段不提供 DHCP 或任意 IP 配置命令。
4. F5 下载新固件，在串口执行：

```text
fct run ethernet
```

输出PHY ID及MAC，等待最多10秒自动协商。看到 `UDP echo` 提示后，在电脑终端执行：

```powershell
ping 192.168.88.210
python E:\temp_file\apollo-fct-test\tools\ethernet_udp_test.py --bind 192.168.88.10
```

UDP服务等待首包最多30秒，首包后再服务5秒。电脑脚本顺序验证10个包，
覆盖64/512/1200字节随机载荷，要求来源IP/端口和回显内容完全一致。
若没有Python，也可使用UDP调试工具向 `192.168.88.210:5001` 发包并核对原样回复。

电脑脚本全部PASS、串口输出UDP统计后，再执行：

```text
fct confirm pass
fct net status
```

没有核对电脑收到的内容，不应仅凭板端发送计数确认通过。
异常可 `fct confirm fail`；用 `fct stop` 取消等待或回显测试（最多等待当前100ms接收返回）。
本项总超时90秒，包含人工确认。超时后可以重新执行测试。
`fct run all` 跳过此交互测试；原来的 `fct run lwip` 仍只做127.0.0.1回环。

## 状态与生命周期

`fct net status` 输出初始化状态、链路、协商速率/双工、PHY ID、MAC、IP及收发/丢包计数。
默认IP `192.168.88.210/24`，网关0.0.0.0，UDP端口5001。
可按下面分层排查：

- initialized=0：检查PCF8574@0x20、P7复位、RMII时钟及初始化错误日志。
- PHY ID应为LAN8720家族（0007:c0fX），不同ID不会当成已验证LAN8720。
- link=0：检查网线、对端和PHY协商；MDIO能读ID不等于链路可用。
- link=1但ping不通：核对电脑有线地址/路由、ARP、MAC和RX/TX计数。
- ping通但UDP失败：检查是否在监听窗口内发包、目标端口及具体载荷校验结果。
- fault非零：查看HAL/DMA错误。为防止失败DMA继续使用缓冲，发生发送错误等致命错误会复位MAC；
  当前实现需复位开发板恢复，避免带故障继续复用DMA内存。

网口由显式测试启动，开机仅启动lwIP软件栈。成功启动后静态netif和服务线程保持存在，
测试结束或 `fct stop` 只停止本次UDP回显/确认流程，不关闭网卡；可继续ping、查询状态、插拔网线。
若要与此前不带网口后台线程的UI性能数据对比，应复位后不启动ethernet测试。
PHY链路每200ms检测一次，RX每2ms轮询一轮、最多处理4帧，不使用ETH中断。
这是首版功能验证路径，不宣称高吞吐、低CPU占用或中断性能优化。
本阶段未提供TCP回显、DHCP、TLS握手或跨网段访问的板端测试。

## 硬件依据

参考资料盘实验61的 LAN8720/lan8720.c、pcf8574.h，以及本工程hardware.md。
只参考硬件事实和初始化流程；不复制厂家受限许可的驱动源码，不引入旧lwIP1.4.1。

| 功能 | 接线 |
|---|---|
| RMII REF_CLK | PA1，PHY提供50MHz |
| MDIO/MDC | PA2/PC1，PHY管理地址0 |
| CRS_DV、RXD0/1 | PA7、PC4/PC5 |
| TX_EN、TXD0/1 | PB11、PG13/PG14，AF11 |
| PHY复位 | I2C2 PH4/PH5上的PCF8574 P7；板级P7高100ms、低100ms |

PCF8574参考例程的0x40包含R/W位，Zephyr使用7位地址0x20。
使用Zephyr的PCF857x GPIO驱动管理P7，不通过读取所有输入后整字节回写来误改其他引脚。
Zephyr原生IP/socket/ETH网络驱动仍未启用，避免两个驱动同时接管MAC。

## DMA内存与协议栈线程

描述符、8块1536字节RX缓冲及一块TX缓冲放在独立SRAM3（0x30040000、32KiB）链接段，
32字节对齐；通过Zephyr MPU内存属性将整个区域设为非缓存，不手工覆盖MPU编号或清理整个D-cache。
实际DMA区使用14016字节，编译链接器负责分配及越界检查。

- RX：HAL持有独立缓冲，完整复制到lwIP pbuf后才归还DMA缓冲；队列提交失败则释放pbuf并计数。
- TX：将链式pbuf复制到固定DMA缓冲，同步HAL发送最多50ms，再释放描述符。
  发送失败先复位MAC，后续拒绝复用缓冲，故障后需要板子复位。
- MAC/PHY与HAL回调由互斥锁串行保护；不在ISR中调用lwIP。原始帧打印在释放硬件锁后进行。
- netif注册和链路状态变更都由tcpip回调在lwIP核心线程执行；RX使用tcpip_input递交。
- 使用软件IP/UDP/TCP校验和，关闭MAC相关校验卸载，先确保路径一致。
- 初始化等待回调及netif对象使用静态存储，等待超时也不释放回调正在使用的对象。
- 静态MAC以02开头（本地管理单播），其余字节由MCU UID派生。

## 验证边界

主机测试使用真实lwIP核心线程、netif、pbuf，模拟HAL/PHY；覆盖复位失败、错误ID、
复位超时、10/100M单双工、断链、RX池耗尽/归还、链式收发复制及TX错误后禁止复用。
电脑脚本在本机UDP回环验证10包成功路径及错误载荷拒绝路径。
这些不验证实板50MHz、跳线、PHY、电气信号和真实网线收发。
历史板测已观察到链路协商、电脑抓到板端发送数据，以及MAC内部回环通过；
2026-11-29用户明确反馈网络测试成功，并提供板端收到有效IPv4/ICMP请求的原始帧日志；本次未提供完整UDP脚本输出或故障修复原因。
随后按用户要求关闭默认RX日志，该行为变更后的版本仍待板端回归，不沿用旧版通过结论。
2026-11-15按用户要求提前提交推送，保留待板端验证状态。
官方HAL例程的PA7诊断另以 [可复用增量补丁](vendor-ethernet-diagnostics.md) 保存，不并入本Zephyr后端。

## MAC内部回环诊断

实体链路已协商但RX一直为零时，先运行 `fct run ethernet` 完成初始化，
再 `fct stop`，等 `fct status` 显示idle后执行：

```text
fct net loopback
fct net status
```

本命令暂时独占MAC，使用100M全双工内部回环发送100字节实验类型帧，
校验地址、序号和全部载荷，接收最多等待200ms；无需电脑发送数据。
成功或正常超时后恢复原MAC配置；HAL错误则进入故障隔离，需要复位板子。
接收到的诊断帧会计入RX，但不提交给lwIP；这是底层诊断，不会将ethernet测试判为通过。
PASS说明本次DMA/MAC内部路径收发成功，不能证明RMII、PHY或网线通信成功。
FAIL需结合实时DMA状态继续查描述符、缓存、时钟和MAC配置，不能单凭结果认定硬件损坏。

## PHY近端回环诊断

MAC内部回环通过而真实网线不通时，在同样的初始化、停止FCT和idle条件下执行：

```text
fct net phy-loopback
fct net status
```

按 [LAN8720A数据手册](https://ww1.microchip.com/downloads/en/DeviceDoc/00002165B.pdf)
Basic Control Register设置近端回环（bit14），关闭自动协商，强制100M全双工（0x6100）。
关闭MAC内部回环，让帧经过MCU TX引脚、PHY内部回环和MCU RX引脚；校验完整100字节数据。
PHY设置后等待50ms，接收最多200ms。结束恢复原PHY控制字及MAC配置，并让后台重新检查链路；
恢复自动协商期间暂时link-down，需等待数秒。HAL错误需复位板子。
该测试不验证网线与PHY外部模拟链路，也不等价于UDP/ARP收发通过。
