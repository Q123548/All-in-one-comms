#pragma once

#include <chrono>
#include <cstring>
#include <fstream>
#include <new>
#include <string>
#include <vector>
#include <glob.h>
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace video_tag {
inline std::string cpu_sensor()
{
    glob_t matches{};
    std::string path;
    if (glob("/sys/class/thermal/thermal_zone*/type", 0, nullptr, &matches) == 0) {
        for (size_t i = 0; i < matches.gl_pathc; ++i) {
            std::string type;
            std::ifstream(matches.gl_pathv[i]) >> type;
            if (type == "cpu-thermal" || type == "cpu_thermal") {
                path = matches.gl_pathv[i];
                path.replace(path.size() - 4, 4, "temp");
                break;
            }
        }
    }
    globfree(&matches);
    return path;
}

class Telemetry {
    using Clock = std::chrono::steady_clock;
    const std::string sensor = cpu_sensor();
    Clock::time_point next_temp{};
    int temp = -999999, fps100 = 0, kbps = 0;
    int64_t window = AV_NOPTS_VALUE, bytes = 0, frames = 0;

public:
    void insert(AVPacket *p, int64_t us, int64_t stamp, const std::string &camera = {}, const std::string &timings = {})
    {
        if (window == AV_NOPTS_VALUE) window = us;
        if (us - window >= 1000000) {
            fps100 = frames * 100000000LL / (us - window);
            kbps = bytes * 8000 / (us - window);
            window = us;
            frames = bytes = 0;
        }
        ++frames;
        bytes += p->size;
        if (Clock::now() >= next_temp) {
            if (!(std::ifstream(sensor) >> temp)) temp = -999999;
            next_temp = Clock::now() + std::chrono::seconds(1);
        }
        // Printable UUID + printable fields need no H.264 emulation-prevention escapes.
        std::string data = std::string(!timings.empty() ? "WFB-OSD-2026-V03|" : camera.empty() ? "WFB-OSD-2026-V01|" : "WFB-OSD-2026-V02|") +
            std::to_string(stamp) + "|" +
            std::to_string(temp) + "|" + std::to_string(fps100) + "|" + std::to_string(kbps) + "|";
        if (!camera.empty()) data += camera + "|";
        if (!timings.empty()) data += timings + "|";
        std::vector<uint8_t> sei{0, 0, 0, 1, 6, 5};
        size_t remaining = data.size();
        while (remaining >= 255) { sei.push_back(255); remaining -= 255; }
        sei.push_back(static_cast<uint8_t>(remaining));
        sei.insert(sei.end(), data.begin(), data.end());
        sei.push_back(0x80);
        // An access-unit delimiter, if present, must precede the new SEI.
        int insert = 0;
        for (int i = 0; i + 3 < p->size; ++i) {
            if (p->data[i] || p->data[i+1] || p->data[i+2] != 1) continue;
            if ((p->data[i+3] & 31) != 9) {
                insert = (i && !p->data[i-1]) ? i-1 : i;
                break;
            }
            i += 2;
        }
        int old_size = p->size;
        if (av_grow_packet(p, sei.size()) < 0) throw std::bad_alloc();
        std::memmove(p->data + insert + sei.size(), p->data + insert, old_size - insert);
        std::memcpy(p->data + insert, sei.data(), sei.size());
    }
};
}
