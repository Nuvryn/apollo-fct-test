# Vendor Ethernet receive-path review

审查对象：用户指定的实验61 HAL/lwIP 1.4.1源码。仅静态审查，未修改厂家工程、未烧录，不能把缺陷候选等同于本次故障根因。

## 已接通的处理链

ETH_IRQHandler → lwip_pkt_handle → ethernetif_input → low_level_input → netif->input（ethernet_input）→ etharp_arp_input → linkoutput。
NETIF_FLAG_ETHARP、广播、ICMP均已启用；初始化完成后无需按键选择TCP/UDP模式即可响应ARP/Ping。
静态回退分支确实给netif本体写入192.168.1.30/24，不只是更新显示变量。

## 发送超时与缓冲所有权

[ethernetif.c: low_level_output](<E:/learn-file/file/正点原子资料/【正点原子】阿波罗STM32H743开发板资料 资料盘(A盘)/4，程序源码/2，标准例程-HAL库版本/实验61 网络通信实验/LWIP/lwip-1.4.1/src/netif/ethernetif.c:94>)

直接把pbuf payload交给DMA，调用HAL_ETH_Transmit(..., 0)后不检查返回值，总返回ERR_OK。
配套旧HAL的Transmit（650行）在描述符仍OWN时，Timeout=0立即返回HAL_ERROR，且没有停止DMA。
ARP实现（etharp.c:780、807行）原地改写收到的pbuf后发送，随后释放；ethernetif_input:182又马上归还RX描述符。
因此存在TX DMA仍读取RX载荷时RX DMA已可覆写它的竞争。DHCP等发送载荷也存在提前释放/复用风险。
这是实质性的所有权问题，但单凭静态源码不能断言它必然导致每次ARP失败。
应先把协议栈处理移到主循环，再做有界同步TX或独立TX缓冲及完成回收；不要只在ETH ISR里增加超时时长，低优先级SysTick可能无法推进。

## lwIP在中断与主循环并发运行

[lan8720.c: ETH_IRQHandler](<E:/learn-file/file/正点原子资料/【正点原子】阿波罗STM32H743开发板资料 资料盘(A盘)/4，程序源码/2，标准例程-HAL库版本/实验61 网络通信实验/HARDWARE/LAN8720/lan8720.c:142>)

中断直接进入lwIP、处理ARP/IP并可能回复；主循环同时sys_check_timeouts、DHCP、TCP应用。
配置NO_SYS=1、SYS_LIGHTWEIGHT_PROT=0，缺少单执行上下文约束。可造成PCB、pbuf/内存池和定时器的重入竞争。
ISR每次只取一帧，随后统一清RX/TX标志，既没有排空队列也没有主循环补收，突发时存在积压且依赖后续中断的问题。
建议ISR只确认状态并置位，主循环有界排空完整帧，再统一运行lwIP定时器和应用。

## DHCP生命周期与定时器重复

[lwip_comm.c: periodic handler](<E:/learn-file/file/正点原子资料/【正点原子】阿波罗STM32H743开发板资料 资料盘(A盘)/4，程序源码/2，标准例程-HAL库版本/实验61 网络通信实验/LWIP/lwip_app/lwip_comm/lwip_comm.c:140>)

sys_check_timeouts已调用注册的DHCP fine/coarse计时器（timers.c:231），周期函数又手动调用两者，导致定时器重复推进。
初始化120行先dhcp_start，状态机175行又启动一次；超时207行仅设应用标志并直接写netif地址，没有dhcp_stop，DHCP客户端仍可能重试。
应保留sys_check_timeouts作为协议定时器唯一入口；DHCP仅启动一次，失败先停止，再用netif_set_addr设置静态地址。
这些会影响DHCP行为，但ARP本身没有IP/UDP校验和，不能把IP校验配置当作ARP无回复的直接解释。

## 对本次排查的意义

抓到DHCP证实厂家固件发送到电脑可用；厂家固件也不回ARP不能单独证明硬件损坏。
Zephyr实现不使用上述厂家的IRQ/零超时/双定时器方案；其MAC回环通过、PHY回环失败仍是独立待查证据。
下一步优先在厂家固件看ETH_IRQHandler是否到达，以及HAL_ETH_IsRxDataAvailable是否为1，
再查ethernet_input收到的EtherType和etharp_arp_input的for_us。
断点会停止CPU并影响网络时序，优先计数：IRQ、完整RX帧、ARP请求、ARP匹配、TX成功/失败。
这样才能区分“没有取到帧”和“取到帧但未正确回复”，避免把源代码缺陷候选直接归为此次根因。
