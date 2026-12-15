#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/ioctl.h>

#include "zfex.h"

// The bundled WFB-ng TX header expects these names from its caller.
using std::runtime_error;
using std::string;
using std::vector;
#include "tx.hpp"

namespace {

uint32_t parse_channel_value(const char *text, uint32_t max_value, const char *name)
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

}  // namespace

int main(int argc, char **argv)
{
    const bool show_help = argc == 2 && std::strcmp(argv[1], "--help") == 0;
    if (show_help || argc < 4 || argc > 6)
    {
        std::fprintf(show_help ? stdout : stderr,
                     "Usage: %s <interface> <tx-key> <message> [link-id] [radio-port]\n"
                     "Link ID and radio port default to 0. Decimal and 0x hex are accepted.\n",
                     argv[0]);
        return show_help ? 0 : 2;
    }

    try
    {
        const size_t size = std::strlen(argv[3]);
        if (size == 0 || size > MAX_PAYLOAD_SIZE)
        {
            std::fprintf(stderr, "Message must contain 1 to %zu bytes.\n", size_t{MAX_PAYLOAD_SIZE});
            return 2;
        }
        const uint32_t link_id = argc >= 5 ? parse_channel_value(argv[4], 0xffffff, "link ID") : 0;
        const uint32_t radio_port = argc >= 6 ? parse_channel_value(argv[5], 0xff, "radio port") : 0;
        const uint32_t channel_id = (link_id << 8) | radio_port;
        if (sodium_init() < 0)
        {
            throw std::runtime_error("Unable to initialize libsodium");
        }

        std::vector<tags_item_t> tags;
        const std::vector<std::string> interfaces{argv[1]};
        auto radio = init_radiotap_header(0, false, false, 20, 1, false, 1);
        
        RawSocketTransmitter tx(8, 12, argv[2], 0, channel_id, 0, tags,
                                interfaces, radio, FRAME_TYPE_DATA, false, 0, 0, 5000);
        tx.select_output(0);
        tx.send_session_key();
        tx.send_packet(reinterpret_cast<const uint8_t *>(argv[3]), size, 0);

        // Complete the FEC block so a one-shot transmission includes parity.
        while (tx.send_packet(nullptr, 0, WFB_PACKET_FEC_ONLY))
        {
        }

        uint32_t injected_packets = 0;
        uint32_t dropped_packets = 0;
        uint32_t injected_bytes = 0;
        tx.dump_stats(get_time_ms(), injected_packets, dropped_packets, injected_bytes);
        if (dropped_packets != 0)
        {
            throw std::runtime_error("Local frame injection dropped " + std::to_string(dropped_packets) + " packet(s)");
        }
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "drone: %s\n", error.what());
        return 1;
    }
    return 0;
}
