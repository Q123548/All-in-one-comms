

	MAVLink双向数传
```


                       Flight Controller
                               │
                             UART
                               │
                       Telemetry Service
                        │              ▲
                        ▼              │
                   UDP :5700      UDP :5701
                        │              │
                      WFB-TX         WFB-RX
                        │              │
                        └──── 地面站 ──┘


```