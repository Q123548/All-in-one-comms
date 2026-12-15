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

}  // namespace

int main(int argc, char **argv)
{
    const bool show_help = argc == 2 && std::strcmp(argv[1], "--help") == 0;
    if (show_help || argc < 2 || argc > 5)
    {
        std::fprintf(show_help ? stdout : stderr,
                     "Usage: %s <interface> [rx-key-or- [link-id] [radio-port]]\n"
                     "Omit the key or use '-' for the built-in test key.\n"
                     "Received payload bytes are written to stdout.\n",
                     argv[0]);
        return show_help ? 0 : 2;
    }

    try
    {
        const char *key_file = argc >= 3 ? argv[2] : nullptr;
        const uint32_t channel_id = link_config::channel_id(argc >= 4 ? argv[3] : nullptr,
                                                            argc >= 5 ? argv[4] : nullptr);
        if (sodium_init() < 0)
        {
            throw std::runtime_error("Unable to initialize libsodium");
        }

        std::unique_ptr<BaseAggregator> aggregator(new StdoutAggregator(
            link_config::KeySource(key_file, link_config::gs_test_key).path(), link_config::epoch, channel_id));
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
