

rtl8812au:wlx00e04c881201 -> drone
rtl8812cu:wlx549c6a0b3091 -> gs


## 构建

`drone` 和 `gs` 均支持 `pc`、`rockchip` 和 `rv1126b` 三个 CMake target。
PC 构建需要本机的 `libsodium-dev` 和 `libpcap-dev`。

```bash
cmake -S drone -B drone/build
cmake -S gs -B gs/build

cmake --build drone/build --target pc rockchip
cmake --build gs/build --target pc rockchip
```

单独构建时，在 `--target` 后指定一个目标名，例如 `rv1126b`。
产物分别位于 `drone/build/<目标名>/drone` 和 `gs/build/<目标名>/gs`。

`rockchip` 使用 RK3566 Buildroot SDK，默认读取 `~/rk3566`。
SDK 在其他目录时，构建前设置 `RK_SDK` 为 SDK 根目录。

`rv1126b` 使用板端镜像对应的 Buildroot 编译器和 staging 目录，默认 SDK 根目录为 `~/rk1126b/rv1126b_linux6.1_release_v1.2.0`。SDK 在其他目录时，设置 `RV1126B_SDK` 为 SDK 根目录。
构建需要 RV1126B 版本的 libpcap 和 libsodium 开发文件。如果 libsodium 单独安装，在首次构建前将 `RV1126B_DEPS` 设为包含 `include/sodium.h` 和 `lib/libsodium.a` 的安装目录。

## 联调配置

[公共配置](include/LinkConfig.hpp) 定义了默认 Link ID、无线端口、epoch、FEC 参数和一对公开的联调密钥。所有发送模式使用 FEC 4/6（每块 4 个数据片、2 个校验片），接收端从会话公告读取 K/N。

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

## 从 RV1126B 向 PC 播放视频

两端无线网卡进入同一信道的监听模式后，先在 PC 项目目录启动接收和播放：

```bash
sudo ./gs/build/pc/gs wlx549c6a0b3091 - 814733 253 | ffplay -f mpegts -i pipe:0
```

在 RV1126B 上执行下列命令。FFmpeg 按原速读取 MP4，将 H.264 视频重新封装为 MPEG-TS，再由 `drone` 从标准输入读取并发送。两端使用相同的 Link ID、无线端口和内置联调密钥。

```bash
cd /opt/drone
ffmpeg -nostdin -v error -re -i test_1080p60_8M_h264.mp4 -map 0:v:0 -c:v copy -f mpegts pipe:1 |
  ./drone --stream wlan0 814733 253
```

一次命令播放一遍。PC 接收进程会继续等待，可再次运行板端命令重播，或在 PC 终端按 Ctrl+C 结束。

如果播放器反复报告 `Packet corrupt`，可用较低视频码率给无线链路留出余量。在 PC 上从原片生成 1080p60 的测试流：

```bash
ffmpeg -i test_1080p60_8M_h264.mp4 -map 0:v:0 -c:v libx264 -preset veryfast \
  -b:v 3500k -maxrate 3800k -bufsize 1000k -g 60 -keyint_min 60 -sc_threshold 0 \
  -f mpegts video-3m5.ts
```

将 TS 文件放到板端 `/opt/drone/video-3m5.ts` 后，沿用上述 PC 接收命令，在板端执行：

```bash
cd /opt/drone
./drone --stream wlan0 814733 253 4000 < video-3m5.ts
```

最后一个参数是有效负载发包上限，单位为 kbit/s。该模式也会拉开同一 FEC 块内校验帧的发送间隔。

### GS 视频 OSD

PC 播放器使用 Python 3、PyGObject、GTK 3 和 GStreamer 1.0，需要 `tsdemux`、`h264parse`、`avdec_h264`、`videoconvert`、`gtksink` 插件。RV1126B 构建目录会在 SDK 提供 libavformat、libavcodec、libavutil 开发文件时生成 `osd_source`。将它和同目录的 `drone` 放到板端 `/opt/drone/`。

先在 PC 项目根目录启动接收和播放器：

```bash
radio_log=$(mktemp)
sudo ./gs/build/pc/gs wlx549c6a0b3091 - 814735 253 2>"$radio_log" |
  ./gs/osd.py --radio-log "$radio_log" --clock-host root@192.168.1.100
```

