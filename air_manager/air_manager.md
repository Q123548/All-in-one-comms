地面站远程配置、设备管理


```


地面站
   │
   ▼
WFB Management Stream
   │
   ▼
air_manager
   │
   ├── IPC ──► air_video
   │             视频参数 / ISP参数
   │
   ├── IPC ──► air_alink
   │             无线参数 / 自动调频
   │
   ├── IPC ──► air_rc
   │             遥控协议 / 串口参数
   │
   └── IPC ──► air_telemetry
                 数传协议 / 波特率