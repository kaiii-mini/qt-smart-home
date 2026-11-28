# Qt 智能家居设备控制台

用一块屏幕操作一个设备服务：点亮 LED、读取温湿度、回看最近 100 次成功采样。传感器迟迟没有返回时，照明命令仍可执行。控制端与服务可运行在同一台电脑，也可以分别运行在桌面 Linux 和 ARM 开发板。

![Qt 控制台连接本机模拟设备后的实际界面](docs/panel-sim.png)

## 本机直接演示

在 Windows 上按下方构建说明生成 Release 程序，将 Qt 动态库与平台插件部署到 `build-win/bin`。双击 `scripts/demo-windows.cmd`，或从项目根目录运行下面的命令。脚本启动模拟服务，选择空闲端口，并让界面自动连接。关闭窗口会同时结束本次演示服务。

```powershell
python scripts/demo.py
```

首次体验先点“开灯”，再点“采集一次”。正常模拟样本固定为 **23.5 °C、48.0 %RH**。勾选“每 5 秒”可连续记录。想看故障处理，关掉窗口，再运行 `python scripts/demo.py --mode timeout`。点击“采集一次”，随即点击“开灯”。照明状态应先确认，温湿度区域随后提示超时，并保留此前的成功记录。用 `--mode error` 可以演示采样程序异常退出。

## Ubuntu 上编译运行

将源码复制到 Ubuntu，或将源码 ZIP 解压后进入包含 `CMakeLists.txt` 的目录。推荐 Ubuntu 22.04 / 24.04 桌面、C++17 编译器、CMake 3.16+、Python 3.8+。下列命令使用发行版提供的 Qt 6；Qt 5 环境可安装 `qtbase5-dev`。

```bash
sudo apt update
sudo apt install -y build-essential cmake python3 qt6-base-dev fonts-noto-cjk
bash scripts/check-linux.sh
python3 scripts/demo.py
```

测试通过后，产物位于 `build-linux/bin/`。无桌面环境也可以执行测试，两个界面测试使用 Qt 的 offscreen 插件。交互式面板需要图形会话。参与部署的板子只有命令行时，可让它运行设备服务，在电脑上显示面板。

**分终端运行**适合观察服务日志、连接第二个面板或使用性能脚本。下面两条命令分别在两个终端执行。

```bash
./build-linux/bin/home_server --host 127.0.0.1 --port 8765 --backend sim
./build-linux/bin/home_panel --host 127.0.0.1 --port 8765 --connect
```

服务默认使用本机回环地址和明文 TCP。跨设备演示可保留这个默认设置，通过 SSH 将设备端口转发到开发机；部署示例与转发命令见板端手册。[板端手册](board/README.md)

## 工程入口

| 目录或文件 | 用途 |
| --- | --- |
| [接手与操作手册](docs/operations.md) | 从现成程序或纯源码启动，用命令行探针判断故障在哪一层，按步骤接入开发板 |
| [项目书与设计](docs/project.md) | 使用场景、进程关系、故障策略、RPC 契约和验收标准 |
| [Qt 面板](client/panel.cpp) | 控件、TCP 连接、请求 ID、超时和采样历史 |
| [设备服务](server/rpcserver.cpp) · [设备访问](server/devices.cpp) | 请求分帧、校验、LED、采集调度和取消 |
| [IIO 采集程序](board/home_sensor.cpp) · [板端部署](board/README.md) | Linux LED class、DHT11、sysfs、服务用户权限、systemd |
| [集成测试](tests/integration.py) · [验证记录](docs/verification.md) | TCP 故障注入、GUI 联调、夹具、延迟实验与复现方法 |

## 构建选项

仅构建无界面的板端服务和采集程序：

```bash
cmake -S . -B build -DHOME_BUILD_PANEL=OFF -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
```

Windows 源码重建可使用 **x64 Native Tools Command Prompt**。将 `QT_SDK` 设成与 MSVC ABI 相容的 Qt 安装目录，并将其 `bin` 加入 PATH。以下示例使用 Ninja，Python 用于测试与演示启动。

```bat
set "PATH=%QT_SDK%\bin;%PATH%"
cmake -S . -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%QT_SDK%"
cmake --build build-win
ctest --test-dir build-win --output-on-failure
```

使用 `windeployqt` 打包到新目录后，自动化界面测试还需要 Qt 插件 `platforms/qoffscreen.dll`。Windows 本机验证、Ubuntu 脚本、ARM 真机验收的状态见测试记录。[验证记录](docs/verification.md)