然后在板端发送。使用两端共有的信道 149、20 MHz 和已验证的 1080p60 低码率版本：

```bash
cd /opt/drone
./osd_source video-3m5.ts | ./drone --stream wlan0 814735 253 4000
```

`osd_source` 按媒体时间读取 H.264 文件，在每个压缩帧中加入 SEI 遥测后输出 MPEG-TS。也可直接读取 H.264 MP4；发包上限应能承载源流及封装开销。PC 的 `--stats` 选项可同时将 OSD 数值打印到终端。

| 显示项 | 测量口径 |
|---|---|
| 源 FPS、Mbit/s | 板端按源解码时间戳，在约一秒的媒体窗口内统计 H.264 帧数和字节数，不含遥测、TS 和 FEC 开销。播放预编码文件时代表源视频参数。 |
| 解码 FPS、ms | PC 解码器最近一秒的输出帧数，以及同期按 PTS 匹配的帧在解码器输入至输出之间的平均耗时，包含解码器排队与重排。 |
| 入队→显示提交 | 从板端封装前打标到同帧送入 PC 显示组件的时间，包含收发队列、链路、解码与转换，不含面板扫描。通过免密 SSH 定期比较两端单调时钟，显示的误差估计为最佳探测往返时间的一半。省略 `--clock-host` 或校时失效时显示 `--`。 |
| CPU 温度 | 板端 CPU 热区温度和 PC 可见的 CPU 热区温度。虚拟机未暴露传感器时显示 `--`。 |
| MPP 相机与编码 | 新版 `mpp_camera` 随帧发送分辨率、输入格式与步幅、目标帧率、H.264 profile/level、CABAC、GOP、重编码次数上限、CBR 目标与上下限。采集→取帧和编码耗时对应当前显示帧，单位为 ms。 |
| 无线接收 | 每根天线按频率、MCS、带宽列出包数，以及 RSSI、SNR 的最小/平均/最大值。 |
| 链路统计 | 每个接收统计周期显示收发包数和字节数、会话包、数据包、唯一包、解密错误、坏包、FEC 恢复、丢包及分片计数。收到会话日志时显示 epoch、FEC 类型和 K/N。 |

接收端时序诊断可在上面的播放器命令末尾添加 `--trace /tmp/gs-frames.csv`。CSV 按帧 PTS 关联事件，时间戳为地面站单调时钟纳秒值。四个事件依次对应解码器输入（`decode_submit`）、解码器输出（`decode_done`）、待显示队列入口（`display_enqueue`）和 GTK sink 入口（`gtk_sink_input`）。GTK 桌面合成器的 DRM commit 和 page flip 时间在此链路中不可见。

待显示队列位于解码器之后、颜色转换之前，最多保留一个等待帧。显示处理落后时，新帧替换仍在等待的旧帧，正在处理的帧继续完成。正常结束且日志完整时，可比较队列入口和 GTK sink 入口的 PTS 来识别跳过的帧。无线 FEC 重组、stdout 管道反压和解码器内部重排仍可能引入延迟。

### RV1126B 实时摄像头 · MPP H.264 1080p60

板端使用 IMX415 的 1920×1080@90 模式，ISP 主通道 `/dev/video12` 输出 NV12。
`camera_mpp.sh` 通过 DMA-BUF 采集，使用 `videorate` 转为固定 60 FPS，再由 Rockchip `mpph264enc` 硬编码，目标码率 3.5 Mbit/s、Level 4.2、GOP 60。输出为 MPEG-TS。ISP 的 `rkaiq_3A_server` 应处于运行状态。

把 `drone/camera_mpp.sh` 和 RV1126B 构建的 `osd_source`、`drone` 放在板端 `/opt/drone/`。仅录制时，在板端执行：

```bash
cd /opt/drone
CAPTURE_FRAMES=900 ./camera_mpp.sh > camera.ts
```

`CAPTURE_FRAMES` 指 ISP 输入帧数，900 帧约为 10 秒；省略时持续采集。在 PC 启动上一节的 GS OSD 接收命令后，板端可实时发送：

```bash
cd /opt/drone
./camera_mpp.sh | ./osd_source - | ./drone --stream wlan0 814735 253 8000
```

按 Ctrl+C 停止。实时相机使用 8000 kbit/s 的有效负载发包上限，让较大的编码帧能尽快发完；MPP 的目标码率仍是 3.5 Mbit/s。用 GS 的未恢复丢包计数检查当前无线环境能否承受突发流量。

