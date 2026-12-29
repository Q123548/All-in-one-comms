


	遥控接收、协议转换、串口输出


```
    WFB-RX
   │
   ▼
UDP :5800
   │
   ▼
RC Receiver
   │
   ▼
数据合法性 / SEQ / 超时检查
   │
   ▼
Latest RC State
   │
   ▼
SBUS / CRSF Encoder
   │
   ▼
UART
   │
   ▼
飞控
```