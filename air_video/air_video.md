# 

## 任务

摄像头、ISP、MPP编码、RTP发送



数据流

```
IMX415
   │ MIPI CSI-2
   ▼
Rockchip CIF / ISP ◄──── RKAIQ / IQ File
   │
   │ NV12 DMA-BUF
   ▼
V4L2 Capture
   │
   │ DMA-BUF FD
   ▼
MPP Hardware Encoder
   │
   │ H.264 / H.265
   ▼
RTP Packetizer
   │
   ▼
UDP 127.0.0.1:5600
   │
   ▼
WFB-TX
   │
   ▼
RTL8812CU

ISP → DMA-BUF → MPP

```

| 参数 | 建议初始值 |
|---|---|
| 分辨率 | 1920×1080 |
| FPS | 60 / 90 |
| 像素格式 | NV12 |
| 编码格式 | H.264 |
| 码率控制 | CBR |
| 默认码率 | 8Mbps |
| GOP | 0.5～1秒 |
| B帧 | 禁用 |
| RTP Payload | 1200～1400 Bytes，按WFB限制验证 |
| DMA-BUF | 启用 |
| 低延迟编码 | 启用，需验证MPP支持情况 |



```
cmake -S . -B build/camera-rv1126b -DCMAKE_BUILD_TYPE=Release
cmake --build build/camera-rv1126b --target air_video --parallel
```



```
gst-launch-1.0 -v \
  udpsrc port=5600 caps='application/x-rtp,media=video,encoding-name=H264,clock-rate=90000,payload=96' \
  ! rtpjitterbuffer latency=0 ! rtph264depay ! h264parse \
  ! avdec_h264 ! videoconvert ! autovideosink sync=false
```


```
/root/mpp_camera_lan --rtp 192.168.1.100:5600
```