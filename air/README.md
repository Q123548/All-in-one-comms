


```
                     air_supervisor
                            │
                   监控 / 重启 / 恢复
                            │
     ┌────────────┬─────────┼──────────┬───────────┐
     │            │         │          │           │
 air_video     air_rc   air_telemetry air_alink air_manager
     │            │         │          │           │
     └────────────┴─────────┴──────────┴───────────┘
                            │
                    WFB-NG TX / RX
                            │
                       RTL8812CU

```