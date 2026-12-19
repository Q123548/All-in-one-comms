#!/usr/bin/python3
"""Display H.264 MPEG-TS from gs on stdin with receiver and frame telemetry."""
import argparse
import csv
from collections import OrderedDict, deque
from pathlib import Path
import re
import select
import subprocess
import sys
import threading
import time

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("Gst", "1.0")
from gi.repository import GLib, Gst, Gtk

# Annex-B SEI, user_data_unregistered (type 5), then size and the 16-byte UUID.
TAG = re.compile(rb"\x00\x00\x01\x06\x05(\xff*[^\xff])(WFB-OSD-2026-V0[12]\|[ -~]{1,512}?\|)\x80")


def frame_tag(data):
    match = TAG.search(data)
    if not match or len(match[2]) != sum(match[1]):
        return None
    version, *fields = match[2][:-1].decode("ascii").split("|")
    try:
        if version.endswith("1") and len(fields) == 4:
            camera = ()
        elif version.endswith("2") and len(fields) == 9:
            capture, encode = (int(us) / 1000 for us in fields[7:])
            camera = (*fields[4:7], f"采集→取帧 {capture:.1f} ms · 编码 {encode:.1f} ms")
        else:
            return None
        return (*map(int, fields[:4]), camera)
    except ValueError:
        return None


def local_cpu_sensor():
    for zone in Path("/sys/class/thermal").glob("thermal_zone*"):
        try:
            if (zone / "type").read_text().strip() in {"cpu-thermal", "cpu_thermal", "x86_pkg_temp"}:
                return zone / "temp"
        except OSError:
            continue
    return None


