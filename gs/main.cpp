#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

#include "LinkConfig.hpp"
#include "rx.hpp"

// Defined by the bundled WFB-ng receiver.
void radio_loop(int argc, char *const *argv, int optind, uint32_t channel_id,
                std::unique_ptr<BaseAggregator> &aggregator, int log_interval, int rcv_buf_size);

namespace {

class StdoutAggregator final : public Aggregator
{
public:
    StdoutAggregator(const std::string &key, uint64_t epoch, uint32_t channel, bool rtp)
        : Aggregator(key, epoch, channel), rtp(rtp) {}

private:
    const bool rtp;

protected:
    void send_to_socket(const uint8_t *payload, uint16_t size) override
    {
        // RFC 4571 preserves each RTP datagram boundary across the byte-stream pipe.
        if (rtp) {
            const uint8_t length[] = {static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(size)};
            if (std::fwrite(length, 1, sizeof(length), stdout) != sizeof(length))
                throw std::runtime_error("Unable to write RTP length");
        }
        if (std::fwrite(payload, 1, size, stdout) != size || std::fflush(stdout) != 0)
        {
            throw std::runtime_error("Unable to write received payload");
        }
    }
};

}  // namespace

int main(int argc, char **argv)
{
    const bool show_help = argc == 2 && std::strcmp(argv[1], "--help") == 0;
    const bool rtp = argc >= 2 && std::strcmp(argv[1], "--rtp") == 0;
    const int first = rtp ? 2 : 1;
    if (show_help || argc <= first || argc > first + 4)
    {
        std::fprintf(show_help ? stdout : stderr,
                     "Usage: %s [--rtp] <interface> [rx-key-or- [link-id] [radio-port]]\n"
                     "Omit the key or use '-' for the built-in test key.\n"
                     "RTP mode writes length-prefixed datagrams for osd.py --rtp.\n",
                     argv[0]);
        return show_help ? 0 : 2;
    }

    try
    {
        const char *key_file = argc > first + 1 ? argv[first + 1] : nullptr;
        const uint32_t channel_id = link_config::channel_id(argc > first + 2 ? argv[first + 2] : nullptr,
                                                            argc > first + 3 ? argv[first + 3] : nullptr);
        if (sodium_init() < 0)
        {
            throw std::runtime_error("Unable to initialize libsodium");
        }

        std::unique_ptr<BaseAggregator> aggregator(new StdoutAggregator(
            link_config::KeySource(key_file, link_config::gs_test_key).path(), link_config::epoch, channel_id, rtp));
        // Present only the selected interface to WFB-ng's receive loop.
        char *interfaces[] = {argv[first], nullptr};
        radio_loop(1, interfaces, 0, channel_id, aggregator, 1000, 0);
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "gs: %s\n", error.what());
        return 1;
    }
    return 0;
}
