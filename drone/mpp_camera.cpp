// RV1126B ISP mainpath -> NV12 DMA-BUF -> MPP H.264 -> RTP/UDP or MPEG-TS.
#include <cerrno>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <poll.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <vector>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <rockchip/rk_mpi.h>
#include "video_tag.hpp"

extern "C" {
#include <libavformat/avformat.h>
}

namespace {
constexpr int width = 1920, height = 1080, fps = 60, bitrate = 8000000;
constexpr int min_bitrate = bitrate*15/16, max_bitrate = bitrate*17/16;
constexpr int profile = 100, level = 42, cabac = 1, gop = fps, max_reenc = 0;
constexpr auto capture_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;

void checked(int rc, const char *action)
{
    if (rc != 0) throw std::runtime_error(std::string(action) + " (" + std::to_string(rc) + ")");
}

void request(int fd, unsigned long cmd, void *arg, const char *action)
{
    int rc;
    do { rc = ioctl(fd, cmd, arg); } while (rc < 0 && errno == EINTR);
    if (rc < 0) throw std::system_error(errno, std::generic_category(), action);
}

int64_t now_us()
{
    timespec t{};
    checked(clock_gettime(CLOCK_MONOTONIC, &t), "clock_gettime");
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

struct Camera {
    int fd = -1;
    bool streaming = false;
    std::vector<MppBuffer> buffers;
    std::vector<int> exports; // EXT_DMA imports may borrow the original descriptor.
    int stride = 0;

    ~Camera() {
        auto type = capture_type;
        if (streaming) ioctl(fd, VIDIOC_STREAMOFF, &type);
        for (auto b : buffers) if (b) mpp_buffer_put(b);
        for (int dma_fd : exports) close(dma_fd);
        if (fd >= 0) close(fd);
    }

    void queue(unsigned index) {
        v4l2_plane plane{};
        v4l2_buffer b{};
        b.type = capture_type;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = index;
        b.m.planes = &plane;
        b.length = 1;
        request(fd, VIDIOC_QBUF, &b, "queue ISP buffer");
    }

    void open_mainpath() {
        fd = open("/dev/video12", O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) throw std::system_error(errno, std::generic_category(), "open /dev/video12");
        v4l2_format f{};
        f.type = capture_type;
        auto &p = f.fmt.pix_mp;
        p.width = width;
        p.height = height;
        p.pixelformat = V4L2_PIX_FMT_NV12;
        request(fd, VIDIOC_S_FMT, &f, "select NV12");
        stride = p.plane_fmt[0].bytesperline;
        if (p.width != width || p.height != height || p.pixelformat != V4L2_PIX_FMT_NV12 ||
            p.num_planes != 1 || stride < width || p.plane_fmt[0].sizeimage != stride*height*3/2u)
            throw std::runtime_error("unsupported ISP NV12 layout");
        v4l2_requestbuffers req{};
        req.count = 4;
        req.type = capture_type;
        req.memory = V4L2_MEMORY_MMAP;
        request(fd, VIDIOC_REQBUFS, &req, "allocate ISP buffers");
        if (req.count < 2) throw std::runtime_error("too few ISP buffers");
        buffers.resize(req.count);
        for (unsigned i = 0; i < req.count; ++i) {
            v4l2_exportbuffer exp{};
            exp.type = capture_type;
            exp.index = i;
            exp.flags = O_CLOEXEC;
            request(fd, VIDIOC_EXPBUF, &exp, "export DMA-BUF");
            MppBufferInfo info{};
            info.type = MPP_BUFFER_TYPE_EXT_DMA;
            info.fd = exp.fd;
            info.size = p.plane_fmt[0].sizeimage;
            int rc = mpp_buffer_import(&buffers[i], &info);
            exports.push_back(exp.fd);
            checked(rc, "import camera DMA-BUF");
            queue(i);
        }
        auto type = capture_type;
        request(fd, VIDIOC_STREAMON, &type, "start ISP");
        streaming = true;
    }
};

struct Encoder {
    MppCtx ctx = nullptr;
    MppApi *api = nullptr;
    MppEncCfg cfg = nullptr;
    MppFrame frame = nullptr;
    MppPacket packet = nullptr;

    ~Encoder() {
        if (packet) mpp_packet_deinit(&packet);
        if (frame) mpp_frame_deinit(&frame);
        if (cfg) mpp_enc_cfg_deinit(cfg);
        if (ctx) mpp_destroy(ctx);
    }

    void init(int stride) {
        checked(mpp_create(&ctx, &api), "create MPP");
        RK_S64 timeout = 1000;
        checked(api->control(ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout), "set output timeout");
        checked(mpp_init(ctx, MPP_CTX_ENC, MPP_VIDEO_CodingAVC), "init H.264");
        checked(mpp_enc_cfg_init(&cfg), "create config");
        checked(api->control(ctx, MPP_ENC_GET_CFG, cfg), "read config");
        auto set = [&](const char *key, int value) { checked(mpp_enc_cfg_set_s32(cfg, key, value), key); };
        set("prep:width", width); set("prep:height", height);
        set("prep:hor_stride", stride); set("prep:ver_stride", height);
        set("prep:format", MPP_FMT_YUV420SP);
        set("rc:mode", MPP_ENC_RC_MODE_CBR);
        set("rc:bps_target", bitrate); set("rc:bps_max", max_bitrate); set("rc:bps_min", min_bitrate);
        set("rc:fps_in_num", fps); set("rc:fps_out_num", fps);
        set("rc:fps_in_denom", 1); set("rc:fps_out_denom", 1);
        set("rc:gop", gop); set("rc:max_reenc_times", max_reenc);
        set("h264:profile", profile); set("h264:level", level); set("h264:cabac_en", cabac);
        checked(api->control(ctx, MPP_ENC_SET_CFG, cfg), "apply MPP config");
        MppEncHeaderMode mode = MPP_ENC_HEADER_MODE_EACH_IDR;
        checked(api->control(ctx, MPP_ENC_SET_HEADER_MODE, &mode), "repeat SPS/PPS");
        checked(mpp_frame_init(&frame), "create frame");
        mpp_frame_set_width(frame, width); mpp_frame_set_height(frame, height);
        mpp_frame_set_hor_stride(frame, stride); mpp_frame_set_ver_stride(frame, height);
        mpp_frame_set_fmt(frame, MPP_FMT_YUV420SP);
    }

    void encode(MppBuffer buffer, int64_t pts) {
        mpp_frame_set_buffer(frame, buffer);
        mpp_frame_set_pts(frame, pts);
        checked(api->encode_put_frame(ctx, frame), "submit frame");
        checked(api->encode_get_packet(ctx, &packet), "receive H.264");
        if (!packet || !mpp_packet_get_length(packet) || mpp_packet_get_pts(packet) != pts)
            throw std::runtime_error("encoder returned no matching access unit");
    }
};

struct PacketDeleter {
    void operator()(AVPacket *p) const { av_packet_free(&p); }
};

struct Encoded {
    std::unique_ptr<AVPacket, PacketDeleter> packet;
    int64_t pts, stamp, capture_us, encode_us;
};

struct Raw {
    unsigned index;
    int64_t pts, captured, dequeued;
};

struct Pipeline {
    std::mutex mutex;
    std::condition_variable changed;
    Raw latest{};
    bool pending = false, finished = false;
    std::exception_ptr error;
    std::deque<Encoded> packets;
    static constexpr size_t capacity = 2;

    void fail() {
        std::lock_guard<std::mutex> lock(mutex);
        if (!error) error = std::current_exception();
        changed.notify_all();
    }
};

struct Output {
    AVFormatContext *mux = nullptr;
    AVStream *video = nullptr;
    video_tag::Telemetry telemetry;
    ~Output() {
        if (mux) { avio_closep(&mux->pb); avformat_free_context(mux); }
    }
    std::string camera_config;
    void init(int stride, unsigned port) {
        camera_config = std::to_string(width) + "x" + std::to_string(height) + " NV12 stride=" +
            std::to_string(stride) + "x" + std::to_string(height) + " " + std::to_string(fps) +
            " FPS|H.264 profile=" + std::to_string(profile) + " level=" + std::to_string(level) +
            " CABAC=" + std::to_string(cabac) + " GOP=" + std::to_string(gop) + " reenc=" +
            std::to_string(max_reenc) + "|CBR " + std::to_string(bitrate) + " bit/s [" +
            std::to_string(min_bitrate) + ", " + std::to_string(max_bitrate) + "]";
        std::string url = port ? "rtp://127.0.0.1:" + std::to_string(port) + "?pkt_size=1200" : "pipe:1";
        checked(avformat_alloc_output_context2(&mux, nullptr, port ? "rtp" : "mpegts", url.c_str()), "create mux");
        video = avformat_new_stream(mux, nullptr);
        if (!video) throw std::bad_alloc();
        video->time_base = {1, 90000};
        video->avg_frame_rate = {fps, 1};
        auto *p = video->codecpar;
        p->codec_type = AVMEDIA_TYPE_VIDEO; p->codec_id = AV_CODEC_ID_H264;
        p->width = width; p->height = height;
        mux->flags |= AVFMT_FLAG_FLUSH_PACKETS;
        mux->max_delay = 0;
        checked(avio_open(&mux->pb, url.c_str(), AVIO_FLAG_WRITE), "open output");
        AVDictionary *options = nullptr;
        if (port) {
            mux->packet_size = 1200;
            av_dict_set(&options, "rtpflags", "skip_rtcp", 0);
            av_dict_set(&options, "payload_type", "96", 0);
        } else {
            av_dict_set(&options, "omit_video_pes_length", "0", 0);
        }
        int rc = avformat_write_header(mux, &options);
        av_dict_free(&options);
        checked(rc, "write output header");
    }
    void write(Encoded &frame) {
        auto *packet = frame.packet.get();
        telemetry.insert(packet, frame.pts, frame.stamp, camera_config + "|" + std::to_string(frame.capture_us) +
                         "|" + std::to_string(frame.encode_us));
        packet->stream_index = video->index;
        packet->pts = packet->dts = av_rescale_q(frame.pts, AV_TIME_BASE_Q, video->time_base);
        packet->duration = av_rescale_q(1, AVRational{1, fps}, video->time_base);
        checked(av_write_frame(mux, packet), "write video frame");
    }
};

void capture(Camera &cam, Pipeline &state) {
    int64_t start = -1, prev_slot = -1;
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            if (state.finished || state.error) return;
        }
        pollfd ready{cam.fd, POLLIN, 0};
        int rc = poll(&ready, 1, 100);
        if (rc < 0 && errno == EINTR) continue;
        if (rc < 0) throw std::system_error(errno, std::generic_category(), "poll camera");
        if (!rc) continue;
        v4l2_plane plane{};
        v4l2_buffer b{};
        b.type = capture_type; b.memory = V4L2_MEMORY_MMAP;
        b.m.planes = &plane; b.length = 1;
        if (ioctl(cam.fd, VIDIOC_DQBUF, &b) < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            throw std::system_error(errno, std::generic_category(), "dequeue ISP frame");
        }
        if ((b.flags & V4L2_BUF_FLAG_TIMESTAMP_MASK) != V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC)
            throw std::runtime_error("ISP does not expose monotonic capture timestamps");
        int64_t capture = b.timestamp.tv_sec * 1000000LL + b.timestamp.tv_usec;
        int64_t entered = now_us();
        if (start < 0) start = capture;
        int64_t slot = ((capture - start)*fps + 500000)/1000000;
        // Keep the first fresh frame per 60 Hz slot; discard backlog before encoding.
        if ((b.flags & V4L2_BUF_FLAG_ERROR) || slot <= prev_slot || entered - capture > 65000) {
            cam.queue(b.index);
            continue;
        }
        prev_slot = slot;
        Raw raw{b.index, slot * 1000000 / fps, capture, entered};
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.pending) cam.queue(state.latest.index);
        state.latest = raw;
        state.pending = true;
        state.changed.notify_all();
    }
}

