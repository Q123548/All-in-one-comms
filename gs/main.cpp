#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

#include "rx.hpp"

// Defined by the bundled WFB-ng receiver.
void radio_loop(int argc, char *const *argv, int optind, uint32_t channel_id,
                std::unique_ptr<BaseAggregator> &aggregator, int log_interval, int rcv_buf_size);

namespace {

class StdoutAggregator final : public Aggregator
{
public:
    using Aggregator::Aggregator;

protected:
    void send_to_socket(const uint8_t *payload, uint16_t size) override
    {
        if (std::fwrite(payload, 1, size, stdout) != size || std::fflush(stdout) != 0)
        {
            throw std::runtime_error("Unable to write received payload");
        }
    }
};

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
    if (show_help || argc < 3 || argc > 5)
    {
        std::fprintf(show_help ? stdout : stderr,
                     "Usage: %s <interface> <rx-key> [link-id] [radio-port]\n"
                     "Link ID and radio port default to 0. Decimal and 0x hex are accepted.\n"
                     "Received payload bytes are written to stdout.\n",
                     argv[0]);
        return show_help ? 0 : 2;
    }

    try
    {
        const uint32_t link_id = argc >= 4 ? parse_channel_value(argv[3], 0xffffff, "link ID") : 0;
        const uint32_t radio_port = argc >= 5 ? parse_channel_value(argv[4], 0xff, "radio port") : 0;
        const uint32_t channel_id = (link_id << 8) | radio_port;
        if (sodium_init() < 0)
        {
            throw std::runtime_error("Unable to initialize libsodium");
        }

        std::unique_ptr<BaseAggregator> aggregator(new StdoutAggregator(argv[2], 0, channel_id));
        // Present only the selected interface to WFB-ng's receive loop.
        char *interfaces[] = {argv[1], nullptr};
        radio_loop(1, interfaces, 0, channel_id, aggregator, 1000, 0);
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "gs: %s\n", error.what());
        return 1;
    }
    return 0;
}
