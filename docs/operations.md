# Qt 智能家居｜从启动到真机联调

现场要回答的操作问题是：**传感器挂起后，能否用同一条 TCP 连接继续点灯，并知道哪次操作成功？** 第 1、2 节准备环境，第 3、4 节演示并复核这个现象，第 5 节将相同面板接到 Linux 板上。所有构建和演示命令从包含 `CMakeLists.txt`、`client`、`server` 的仓库根目录运行。

| 手上的环境 | 从哪里开始 | 成功标志 |
| --- | --- | --- |
| 已有构建的 Windows 工作区 | 第 1 节的启动入口 | 面板显示“已连接”“模拟设备” |
| 新电脑或 Ubuntu 虚拟机里的源码 ZIP | Windows 按第 1 节重建，Ubuntu 按第 2 节构建 | 四组 CTest 通过，出现 `bin/home_panel` 等产物 |
| 带 LED 和 DHT11 的 ARM Linux 开发板 | 第 5 节，先单独运行采集程序 | 操作系统可读设备属性，面板显示“Linux 设备”，可回读灯态 |

## 1. Windows 工作区与源码重建

已有构建的工作区可双击 `scripts/demo-windows.cmd`；也可以在 PowerShell 先检查文件并启动：

```powershell
Test-Path .\build-win\bin\home_panel.exe
Test-Path .\build-win\bin\home_server.exe
python --version
python scripts/demo.py
```

两个检查都应返回 `True`。启动器为服务申请空闲端口，将实际端口传给面板。点“开灯”后查看“已点亮”，点“采集一次”后查看最近记录中的 23.5 °C 和 48.0 %RH。关闭面板后，终端恢复命令提示符。

源码 ZIP 中的 Windows 重建需要 MSVC x64、匹配的 Qt MSVC x64 SDK、CMake、Ninja 和 Python 3.8+。打开 **x64 Native Tools Command Prompt**。以下命令是 CMD 语法，将第一行改成实际 Qt SDK 目录。首次从源码构建可使用 `build-fresh`，保留现有演示目录。

```bat
set "QT_SDK=C:\Qt\6.8.0\msvc2022_64"
dir "%QT_SDK%\lib\cmake\Qt6\Qt6Config.cmake"
set "PATH=%QT_SDK%\bin;%PATH%"
cmake -S . -B build-fresh -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%QT_SDK%"
cmake --build build-fresh --parallel 2
cmake -E chdir build-fresh ctest --output-on-failure
python scripts/demo.py --bin build-fresh/bin
```

在这个 CMD 会话内运行新构建可沿用 SDK 的 DLL 路径。若迁移到另一台 Windows 机器，按根目录说明部署 Qt 动态库和平台插件。[构建说明](../README.md)

## 2. 在 Ubuntu 虚拟机启动

将源码 ZIP 放到虚拟机内并解压，进入含 `CMakeLists.txt` 的目录。在 Ubuntu 22.04 或 24.04 的终端执行：

```bash
sudo apt update
sudo apt install -y build-essential cmake qt6-base-dev python3 fonts-noto-cjk
bash scripts/check-linux.sh
python3 scripts/demo.py
```

默认输出目录是 `build-linux/bin/`。构建脚本会执行四组测试，完整运行时会看到 `100% tests passed`。有图形桌面的虚拟机里可直接看面板。通过 SSH 使用无图形会话时，可先运行构建、测试和第 4 节的命令行实验；交互式面板可运行在另一台有桌面的机器，通过第 5 节的端口转发访问服务。

桌面模式按以下角色运行。理解角色能帮助定位“界面没反应”发生在哪一层。

| 程序 | 运行时机 | 观察点 |
| --- | --- | --- |
| `home_panel` | 操作员打开时 | 界面可断开、重新连接，接收结果后更新控件 |
| `home_server` | 持续监听 | 启动时输出 `LISTENING <地址> <实际端口>` |
| `home_sensor` | Linux 后端每次采样时启动 | 成功时标准输出一行 JSON，失败时看标准错误和退出码；模拟模式由服务自身的采样子命令代替 |

## 3. 正常运行与故障验证

每一轮启动一个新的演示服务。Windows 在根目录运行表中命令；Ubuntu 将 `python` 换成 `python3`。若用 Windows 自建目录，追加 `--bin build-fresh/bin`。每轮结束关闭面板。