void encode(Camera &cam, Encoder &enc, Pipeline &state, unsigned limit) {
    int64_t age_sum = 0, encode_sum = 0;
    for (unsigned frames = 0; !limit || frames < limit;) {
        Raw raw;
        {
            std::unique_lock<std::mutex> lock(state.mutex);
            state.changed.wait(lock, [&] {
                return state.error || (state.pending && state.packets.size() < Pipeline::capacity);
            });
            if (state.error) return;
            raw = state.latest;
            state.pending = false;
        }
        auto begin = now_us();
        if (begin - raw.captured > 65000) {
            cam.queue(raw.index);
            continue;
        }
        enc.encode(cam.buffers.at(raw.index), raw.pts);
        auto stamp = now_us();
        cam.queue(raw.index);
        Encoded item;
        item.packet.reset(av_packet_alloc());
        if (!item.packet) throw std::bad_alloc();
        checked(av_new_packet(item.packet.get(), mpp_packet_get_length(enc.packet)), "allocate encoded packet");
        memcpy(item.packet->data, mpp_packet_get_pos(enc.packet), item.packet->size);
        RK_S32 intra = 0;
        if (mpp_packet_has_meta(enc.packet))
            mpp_meta_get_s32(mpp_packet_get_meta(enc.packet), KEY_OUTPUT_INTRA, &intra);
        if (intra) item.packet->flags |= AV_PKT_FLAG_KEY;
        mpp_packet_deinit(&enc.packet);
        item.pts = raw.pts;
        item.stamp = stamp;
        item.capture_us = raw.dequeued - raw.captured;
        item.encode_us = stamp - begin;
        age_sum += item.capture_us;
        encode_sum += item.encode_us;
        if (++frames % fps == 0) {
            fprintf(stderr, "MPP frames=%u capture_to_dequeue=%.1f ms encode=%.1f ms\n",
                    frames, age_sum / (fps*1000.), encode_sum / (fps*1000.));
            age_sum = encode_sum = 0;
        }
        std::lock_guard<std::mutex> lock(state.mutex);
        state.packets.push_back(std::move(item));
        state.finished = limit && frames == limit;
        state.changed.notify_all();
    }
}