def read_clock(host, values, stop):
    # Use one SSH connection per burst. The startup handshake is outside the probes.
    command = ('python3 -u -c "import time,sys; print(0); '
               '[print(time.monotonic_ns()//1000) for line in sys.stdin]"')
    while not stop.is_set():
        try:
            with subprocess.Popen(["ssh", "-oBatchMode=yes", "-oConnectTimeout=3", "--",
                                   host, command], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, bufsize=0) as ssh:
                try:
                    def sample():
                        if not select.select([ssh.stdout], [], [], 3)[0]:
                            raise TimeoutError("clock probe timed out")
                        return int(ssh.stdout.readline())

                    sample()
                    probes = []
                    for _ in range(7):
                        before = time.monotonic_ns() // 1000
                        ssh.stdin.write(b"\n")
                        remote = sample()
                        after = time.monotonic_ns() // 1000
                        probes.append((after - before, (after + before) // 2 - remote))
                    rtt, offset = min(probes)
                    values["clock"] = (time.monotonic(), offset, rtt)
                finally:
                    if ssh.poll() is None:
                        ssh.terminate()
        except (OSError, ValueError):
            pass
        stop.wait(10)


def read_radio(path, values, stop):
    with open(path, encoding="utf-8", errors="replace") as log:
        log.seek(0, 2)
        antennas = {}
        while not stop.is_set():
            line = log.readline()
            if not line:
                stop.wait(0.1)
                continue
            parts = line.rstrip().split("\t")
            try:
                if len(parts) == 5 and parts[1] == "RX_ANT":
                    freq, mcs, bw = map(int, parts[2].split(":"))
                    count, rmin, ravg, rmax, smin, savg, smax = map(int, parts[4].split(":"))
                    antenna = int(parts[3], 16)
                    antennas[freq, mcs, bw, antenna] = (
                        f"ANT{antenna:X}  {freq} MHz · MCS {mcs} · {bw} MHz · {count} 包  "
                        f"RSSI {rmin}/{ravg}/{rmax} dBm · SNR {smin}/{savg}/{smax} dB")
                elif len(parts) == 3 and parts[1] == "SESSION":
                    epoch, fec, k, n = map(int, parts[2].split(":"))
                    values["session"] = f"会话 epoch {epoch} · FEC 类型 {fec} · K/N {k}/{n}"
                elif len(parts) == 3 and parts[1] == "PKT":
                    counters = tuple(map(int, parts[2].split(":")))
                    if len(counters) == 13:
                        values["radio"] = (time.monotonic(), tuple(antennas.values()), counters)
                    antennas.clear()
            except (ValueError, IndexError):
                continue


def remember(mapping, key, value):
    mapping[key] = value
    if len(mapping) > 512:
        mapping.popitem(last=False)


class Player:
    def __init__(self, args):
        self.args = args
        self.shared = {}
        self.stop = threading.Event()
        self.trace_rows = deque(maxlen=8192)
        self.trace_lost = 0
        self.trace_writer = None
        self.pending = OrderedDict()
        self.sent = OrderedDict()
        self.frames = deque(maxlen=512)
        self.decode_ms = deque(maxlen=512)
        self.display_ms = None
        self.source = None
        self.pc_sensor = local_cpu_sensor()
        self.lock = threading.Lock()
        input_chain = "fdsrc fd=0 ! tsdemux latency=0"
        if args.rtp:
            input_chain = (
                "fdsrc fd=0 do-timestamp=true ! "
                "application/x-rtp-stream,media=video,encoding-name=H264,clock-rate=90000,payload=96 ! "
                "rtpstreamdepay ! rtpjitterbuffer latency=0 ! rtph264depay")
        self.pipeline = Gst.parse_launch(
            input_chain + " ! h264parse ! "
            "video/x-h264,stream-format=byte-stream,alignment=au ! "
            "avdec_h264 name=decoder max-threads=2 ! "
            "queue name=display_queue max-size-buffers=1 max-size-bytes=0 max-size-time=0 leaky=downstream ! "
            "videoconvert ! gtksink name=screen sync=false enable-last-sample=false")
        decoder = self.pipeline.get_by_name("decoder")
        screen = self.pipeline.get_by_name("screen")
        for pad, callback in [(decoder.get_static_pad("sink"), self.encoded),
                              (decoder.get_static_pad("src"), self.decoded),
                              (self.pipeline.get_by_name("display_queue").get_static_pad("sink"), self.enqueued),
                              (screen.get_static_pad("sink"), self.present)]:
            pad.add_probe(Gst.PadProbeType.BUFFER, callback)

        self.window = Gtk.Window(title="GS · 无线视频")
        self.window.set_default_size(960, 540)
        overlay = Gtk.Overlay()
        overlay.add(screen.get_property("widget"))
        self.label = Gtk.Label(xalign=0)
        self.label.set_halign(Gtk.Align.START)
        self.label.set_valign(Gtk.Align.START)
        self.label.set_margin_start(12)
        self.label.set_margin_top(12)
        css = Gtk.CssProvider()
        css.load_from_data(b"label { color: white; background-color: rgba(0,0,0,0.75); padding: 8px; font: bold 15px monospace; }")
        self.label.get_style_context().add_provider(css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        overlay.add_overlay(self.label)
        self.window.add(overlay)
        self.window.connect("destroy", lambda *_: Gtk.main_quit())
        bus = self.pipeline.get_bus()
        bus.add_signal_watch()
        bus.connect("message::error", self.failed)
        bus.connect("message::eos", lambda *_: Gtk.main_quit())
        self.error = None

    def failed(self, bus, msg):
        self.error, _ = msg.parse_error()
        Gtk.main_quit()

    def trace(self, event, pts):
        stamp = time.monotonic_ns()
        if self.trace_writer:
            with self.lock:
                if len(self.trace_rows) == self.trace_rows.maxlen:
                    self.trace_lost += 1
                self.trace_rows.append((stamp, pts if pts != Gst.CLOCK_TIME_NONE else "", event))
        return stamp / 1e9

    def flush_trace(self):
        if self.trace_writer:
            with self.lock:
                rows = list(self.trace_rows)
                self.trace_rows.clear()
            self.trace_writer.writerows(rows)
            self.args.trace.flush()

    def enqueued(self, pad, info):
        if self.trace_writer:
            self.trace("display_enqueue", info.get_buffer().pts)
        return Gst.PadProbeReturn.OK

    def encoded(self, pad, info):
        buf = info.get_buffer()
        now = self.trace("decode_submit", buf.pts)
        if buf.pts != Gst.CLOCK_TIME_NONE:
            data = buf.extract_dup(0, min(buf.get_size(), 4096))
            tag = frame_tag(data)
            with self.lock:
                remember(self.pending, buf.pts, (now, tag))
        return Gst.PadProbeReturn.OK

    def decoded(self, pad, info):
        pts = info.get_buffer().pts
        now = self.trace("decode_done", pts)
        with self.lock:
            self.frames.append(now)
            record = self.pending.pop(pts, None)
            if record:
                entered, tag = record
                self.decode_ms.append((now, (now - entered) * 1000))
                if tag:
                    remember(self.sent, pts, tag)
        return Gst.PadProbeReturn.OK

    def present(self, pad, info):
        pts = info.get_buffer().pts
        now = self.trace("gtk_sink_input", pts)
        with self.lock:
            tag = self.sent.pop(pts, None)
            if tag:
                remote, temp, fps, kbps, camera = tag
                self.source = (now, temp, fps, kbps, camera)
                clock = self.shared.get("clock")
                self.display_ms = None
                if clock and now - clock[0] < 25 and clock[2] < 20000:
                    delay = (now * 1e6 - remote - clock[1]) / 1000
                    if 0 <= delay < 60000:
                        self.display_ms = (delay, clock[2] / 2000)
        return Gst.PadProbeReturn.OK

    def refresh(self):
        self.flush_trace()
        now = time.monotonic()
        with self.lock:
            frames = sum(t >= now - 1 for t in self.frames)
            delays = [d for t, d in self.decode_ms if t >= now - 1]
            source = self.source
            display = self.display_ms
        fps = bitrate = temp = latency = "--"
        camera = ()
        if source and now - source[0] < 2:
            _, t, f, k, camera = source
            if f:
                fps, bitrate = f"{f / 100:.1f}", f"{k / 1000:.2f}"
            if t != -999999:
                temp = f"{t / 1000:.1f}"
            if display:
                latency = f"{display[0]:.0f} ms (时钟 ±{display[1]:.1f} ms)"
        decode = f"{sum(delays)/len(delays):.1f}" if delays else "--"
        radio = ["无线接收 --"]
        sample = self.shared.get("radio")
        if sample and now - sample[0] < 2.5:
            _, antennas, counts = sample
            total, size, errors, sessions, data, unique, recovered, lost, bad, out, out_size, frags, missing = counts
            radio = [*antennas,
                     f"接收 {total} 包 / {size} B · 会话包 {sessions} · 数据包 {data} · 唯一 {unique}",
                     f"解密错误 {errors} · 坏包 {bad} · FEC恢复 {recovered} · 丢包 {lost}",
                     f"输出 {out} 包 / {out_size} B · 分片 {frags} · 丢失分片 {missing}"]
            if "session" in self.shared:
                radio.append(self.shared["session"])
        pc_temp = "--"
        if self.pc_sensor:
            try:
                pc_temp = f"{int(self.pc_sensor.read_text()) / 1000:.1f}"
            except (OSError, ValueError):
                pass
        lines = [*camera, f"源 {fps} FPS · {bitrate} Mbit/s    CPU 板端 {temp} °C / PC {pc_temp} °C",
                 f"解码 {frames} FPS · {decode} ms    入队→显示提交 {latency}", *radio]
        self.label.set_text("\n".join(lines))
        if self.args.stats:
            print(" | ".join(lines), file=sys.stderr, flush=True)
        return True

    def run(self):
        if self.args.trace:
            self.trace_writer = csv.writer(self.args.trace)
            self.trace_writer.writerow(("monotonic_ns", "pts_ns", "event"))
        for target, arg in [(read_clock, self.args.clock_host), (read_radio, self.args.radio_log)]:
            if arg:
                threading.Thread(target=target, args=(arg, self.shared, self.stop), daemon=True).start()
        self.refresh()
        GLib.timeout_add(1000, self.refresh)
        self.window.show_all()
        try:
            self.pipeline.set_state(Gst.State.PLAYING)
            Gtk.main()
        finally:
            self.stop.set()
            self.pipeline.set_state(Gst.State.NULL)
            self.flush_trace()
            if self.trace_lost:
                print(f"trace overflow: {self.trace_lost} records lost", file=sys.stderr)
        if self.error:
            sys.exit(str(self.error))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rtp", action="store_true", help="read framed H.264 RTP from gs --rtp")
    parser.add_argument("--radio-log", help="gs stderr log")
    parser.add_argument("--clock-host", help="SSH peer used for clock calibration")
    parser.add_argument("--trace", type=argparse.FileType("w"), metavar="CSV",
                        help="record per-buffer monotonic timestamps by PTS")
    parser.add_argument("--stats", action="store_true", help="also print OSD statistics to stderr")
    args = parser.parse_args()
    Gst.init(None)
    Player(args).run()
