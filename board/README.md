# Linux 板端接入与验收

设备服务负责 LED 控制与采样调度。`home_sensor` 每次启动只读一次上游 Linux DHT11 驱动暴露的 IIO 属性，把温湿度写入一行 JSON 后退出。板上可只部署这两个程序，Qt 界面运行在开发机。普通 Linux 电脑也可以运行模拟后端，或用临时文件演练下文的设备接口。

## 1. 找到实际设备

准备一颗已接入 Linux LED class 的可控 LED、一颗 DHT11 和具备中断能力的 GPIO。按开发板原理图和模块手册核对逻辑电平、地线与数据线上拉。先在板厂 BSP 中启用 `CONFIG_IIO` 和 `CONFIG_DHT11`，然后在该板的设备树中声明 `compatible = "dht11"` 与 `gpios`。GPIO 控制器、引脚号、复用、DTB/overlay 加载方式依板型决定。驱动通过 GPIO 边沿计时解码并在 IIO 中注册温度、相对湿度两个通道。[内核设备树绑定](https://github.com/torvalds/linux/blob/master/Documentation/devicetree/bindings/iio/humidity/dht11.yaml) · [DHT11 驱动](https://github.com/torvalds/linux/blob/master/drivers/iio/humidity/dht11.c)

```sh
uname -a
ls -1 /sys/class/leds
for sensor in /sys/bus/iio/devices/iio:device*; do
    [ -e "$sensor/name" ] && printf '%s  %s\n' "$sensor" "$(cat "$sensor/name")"
done
```

把下面两个示例路径改成实际枚举结果，选择可专用于实验的指示灯。重启或增减 IIO 设备后，按名称及属性重新确认编号。LED 的 `trigger` 当前选择值带方括号；如已绑定心跳、存储活动等触发器，可先记录当前选择，在实验期间切换为 `none`。[Linux LED class](https://docs.kernel.org/leds/leds-class.html)

```sh
export HOME_LED_BRIGHTNESS='/sys/class/leds/green:indicator/brightness'
export HOME_IIO_DIR='/sys/bus/iio/devices/iio:device0'
cat "$(dirname "$HOME_LED_BRIGHTNESS")/max_brightness"
cat "$HOME_LED_BRIGHTNESS"
cat "$HOME_IIO_DIR/in_temp_input" "$HOME_IIO_DIR/in_humidityrelative_input"
```

服务向 `brightness` 写入 1 或 0，适合二态指示灯。支持多级亮度的 PWM 灯写 1 时可能很暗，验收时同时记录数值回读和可见灯态。

温度数值 `23000` 对应 23 °C，湿度 `56000` 对应 56 %RH。采样程序分别除以 1000，接受 `0–100` %RH，拒绝空值、非整数及越界湿度。`*_raw` 配合 `*_scale` 的其他型号需要专门适配。上游 DHT11 驱动缓存样本约 2 秒，板上演示采样间隔可用 3 秒。[上游实现](https://github.com/torvalds/linux/blob/master/drivers/iio/humidity/dht11.c)

## 2. 构建与设置权限

在板上按仓库根目录的 CMake 命令配置，再构建 `home_server` 和 `home_sensor` 两个目标。以下命令从仓库根目录运行，假定构建目录是 `build`。

```sh
cmake --build build --target home_server home_sensor -j2
sudo install -d /opt/smart-home/bin
sudo install -m 0755 build/bin/home_server build/bin/home_sensor /opt/smart-home/bin/
getent passwd smarthome >/dev/null || sudo useradd --system --user-group --no-create-home --shell /usr/sbin/nologin smarthome
sudo chgrp smarthome "$HOME_LED_BRIGHTNESS"
sudo chmod g+rw "$HOME_LED_BRIGHTNESS"
sudo -u smarthome test -r "$HOME_LED_BRIGHTNESS"
sudo -u smarthome test -w "$HOME_LED_BRIGHTNESS"
sudo -u smarthome env HOME_IIO_DIR="$HOME_IIO_DIR" /opt/smart-home/bin/home_sensor
```

最后一条成功时输出形如 `{"temperature_c":23.000,"humidity_pct":56.000}` 的一行 JSON。出错时看标准错误里的属性路径及底层读写报错。服务用户需要能遍历两个 sysfs 目录、读取两项传感器属性、读写选定的亮度属性。若系统策略限制 IIO 属性读权限，仅对这两个属性授予 `smarthome` 组读权限。sysfs 节点在重启或重新绑定后重新创建。常驻部署可在 `/etc/udev/rules.d/70-smart-home-led.rules` 中加入下列规则，把设备名称替换为 `ls /sys/class/leds` 的实际值，确认板上工具的绝对路径后执行 `sudo udevadm control --reload-rules`。规则会在该 LED 下次注册时生效。

```udev
ACTION=="add", SUBSYSTEM=="leds", KERNEL=="green:indicator", RUN+="/usr/bin/chgrp smarthome /sys%p/brightness", RUN+="/usr/bin/chmod g+rw /sys%p/brightness"
```

若在 x86 开发机交叉构建，使用板厂的 Qt SDK 与匹配的工具链文件。Qt 6 SDK 通常提供 `qt-cmake`，Qt 5 SDK 可使用其随附的 CMake toolchain 文件。确认 sysroot 中的 Qt Core、Network 与板端运行库匹配。以已初始化的厂商 SDK 环境为例：

```sh
cmake -S . -B build-arm -DCMAKE_TOOLCHAIN_FILE="$SDK_TOOLCHAIN" -DBUILD_TESTING=OFF -DHOME_BUILD_PANEL=OFF
cmake --build build-arm --target home_server home_sensor -j2
file build-arm/bin/home_server build-arm/bin/home_sensor
```

`SDK_TOOLCHAIN` 填已安装的 SDK 文件路径。按板上实际运行架构检查 `file` 输出，再拷贝到 `/opt/smart-home/bin`；在板上用 `ldd /opt/smart-home/bin/home_server` 核对 Qt 运行库。

## 3. 部署与连通验证

```sh
sudo install -m 0644 board/deploy/smart-home.env.example /etc/smart-home.env
sudoedit /etc/smart-home.env
sudo install -m 0644 board/deploy/smart-home.service /etc/systemd/system/smart-home.service
sudo systemctl daemon-reload
sudo systemctl enable --now smart-home.service
systemctl status smart-home.service
journalctl -u smart-home.service -b --no-pager
```

在环境文件中填写第一节确认的两个路径。服务默认监听板上 `127.0.0.1:8765`。若界面在开发机，可运行 `ssh -N -L 18765:127.0.0.1:8765 user@board`，再从界面连接开发机 `127.0.0.1`、端口 `18765`。这种连接方式沿用开发板的 SSH 身份验证。服务示例面向单用户实验设备。单元配置的整组进程停止策略覆盖采样子进程。

## 4. 真机测试记录

| 操作 | 同时记录 | 验收依据 |
| --- | --- | --- |
| 在界面切换 LED 开关 | UI 请求与响应、板端 `brightness` 回读值、实际灯态 | 三者对应，两次开灯仍为亮 |
| 间隔 3 秒读两个样本 | `home_sensor` 输出及界面单位 | JSON 数值经过千分位换算，UI 读数在同一量级 |
| 模拟后端启动超时模式并触发采样，再点击开灯 | 采样错误、开灯响应及响应顺序 | 采样等待期间仍可控制灯 |
| 开机前断开传感器数据线，启动后测试；再关机复接并启动 | 板型、内核、错误号、驱动日志、读取耗时 | 无效采样显示错误，复接后新的采样成功 |
| 采样期间退出 Qt 界面；单独停止服务 | `systemctl stop smart-home` 和 `systemctl status smart-home` | 客户端能独立关闭，停止服务后检查 cgroup 中服务和采样进程 |

辅助程序面对打开或读取失败会记录操作、路径和当次 `errno`。可用 `sudo -u smarthome env HOME_IIO_DIR="$HOME_IIO_DIR" strace -e trace=openat,read -T /opt/smart-home/bin/home_sensor` 观察失败的调用。`EACCES` 对应权限，路径错误通常是 `ENOENT`。DHT11 无有效边沿时上游驱动可能返回 `ETIMEDOUT`，校验失败可能返回 `EIO`。RPC 层的请求超时和已返回错误的采样是两种现象，请分别记录。

采样进程把阻塞读与 Qt 事件循环隔开。服务端的超时约束针对客户端等待时间。在自定义驱动进入不可中断内核等待时，即使发出终止信号，Linux 也要等内核调用返回才能回收进程；检查驱动超时和内核栈可定位这一层。模拟测试、文件夹具测试和实板测试分别记录，硬件指标以实板测量为准。
