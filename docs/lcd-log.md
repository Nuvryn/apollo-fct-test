# LCD 测试日志

在USART1 Shell中输入：

```text
fct lcd-log test
fct eeprom read 0 32
```

test会开启LCD日志并打印三条 **DEMO ONLY** 示例，检查白字、绿色PASS、红色FAIL。
示例不是测试结果，不会改变 `fct results`。随后EEPROM只读命令的十六进制数据会同时显示在串口和LCD。

```text
fct lcd-log on
fct lcd-log clear
fct lcd-log off
```

- 默认关闭，on显示保留的近期日志并开启背光，clear清空历史，off停止绘制并关闭背光。
- 目前镜像 **FCT测试输出**（START、观察提示、读出数据、最终结果等），
  不镜像Shell提示符、键入回显、list/results等Shell直接打印内容、Zephyr LOG或启动横幅。
- ASCII字体放大两倍，64列、29行历史加一行标题；长行自动折行，满屏移除最早一行。
  CR忽略，LF换行，不支持中文、UTF-8字形或ANSI光标控制。
- 含FAIL的消息为红色，含PASS的消息为绿色，其他白色；颜色只用于显示，不代替结果判定。
- lcd、lcd-dma2d、dma2d、lvgl-cpu和lvgl-dma2d用例执行时自动暂停绘制，期间继续记录，结束后重绘日志并恢复背光。
  因而日志模式开启时，LCD人工确认之前仍能完整观察测试图案。
- 测试忙时拒绝修改日志开关，避免不同线程竞争显存。单worker与日志互斥锁共同维护显示所有权。
- 若显示操作失败则停止镜像，串口和FCT仍继续工作；排查后可重新执行on。
- 当前通过CPU逐行写入，按消息重绘，属于低频诊断显示；开启后会增加测试耗时，
  不用于高频实时日志或性能测量，没有引入LVGL运行时。

字体为Public Domain Unscii-8的ASCII位图，来自工作区LVGL字体资源并转换为固定8×10单元，
不使用GPL的unscii-16-full变体；来源见 `third_party/fonts/README.md`。

验证：普通/调试固件、Zephyr/Linux骨架、主机测试6/6通过。
真实渲染器主机测试覆盖字体/颜色、换行、滚动、暂停恢复、关闭、清屏及显示错误隔离。
本阶段没有烧录或验证实际LCD日志效果；请F5下载新固件后运行上述命令。