| 场景和命令 | 点击顺序 | 预期结果 |
| --- | --- | --- |
| 正常，`python scripts/demo.py` | 开灯 → 采集一次 → 勾选“每 5 秒” → 等待一次自动采样 | LED 和温湿度分别得到确认，记录按接收时间排列。模拟器以固定值便于核对；最近 100 条保存在当前面板内存中 |
| 设备挂起，`python scripts/demo.py --mode timeout` | 采集一次 → 显示“采集中…”时立即点开灯 | 同一面板上，照明先得到确认，随后温湿度区域提示设备服务读取超时。默认服务端期限为 1500 ms。失败采样清空当前温湿度，历史仅保留成功样本 |
| 设备读错，`python scripts/demo.py --mode error` | 采集一次 → 查看终端和界面 → 开灯 | 采样子进程主动报错退出，服务显示设备 I/O 错误；LED 仍可操作。此路径与等待期限到达有不同错误码 |

若现场点按钮错过 1.5 秒，可直接执行确定性的时序测试。下面这条 Windows 命令会自行启动临时端口服务，发出采样、第二个采样和开灯请求，并核对开灯确认早于超时错误、采样槽随后可复用。

```powershell
python tests/integration.py build-win/bin/home_server.exe build-win/bin/home_sensor.exe Integration.test_sensor_deadline_allows_control_and_releases_slot
```

Ubuntu 等价命令：

```bash
python3 tests/integration.py build-linux/bin/home_server build-linux/bin/home_sensor Integration.test_sensor_deadline_allows_control_and_releases_slot
```

成功输出含测试名、`ok`、`Ran 1 test` 和 `OK`。可对照 `Devices::readSensor`、`Devices::fail` 和相应测试，看超时回调如何与照明请求同时在途。[采集调度](../server/devices.cpp) · [自动化断言](../tests/integration.py)

## 4. 用两个终端看到协议与延迟

这一节手动启动固定端口，便于再次运行同一条探针。先结束上一个手动启动的 8765 端口服务。在**终端 A** 启动模拟采集超时服务。此处选择 1800 ms，给性能实验留出采集挂起窗口。

```powershell
.\build-win\bin\home_server.exe --host 127.0.0.1 --port 8765 --sim-mode timeout --timeout-ms 1800
```

Ubuntu 终端 A：

```bash
./build-linux/bin/home_server --host 127.0.0.1 --port 8765 --sim-mode timeout --timeout-ms 1800
```

看到 `LISTENING 127.0.0.1 8765` 后，在**终端 B** 直接向服务发送一帧，无需图形客户端。下面一行可在 PowerShell 运行；Ubuntu 将开头换成 `python3`。末尾的 `bytes([10])` 是线路上的 LF，`readline()` 一直读到完整响应行。

```powershell
python -c "import socket,json; q=dict(jsonrpc='2.0',id='probe',method='system.status'); s=socket.create_connection(('127.0.0.1',8765),timeout=4); s.sendall(json.dumps(q).encode()+bytes([10])); r=s.makefile('rb'); print(r.readline().decode().strip()); r.close(); s.close()"
```

响应包含 `"id":"probe"` 和 `"result":{"backend":"sim"}`。它证明 TCP、分帧、方法分发和 JSON 返回都正常。要检查真实控件，将 Windows 面板连到**同一个手动服务**：

```powershell
.\build-win\bin\home_panel.exe --host 127.0.0.1 --port 8765 --connect
```

Ubuntu 使用 `./build-linux/bin/home_panel --host 127.0.0.1 --port 8765 --connect`。完成界面演示后关闭面板，保持终端 A 的服务运行，在终端 B 测量模拟灯控制：

```powershell
python scripts/measure-led.py --port 8765 --samples 100 --csv led-session.csv
```

Ubuntu 换用 `python3`。输出 `idle: n=100` 与 `sensor_pending: n=100` 两组 P50、P95、P99，并生成 200 行观测加一行表头的 CSV。测量起点包含 Python 构造和编码请求，终点是接收并解析匹配的响应；测试中的灯由内存模拟。要汇报当前机器的数据，请读本次 CSV。结束后在终端 A 按 Ctrl+C。[测量代码](../scripts/measure-led.py) · [已有实测与解释](verification.md)

## 5. Ubuntu 文件演练与 ARM 真机