void run(unsigned limit, unsigned port) {
    Camera cam;
    Encoder enc;
    Output out;
    cam.open_mainpath();
    enc.init(cam.stride);
    out.init(cam.stride, port);
    Pipeline state;
    std::thread encoder;
    std::thread camera([&] {
        try { capture(cam, state); } catch (...) { state.fail(); }
    });
    try {
        encoder = std::thread([&] {
            try { encode(cam, enc, state, limit); } catch (...) { state.fail(); }
        });
        for (;;) {
            Encoded item;
            {
                std::unique_lock<std::mutex> lock(state.mutex);
                state.changed.wait(lock, [&] { return state.error || state.finished || !state.packets.empty(); });
                if (state.error || state.packets.empty()) break;
                item = std::move(state.packets.front());
                state.packets.pop_front();
                state.changed.notify_all();
            }
            out.write(item);
        }
    } catch (...) { state.fail(); }
    camera.join();
    if (encoder.joinable()) encoder.join();
    if (state.error) std::rethrow_exception(state.error);
    checked(av_write_trailer(out.mux), "finish output");
}

unsigned parse_number(const char *text, unsigned maximum) {
    char *end = nullptr;
    unsigned long value = strtoul(text, &end, 10);
    if (!*text || *end || *text == '-' || value > maximum)
        throw std::invalid_argument("invalid numeric argument");
    return value;
}
}

int main(int argc, char **argv) {
    try {
        unsigned port = 0;
        int arg = 1;
        if (arg < argc && !strcmp(argv[arg], "--rtp")) {
            if (++arg == argc || !(port = parse_number(argv[arg++], 65534)))
                throw std::invalid_argument("expected local RTP port 1..65534");
        }
        unsigned frames = arg < argc ? parse_number(argv[arg++], 10000000) : 0;
        if (arg != argc) throw std::invalid_argument("usage: mpp_camera [--rtp PORT] [frames]");
        run(frames, port);
    } catch (const std::exception &e) { fprintf(stderr, "mpp_camera: %s\n", e.what()); return 1; }
}
