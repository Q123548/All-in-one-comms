#!/bin/sh
# RV1126B + IMX415. Write only MPEG-TS video to stdout.
set -eu
exec gst-launch-1.0 -q -e \
    v4l2src device=/dev/video12 io-mode=dmabuf num-buffers="${CAPTURE_FRAMES:--1}" ! \
    video/x-raw,format=NV12,width=1920,height=1080,framerate=90/1 ! \
    videorate skip-to-first=true ! video/x-raw,framerate=60/1 ! \
    mpph264enc rc-mode=cbr bps=3500000 gop=60 level=4.2 header-mode=each-idr ! \
    h264parse ! mpegtsmux alignment=7 ! fdsink fd=1 sync=false