**没有实物时**，Ubuntu 中可以先跑完整的文件接口链路：

```bash
python3 tests/integration.py build-linux/bin/home_server build-linux/bin/home_sensor Integration.test_linux_adapter_with_fixture
```

该用例在临时目录准备 `brightness`、`in_temp_input`、`in_humidityrelative_input`。服务选择 `linux` 后端，启动真实 `home_sensor`，断言温度 24100 换算为 24.1 °C、湿度 50300 换算为 50.3 %RH，删去湿度文件后再检查硬件错误。现场将其称为“文件夹具验证”，它能证明读写契约和错误传播。[夹具实现](../tests/integration.py)

**有实物时**，先按板端手册核对板型、电平、GPIO、设备树、LED 和 IIO 节点，再按“同一服务用户单独采集 → 启动服务 → 从面板操作”顺序联调。下面命令适用于已按手册创建 `smarthome` 用户、安装服务并填好配置的板子。[安装与权限](../board/README.md)

```bash
systemctl status smart-home.service --no-pager
journalctl -u smart-home.service -b -n 30 --no-pager
```

若服务仅监听板上的回环地址，在**开发机**开终端运行以下命令，把 `user@board` 换成实际登录目标。保留此终端，再让桌面面板连接 `127.0.0.1` 的 `18765` 端口。

```bash
ssh -N -L 18765:127.0.0.1:8765 user@board
```

真机验收留下四项材料：板型与内核版本、确认过的两个 sysfs 路径、开灯后属性回读与物理灯态、同一运行账户取得的温湿度及失败诊断。服务端写入确认只证明属性写入完成；验证“灯确实亮了”需要同时看板上回读和实际 LED。

## 6. 常见故障与复位

| 症状 | 用什么区分原因 | 下一步操作 |
| --- | --- | --- |
| 启动器提示找不到二进制文件 | 对照默认 `build-win/bin` 或 `build-linux/bin`；源码包需要先构建 | 使用实际的 `--bin 目录`，确认其中同时有服务和面板 |
| CMake 找不到 Qt，或 Windows 启动提示 Qt DLL / 插件缺失 | 前者发生在配置阶段，后者发生在程序启动阶段 | 核对 SDK 架构和 `CMAKE_PREFIX_PATH`；运行时使用同一套 SDK 的 DLL 和插件。Windows 的 offscreen 测试另需 `platforms/qoffscreen.dll` |
| 面板连接失败 | 看终端 A 是否出现 `LISTENING`，核对实际地址和端口，用第 4 节 CLI 验证 | 独立面板填写实际端口，跨机先测试 SSH 转发。自动启动器显示的临时端口可能每次不同 |
| 服务监听失败，8765 已占用 | 现有服务是否仍在终端运行；确认启动日志 | 关闭自己上一轮的手动服务，或改用其他端口并同步修改面板、探针和测量参数 |
| 返回 `-32001`、`-32002` 或 `-32003` | 依次表示采集槽忙、服务端期限到达、设备访问或采集程序失败 | 忙时等当前请求结束；超时时查模拟模式和采样耗时；设备错误时用相同服务用户单独执行采集程序并查看标准错误 |
| Linux 程序能启动，采集却提示错误 | 查看服务环境中的 `HOME_IIO_DIR`、属性文件、服务用户对文件的权限；用 `journalctl` 看 helper 失败诊断 | 单独运行 helper，记录错误路径和 `errno`。路径、权限正常后再查设备树注册、接线和驱动时序 |
| 关灯后另一面板还显示“已点亮” | 该面板显示的是自身最近一次确认的值，共享灯态保存在服务端 | 断开并重连，让面板发出 `led.get`，再对比服务读数 |
| 无显示器或中文字体呈方框 | 确认是否有桌面会话及中文字库；看 offscreen 测试是否通过 | 图形面板放在开发机；Ubuntu 安装中文字库后重启面板，命令行服务可独立运行 |

**演示归位。** 自动启动的演示以关闭面板结束；手动服务用 Ctrl+C 停止。重启模拟服务会重新建立初始熄灯状态。板上用 systemd 部署时按需要执行 `sudo systemctl stop smart-home.service`，随后关闭 SSH 转发；若改变过 LED 的硬件触发器，按实验前记录恢复。重连会重置本面板的采样历史；需要留存结果时先保存截图、测试输出或本次 CSV。
