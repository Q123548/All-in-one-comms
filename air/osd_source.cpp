// Tag H.264 access units before they enter the drone transmit pipe.
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <glob.h>
#include <time.h>
#include "video_tag.hpp"

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/bsf.h>
}

namespace {
void check(int result, const char *operation)
{
    if (result < 0) {
        char error[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(result, error, sizeof(error));
        throw std::runtime_error(std::string(operation) + ": " + error);
    }
}

struct Source {
    AVFormatContext *input = nullptr, *output = nullptr;
    AVBSFContext *filter = nullptr;
    AVPacket *packet = av_packet_alloc();
    ~Source() {
        av_packet_free(&packet);
        av_bsf_free(&filter);
        avformat_close_input(&input);
        if (output) {
            avio_closep(&output->pb);
            avformat_free_context(output);
        }
    }
};

void stream(const char *filename)
{
    Source s;
    if (!s.packet) throw std::bad_alloc();
    const bool live = std::strcmp(filename, "-") == 0;
    AVDictionary *options = nullptr;
    if (live) {
        av_dict_set(&options, "analyzeduration", "100000", 0);
        av_dict_set(&options, "probesize", "131072", 0);
    }
    int opened = avformat_open_input(&s.input, live ? "pipe:0" : filename, nullptr, &options);
    av_dict_free(&options);
    check(opened, "open input");
    check(avformat_find_stream_info(s.input, nullptr), "read streams");
    int index = av_find_best_stream(s.input, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    check(index, "find video");
    auto *video = s.input->streams[index];
    if (video->codecpar->codec_id != AV_CODEC_ID_H264)
        throw std::runtime_error("OSD source requires H.264");
    check(av_bsf_alloc(av_bsf_get_by_name("h264_mp4toannexb"), &s.filter), "allocate H.264 filter");
    check(avcodec_parameters_copy(s.filter->par_in, video->codecpar), "copy input parameters");
    s.filter->time_base_in = video->time_base;
    check(av_bsf_init(s.filter), "init H.264 filter");
    check(avformat_alloc_output_context2(&s.output, nullptr, "mpegts", nullptr), "create MPEG-TS");
    auto *out = avformat_new_stream(s.output, nullptr);
    if (!out) throw std::bad_alloc();
    check(avcodec_parameters_copy(out->codecpar, s.filter->par_out), "copy output parameters");
    out->codecpar->codec_tag = 0;
    out->time_base = video->time_base;
    s.output->flags |= AVFMT_FLAG_FLUSH_PACKETS;
    s.output->max_delay = 0;
    check(avio_open(&s.output->pb, "pipe:1", AVIO_FLAG_WRITE), "open stdout");
    check(avformat_write_header(s.output, nullptr), "write TS header");

    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    video_tag::Telemetry telemetry;
    int64_t first = AV_NOPTS_VALUE;
    auto *p = s.packet;
    int status;
    while ((status = av_read_frame(s.input, p)) >= 0) {
        if (p->stream_index != index) {
            av_packet_unref(p);
            continue;
        }
        check(av_bsf_send_packet(s.filter, p), "convert access unit");
        // h264_mp4toannexb produces one access unit per input packet without delay.
        check(av_bsf_receive_packet(s.filter, p), "read Annex B access unit");
        if (p->dts == AV_NOPTS_VALUE) throw std::runtime_error("missing source DTS");
        auto us = av_rescale_q(p->dts, s.filter->time_base_out, AV_TIME_BASE_Q);
        if (first == AV_NOPTS_VALUE) first = us;
        if (!live)
            std::this_thread::sleep_until(start + std::chrono::microseconds(us - first));
        timespec ts{};
        if (clock_gettime(CLOCK_MONOTONIC, &ts)) throw std::runtime_error("read clock");
        telemetry.insert(p, us, ts.tv_sec * 1000000LL + ts.tv_nsec / 1000);
        p->stream_index = out->index;
        av_packet_rescale_ts(p, s.filter->time_base_out, out->time_base);
        check(av_write_frame(s.output, p), "write tagged frame");
        av_packet_unref(p);
    }
    if (status != AVERROR_EOF) check(status, "read input");
    check(av_write_trailer(s.output), "finish MPEG-TS");
}
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::cerr << "Usage: osd_source <H.264 video file or - for live MPEG-TS stdin> > video.ts\n";
        return 2;
    }
    try { stream(argv[1]); }
    catch (const std::exception &e) { std::cerr << "osd_source: " << e.what() << '\n'; return 1; }
}