OSD 延迟从编码完成后的 SEI 打标开始，到 PC 提交显示为止。测量镜头到屏幕的总延迟时，让摄像头拍摄毫秒计时器，再用另一台相机将原计时器和 GS 画面同时拍入一张照片，两者读数之差即为当次估计值。

### 使用 RV1126B SDK MPP 的实拍路径

`mpp_camera` 使用 V4L2 从 `/dev/video12` 导出 NV12 DMA-BUF，并通过 MPP API 直接提交给 H.264 编码器。采集线程按 60 Hz 时间槽取帧，只保留一个待编码的最新帧，被替换的缓冲立即归还 V4L2。MPP 线程独占正在编码的 DMA-BUF，收到对应输出后归还缓冲。编码完成的 H.264 帧按顺序进入容量为 2 的队列。队列满时暂停提交新帧，采集线程仍更新最新帧。发送线程加入 OSD 遥测后封装 RTP 或 MPEG-TS。板端 stderr 每 60 个成功输出的帧报告一次分段平均耗时（ms）；定帧采集结束时也报告最后不足 60 帧的窗口。

RTP 模式的测量边界如下。所有时间戳均使用 RV1126B 的单调时钟。

| 字段 | 每帧测量范围 |
|---|---|
| `capture_to_dequeue` | V4L2 缓冲时间戳到成功取出缓冲 |
| `dequeue_to_encode` | 取帧到开始调用 MPP 编码，包括等待编码线程 |
| `encode` | 调用 MPP 编码到取得对应的 H.264 帧 |
| `tx_queue_wait` | 编码包进入应用发送队列到发送线程将其取出 |
| `rtp_packetize` | FFmpeg 写出该帧的总耗时扣除 UDP 写出回调时间 |
| `udp_send` | 该帧所有 RTP 数据报写入并刷新至本机 UDP 传输层的累计耗时 |
| `capture_to_rtp` | V4L2 缓冲时间戳到该帧最后一个 RTP 数据报本机写出完成 |

总耗时还包含回收 DMA-BUF、复制编码数据、插入 SEI 等开销。测量止于本机 UDP 输出，之后的 WFB 发送、空口传输和地面解码另计。MPEG-TS 模式只报告采集、编码和队列相关项。

在 PC 项目根目录交叉编译采集程序，头文件和 MPP 库均来自 RV1126B SDK 的 Buildroot staging 目录。RV1126B 的 libsodium 配置见构建小节。

```bash
cmake -S drone -B drone/build/rv1126b -DCOMMS_PLATFORM_SUBBUILD=ON \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/config/RockchipRV1126B.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build drone/build/rv1126b --target mpp_camera drone -j4
```

部署到板端时，将 `mpp_camera` 和 `drone` 放在 `/opt/drone/`，运行时使用配套 SDK 镜像中的 MPP 共享库。启动前释放相机节点。使用 RTP 时，在板端两个终端中依次启动发送器和相机：

```bash
/opt/drone/drone --rtp wlan0 814735 253 5600
```

```bash
/opt/drone/mpp_camera --rtp 5600
```

若 PixelPilot 反复报告 RTP gap，可将上面的相机命令替换为 `/opt/drone/mpp_camera --rtp 5600 --bitrate-kbps 4000`，在相同距离和信道下对照 60 秒。默认编码目标为 8000 kbit/s。同步观察天空端 `packets dropped`、地面 WFB 的未恢复丢包以及 PixelPilot 的 RTP gap 次数。

相机向本机 UDP 5600 发送 H.264 RTP（PT 96、90 kHz、每包最多 1200 字节）。`drone --rtp` 运行项目内置的 `wfb_tx`，使用公共配置的 FEC 4/6、MCS 和联调密钥，按数据报边界发送。地面端使用下面的配套接收命令。两个 `--rtp` 分别让 `gs` 保留包边界、让播放器解封 H.264 RTP。播放器需要 GStreamer 的 `rtpstreamdepay`、`rtpjitterbuffer` 和 `rtph264depay` 插件。

```bash
./gs/start_rtp.sh wlx549c6a0b3091
```

使用前文的 MPEG-TS 接收命令时，板端对应运行：

```bash
cd /opt/drone
./mpp_camera | ./drone --stream wlan0 814735 253 8000
```

