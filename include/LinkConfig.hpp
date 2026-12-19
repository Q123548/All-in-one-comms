#pragma once

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <system_error>
#include <sys/mman.h>
#include <unistd.h>

namespace link_config {

constexpr uint32_t link_id = 0;
constexpr uint8_t radio_port = 0;
constexpr uint64_t epoch = 0;
constexpr int fec_k = 8;
constexpr int fec_n = 12;
// HT MCS requested by the transmitter. The receiver follows the rate of each frame.
constexpr uint8_t mcs_index = 2;

// Public test keys generated together with wfb_keygen. Use only for development.
// Each array holds the local secret key followed by the peer public key.
using TestKey = std::array<uint8_t, 64>;
constexpr TestKey drone_test_key{{
    0xe7, 0x57, 0x62, 0x4c, 0x96, 0x9d, 0x0f, 0x07,
    0x94, 0x16, 0xc5, 0x37, 0x7e, 0x5d, 0x22, 0xd8,
    0x8c, 0xbe, 0x22, 0xfa, 0xf2, 0xf2, 0xcb, 0x5f,
    0x34, 0xc1, 0x3d, 0xf8, 0x49, 0xa0, 0x2e, 0x16,
    0xb3, 0xf7, 0xba, 0x46, 0x9c, 0xf5, 0x92, 0x1f,
    0x71, 0xdf, 0x84, 0xfa, 0x60, 0xdc, 0x75, 0x71,
    0x3a, 0x03, 0xd1, 0x05, 0x71, 0x52, 0xaf, 0x03,
    0x1e, 0xf5, 0x21, 0x4b, 0xd9, 0xd5, 0xce, 0x2d,
}};

constexpr TestKey gs_test_key{{
    0xaf, 0xe0, 0xf9, 0xd6, 0x5b, 0x76, 0x35, 0xa0,
    0xe8, 0x1b, 0x75, 0xfd, 0x3e, 0xd7, 0x34, 0x78,
    0xe3, 0xbb, 0x24, 0x4e, 0x74, 0x2d, 0x3c, 0xe0,
    0x6f, 0xb1, 0xf3, 0x1e, 0x8a, 0xb8, 0x09, 0x83,
    0x15, 0x68, 0x7a, 0x23, 0x9e, 0x30, 0x5e, 0x9c,
    0xee, 0xf3, 0x2a, 0x96, 0x54, 0x34, 0xaa, 0x69,
    0xd2, 0x38, 0x1c, 0xb4, 0xdd, 0x9b, 0xbd, 0x1b,
    0x96, 0xe1, 0x5a, 0xf1, 0x70, 0x95, 0x7d, 0x42,
}};

inline uint32_t parse_channel_value(const char *text, uint32_t max_value, const char *name)
{
    char *end = nullptr;
    errno = 0;
    const int base = std::strncmp(text, "0x", 2) == 0 || std::strncmp(text, "0X", 2) == 0 ? 16 : 10;
    const unsigned long value = std::strtoul(text, &end, base);
    if (errno != 0 || end == text || *end != '\0' || value > max_value || text[0] < '0' || text[0] > '9')
    {
        throw std::invalid_argument(std::string("Invalid ") + name);
    }
    return static_cast<uint32_t>(value);
}

inline uint32_t channel_id(const char *link_id_arg, const char *radio_port_arg)
{
    const uint32_t id = link_id_arg ? parse_channel_value(link_id_arg, 0xffffff, "link ID") : link_id;
    const uint32_t port = radio_port_arg ? parse_channel_value(radio_port_arg, 0xff, "radio port") : radio_port;
    return (id << 8) | port;
}

class KeySource
{
public:
    KeySource(const char *file, const TestKey &test_key) : file(file)
    {
        if (file && std::strcmp(file, "-") != 0)
        {
            return;
        }

        // WFB-ng reads keys by path. Give it a path to the in-memory key.
        fd = memfd_create("wfb-test-key", MFD_CLOEXEC);
        if (fd < 0)
        {
            throw std::system_error(errno, std::generic_category(), "Unable to open in-memory test key");
        }

        size_t written = 0;
        while (written < test_key.size())
        {
            const ssize_t count = write(fd, test_key.data() + written, test_key.size() - written);
            if (count < 0 && errno == EINTR)
            {
                continue;
            }
            if (count <= 0)
            {
                const int error = count < 0 ? errno : EIO;
                close(fd);
                throw std::system_error(error, std::generic_category(), "Unable to write in-memory test key");
            }
            written += static_cast<size_t>(count);
        }
    }

    ~KeySource()
    {
        if (fd >= 0)
        {
            close(fd);
        }
    }

    KeySource(const KeySource &) = delete;
    KeySource &operator=(const KeySource &) = delete;

    std::string path() const
    {
        return fd >= 0 ? "/proc/self/fd/" + std::to_string(fd) : file;
    }

private:
    const char *file;
    int fd = -1;
};

}  // namespace link_config
