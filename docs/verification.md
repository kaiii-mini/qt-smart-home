# 验证记录与复现方法

## 本次执行结果

2026-11-27，在本机 Windows x64 上使用 Qt 6.8.0、MSVC 19.51、CMake 3.29 和 Python 3.13.1 编译 Release。四个 CTest 测试组全部通过。界面采用 Qt offscreen 渲染，[截图](panel-sim.png)来自真实面板通过 TCP 连接模拟后端后的采样结果。

| 测试组 | 本次验证内容 |
| --- | --- |
| `rpc.integration` | 7 个测试通过。覆盖 TCP 分片和合帧、双客户端灯态、错误请求、通知、超长帧、采集忙与超时、读取中断连、文件模拟硬件和设备错误。另有 1 个 POSIX SIGTERM 测试在 Windows 自动跳过 |
| `panel_rpc_roundtrip` | 控件连接测试服务，接收乱序响应及分片，检查采集中还能点灯、错误时清除当前读数、断线后显示状态未知 |
| `panel_real_service` | 启动实际 C++ 服务进程，真实界面操作控件并确认 LED 点亮、23.5 °C 和 48.0 %RH 的固定模拟样本 |
| `board_sensor_fixture` | 3 个测试方法共 12 个场景，含负温度、湿度上下界、空输入、超长属性、错误单位格式、文件缺失与环境变量缺失 |

Ubuntu 构建脚本与 Qt 5 / Qt 6 的 CI 配置已随源码提供。本次执行环境是 Windows；Ubuntu 虚拟机、ARM 硬件和 POSIX 信号用例留待对应环境运行。文件夹具使用普通文件模拟 sysfs 内容，能验证解析和错误处理。验证接线、GPIO 中断和驱动时序需要实际开发板。

另外单独检查了 Windows 演示启动器：它选择可连接的临时端口，启动控制端；超时模式下 LED 响应先返回，随后收到采集超时；结束该次面板进程后，启动器和它启动的设备服务均退出。针对面板恰好 16 KiB 的分片响应，还在隔离副本中还原过旧边界判断，同一测试在旧逻辑返回 1，在交付版本返回 0。[边界回归测试](../client/panel_test.cpp)

## 一次照明命令耗时多少

另一次**响应顺序实验**使用默认 1500 ms 的采集期限，把 S1（采集）、S2（采集）、L1（开灯）合在一次发送中。Windows 模拟服务的实际接收记录如下，计时起点为客户端发送之前。

| 距发送的时间 | 响应 ID | 结果 |
| ---: | --- | --- |
| 4.7 ms | S2 | `-32001 Sensor busy` |
| 4.8 ms | L1 | `on=true` |
| 1500.6 ms | S1 | `-32002 Sensor deadline exceeded` |

这是一次三请求实验的观察值。重复运行时重点核对响应与 ID，以及 L1 是否先于 S1 返回。随后列出的分位数来自单独的两阶段延迟实验，使用不同配置与计时起点。[现场复现步骤](operations.md)

实验服务使用 `--backend sim --sim-mode timeout --timeout-ms 1800`。Python 通过同一条本机 TCP 长连接切换灯态。每次从构造并发送请求前计时，到收到匹配 ID 并解析完响应为止。空闲阶段串行发送 100 次。第二阶段先启动一次持续挂起的采集，并以另一次采集收到“忙”确认槽位已占用，再发送 100 次照明命令，最后核对原采集收到超时错误。分位数按最近秩计算。

| 条件 | 次数 | P50 | P95 | P99 |
| --- | ---: | ---: | ---: | ---: |
| 空闲 | 100 | 0.041 ms | 0.096 ms | 0.221 ms |
| 模拟传感器采集中 | 100 | 0.042 ms | 0.093 ms | 0.120 ms |

两阶段的 200 条照明命令均获得确认；第二阶段的 100 条确认均在采集超时前返回。两行分位数来自一次 Windows 回环实验，会随系统调度变化。该测量包含客户端编码与解码，物理 LED 动作、跨网延迟、ARM 性能需分别测量。[逐请求原始数据](loopback-windows.csv)

在 Ubuntu 上从项目根目录打开两个终端，分别执行：

```bash
./build-linux/bin/home_server --port 8765 --sim-mode timeout --timeout-ms 1800
```

```bash
python3 scripts/measure-led.py --port 8765 --samples 100 --csv my-led-run.csv
```

脚本仅接受模拟后端，结束时还原进入实验前的模拟灯态。普通 TCP 集成测试可用 `python3 tests/integration.py build-linux/bin/home_server build-linux/bin/home_sensor` 单独运行。排查 GUI 时，可设置 `HOME_PANEL_SCREENSHOT` 为可写的 PNG 文件绝对路径，再运行 `ctest -R panel_real_service --output-on-failure`（在构建目录内执行）。