单独验证相机时可执行 `./mpp_camera 240 > camera.ts` 录制 240 个编码帧。OSD 的入队到显示提交仍从编码完成后的打标点起算；判断 100 ms 端到端目标时使用同框计时器。

### 在 RV1126B 上用 perf 测量 drone 和 mpp_camera

**测量实际推流时的 CPU 用时。** 按上文启动 RTP 发送器和相机，等视频稳定后，在板端第三个终端执行。以下命令假设两个程序各运行一个实例，板端已安装与内核配套的 `perf`，当前用户有性能计数权限。

```sh
(
  drone_pid=$(pidof drone) || exit 1
  camera_pid=$(pidof mpp_camera) || exit 1
  perf stat -p "$drone_pid" --timeout 10000 -e task-clock -o /tmp/drone.perf &
  drone_stat=$!
  perf stat -p "$camera_pid" --timeout 10000 -e task-clock -o /tmp/mpp_camera.perf &
  camera_stat=$!
  wait "$drone_stat" && wait "$camera_stat" || exit 1
  cat /tmp/drone.perf /tmp/mpp_camera.perf
)
```

两份报告分别对应发送器和相机，各采样约 10 秒，采样结束后继续推流。`task-clock` 是该进程各线程累计占用 CPU 的时间，`seconds time elapsed` 是采样经过的墙钟时间。用 CPU 毫秒数除以墙钟毫秒数，得到平均占用的 CPU 核数。MPP 硬件编码及等待期间的耗时可结合相机 stderr 中的 `encode` 分段读数分析。

**测量固定工作量从启动到退出的时间。** 使用空闲的相机和发送网卡，在板端运行以下 MPEG-TS 管道。相机输出 600 帧后关闭管道，发送器读到 EOF 后退出。两份报告均包含相应进程的启动和收尾。

```sh
cd /opt/drone
perf stat -e task-clock -o /tmp/mpp_camera-600.perf -- ./mpp_camera 600 |
  perf stat -e task-clock -o /tmp/drone-600.perf -- ./drone --stream wlan0 814735 253 8000
cat /tmp/mpp_camera-600.perf /tmp/drone-600.perf
```

将 `wlan0` 替换为板端发送网卡。确认相机日志达到 `frames=600` 且发送器正常退出后，读取两份报告的 `seconds time elapsed`。两个程序并发运行，墙钟时间有重叠。每份报告的 `task-clock / 600` 给出对应进程平均每个输出帧的 CPU 开销。

### RK3566 的 PixelPilot OSD

在板端使用随项目提供的 PixelPilot OSD 布局和 `gs/display_pixelpilot.sh`。启动显示后，在另一个终端启动地面接收器：

```sh
./display_pixelpilot.sh
# 另一个终端
./gs --udp 5600 --pixelpilot-osd wlan1 - 814735 253
```

板端 `/root/display.sh` 默认启用 `/etc/pixelpilot/full_osd.json`。使用 `ENABLE_OSD=0 ./display.sh h264 5600` 可关闭叠加层。显示布局针对 480×800 屏，画面居中。

- **AIR / RV1126B** 显示编码帧率、码率、CPU 温度、NV12 尺寸及步幅、H.264 配置和 CBR 范围。采集→取帧与编码时间给出最近样本；七段耗时取上一个已完成的 60 帧窗口平均值，单位 ms。使用板端 `/opt/drone/mpp_camera-timing --rtp 5600 --bitrate-kbps 4000` 可发送完整数据。旧版 V01/V02 SEI 仅显示它们实际携带的字段。
- **GROUND / RK3566** 显示 WFB 收发包与字节数、会话公告与数据包、去重包数、FEC K/N、恢复和丢失数据包、分片、错误计数。每根天线按当前统计周期中采样最多的调制参数显示频率、MCS、带宽、样本数、RSSI 与 SNR 的最小/平均/最大值。接收统计周期为一秒。
- PixelPilot 本机组件显示 DRM 提交帧率、解码分辨率、接收码率、解码至显示提交耗时、CPU 负载、IO 等待和 SoC 温度。天空端编码帧率与地面端提交帧率分别计算。

`gs` 转发到本机 UDP 5600，并通过 `/run/pixelpilot.msg` 更新本地 OSD。空中端不发流时会显示等待遥测，地面端继续更新接收统计。
