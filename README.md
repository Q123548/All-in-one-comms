

rtl8812au:wlx00e04c881201 -> drone
rtl8812cu:wlx549c6a0b3091 -> gs


## 构建

`drone` 和 `gs` 各有 `pc` 和 `rockchip` 两个 CMake target。
PC 构建需要本机的 `libsodium-dev` 和 `libpcap-dev`。

```bash
cmake -S drone -B drone/build
cmake -S gs -B gs/build

cmake --build drone/build --target pc rockchip
cmake --build gs/build --target pc rockchip
```

每个 target 单独构建时，把最后的目标名换成 `pc` 或 `rockchip`。
产物分别位于 `drone/build/{pc,rockchip}/drone` 和 `gs/build/{pc,rockchip}/gs`。

`rockchip` 使用 RK3566 Buildroot SDK，默认读取 `~/rk3566`。
SDK 在其他目录时，构建前设置 `RK_SDK` 为 SDK 根目录。

## 联调配置

[公共配置](config/LinkConfig.hpp) 定义了默认 Link ID、无线端口、epoch、FEC 参数和一对公开的联调密钥。修改配置后重新编译两端。

先启动接收端，再发送一条消息。联调时可以省略密钥文件。

```bash
sudo ./gs/build/pc/gs <接收网卡>
sudo ./drone/build/pc/drone <发送网卡> "hello"
```

使用配对的外部密钥时，按原来的位置传入密钥路径。

```bash
sudo ./gs/build/pc/gs <接收网卡> gs.key
sudo ./drone/build/pc/drone <发送网卡> drone.key "hello"
```

也可以传入 `-` 选用内置联调密钥，再追加 Link ID 和无线端口覆盖默认值。

## 网卡启动配置

先在各端配置无线网卡，再启动 `gs` 和 `drone`。两端默认使用信道 6、HT20。

```bash
# 接收端，默认使用 RTL8812CU
sudo bash gs/setup_wifi.sh
sudo ./gs/build/pc/gs wlx549c6a0b3091

# 发送端，在另一个终端执行，默认使用 RTL8812AU
sudo bash drone/setup_wifi.sh
sudo ./drone/build/pc/drone wlx00e04c881201 "hello"
```

两个脚本都接受 `[网卡名 [信道]]`。更换信道时，收发两端使用同一个值。
看到 `Ready` 表示网卡已进入 radiotap 监控模式，并报告了预期的信道和带宽。
配置成功后，网卡会保持监控模式。脚本只配置网卡，不启动收发程序。


iw reg get
iw dev
iw list | grep -E 'MHz \['
ethtool -i wlx00e04c881201
ethtool -i wlx549c6a0b3091

## 空口通信链路测试

两张网卡都接到同一台 Linux 测试机后，先构建 `drone` 和 `gs` 的 `pc` 目标，再运行：

```bash
sudo ./tests/test_link.sh
# 可选参数依次为 TX 网卡、RX 网卡、信道。
sudo ./tests/test_link.sh wlx00e04c881201 wlx549c6a0b3091 6
```

测试复用两端的网卡配置脚本，使用内置联调密钥。只有 `gs` 解出本次发送的测试消息才会输出 `PASS`。
测试退出时会停止自己启动的接收进程，两张网卡保持监控模式。

## 收发吞吐测试

重新构建 PC 版 `drone` 和 `gs` 后，在两张网卡所在的测试机运行：

```bash
sudo ./tests/test_throughput.sh
sudo ./tests/test_throughput.sh 10 6000 6
```

参数顺序为 `[秒数 [目标 kbit/s [信道 [TX 网卡 [RX 网卡]]]]]`。默认测 10 秒，目标 3000 kbit/s，信道 6。
测试在同一会话里连续发送 1200 字节数据包，并报告发送负载、接收有效吞吐、数据包丢失率和本地注入丢帧数。
发送和接收速率使用同一个实测发送时长计算，空口协议和 FEC 开销不计入有效载荷速率。
