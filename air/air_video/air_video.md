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

