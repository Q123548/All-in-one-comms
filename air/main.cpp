#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/ioctl.h>

#include "LinkConfig.hpp"
#include "zfex.h"

// The bundled WFB-ng TX header expects these names from its caller.
using std::runtime_error;
using std::string;
using std::vector;
#include "tx.hpp"

int wfb_tx_cli_main(int argc, char *const *argv);

namespace {

constexpr size_t benchmark_payload_size = 1200;
constexpr size_t stream_payload_size = 7 * 188;
static_assert(benchmark_payload_size <= MAX_PAYLOAD_SIZE, "Benchmark payload exceeds WFB MTU");

struct BenchmarkResult
{
    uint64_t packets;
    uint64_t elapsed_us;
};

BenchmarkResult send_benchmark(RawSocketTransmitter &tx, uint32_t duration, uint32_t rate_kbps)
{
    using Clock = std::chrono::steady_clock;

    std::array<uint8_t, benchmark_payload_size> payload{};
    const auto packet_interval = std::chrono::microseconds(payload.size() * 8000 / rate_kbps);
    const auto session_interval = std::chrono::milliseconds(SESSION_KEY_ANNOUNCE_MSEC);
    const auto start = Clock::now();
    const auto end = start + std::chrono::seconds(duration);
    auto next_packet = start;
    auto next_session = start + session_interval;
    uint64_t packets = 0;
    while (Clock::now() < end)
    {
        std::this_thread::sleep_until(next_packet);
        const auto now = Clock::now();
        if (now >= end)
        {
            break;
        }
        if (now >= next_session)
        {
            tx.send_session_key();
            next_session = now + session_interval;
        }

        tx.send_packet(payload.data(), payload.size(), 0);
        ++packets;
        next_packet = std::max(next_packet + packet_interval, Clock::now());
    }

    while (tx.send_packet(nullptr, 0, WFB_PACKET_FEC_ONLY))
    {
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start);
    return {packets, static_cast<uint64_t>(elapsed.count())};
}

void send_stream(RawSocketTransmitter &tx, uint32_t rate_kbps)
{
    // Seven MPEG-TS packets fit in one WFB payload.
    std::array<uint8_t, stream_payload_size> payload{};
    static_assert(payload.size() <= MAX_PAYLOAD_SIZE, "Stream payload exceeds WFB MTU");
    using Clock = std::chrono::steady_clock;
    const auto interval = std::chrono::milliseconds(SESSION_KEY_ANNOUNCE_MSEC);
    auto next_session = Clock::now() + interval;
    auto next_packet = Clock::now();
    while (const auto size = std::fread(payload.data(), 1, payload.size(), stdin))
    {
        if (rate_kbps)
        {
            std::this_thread::sleep_until(next_packet);
            next_packet = Clock::now() + std::chrono::nanoseconds(size * 8000000ULL / rate_kbps);
        }
        if (Clock::now() >= next_session)
        {
            tx.send_session_key();
            next_session = Clock::now() + interval;
        }
        tx.send_packet(payload.data(), size, 0);
    }
    if (std::ferror(stdin))
        throw std::runtime_error("Unable to read stream from stdin");
    while (tx.send_packet(nullptr, 0, WFB_PACKET_FEC_ONLY))
    {
    }
}

int send_rtp(char **argv)
{
    auto port = link_config::parse_channel_value(argv[5], 65534, "UDP port");
    if (!port) throw std::invalid_argument("UDP port must be positive");
    auto channel = link_config::channel_id(argv[3], argv[4]);
    link_config::KeySource key(nullptr, link_config::drone_test_key);
    std::vector<std::string> options{
        "wfb_tx", "-K", key.path(), "-k", std::to_string(link_config::fec_k),
        "-n", std::to_string(link_config::fec_n), "-M", std::to_string(link_config::mcs_index),
        "-i", std::to_string(channel >> 8), "-p", std::to_string(channel & 255),
        "-R", "1048576", // Allow a burst of RTP fragments from a large IDR frame.
        "-u", std::to_string(port), argv[2]
    };
    std::vector<char *> args;
    for (auto &option : options) args.push_back(&option[0]);
    args.push_back(nullptr);
    return wfb_tx_cli_main(options.size(), args.data());
}

}  // namespace

int main(int argc, char **argv)
{
    const bool show_help = argc == 2 && std::strcmp(argv[1], "--help") == 0;
    const bool rtp = argc >= 2 && std::strcmp(argv[1], "--rtp") == 0;
    const bool benchmark = argc >= 2 && std::strcmp(argv[1], "--benchmark") == 0;
    const bool stream = argc >= 2 && std::strcmp(argv[1], "--stream") == 0;
    const bool message_mode = !benchmark && !stream && !rtp;
    if (show_help || (rtp && argc != 6) || (benchmark && argc != 7) || (stream && argc != 5 && argc != 6) ||
        (message_mode && (argc < 3 || argc > 6)))
    {
        std::fprintf(show_help ? stdout : stderr,
                     "Usage: %s <interface> <message>\n"
                     "       %s <interface> <tx-key-or-> <message> [link-id] [radio-port]\n"
                     "       %s --benchmark <interface> <seconds> <kbps> <link-id> <radio-port>\n"
                     "       %s --stream <interface> <link-id> <radio-port> [kbps] < input.ts\n"
                     "       %s --rtp <interface> <link-id> <radio-port> <udp-port>\n"
                     "Omit the key or use '-' for the built-in test key.\n",
                     argv[0], argv[0], argv[0], argv[0], argv[0]);
        return show_help ? 0 : 2;
    }

    try
    {
        if (rtp) return send_rtp(argv);
        const char *key_file = message_mode && argc >= 4 ? argv[2] : nullptr;
        const char *message = message_mode ? argv[argc >= 4 ? 3 : 2] : "";
        const size_t size = std::strlen(message);
        const uint32_t duration = benchmark ? link_config::parse_channel_value(argv[3], 60, "duration") : 0;
        const char *rate_arg = benchmark ? argv[4] : (stream && argc == 6 ? argv[5] : nullptr);
        const uint32_t rate_kbps = rate_arg ? link_config::parse_channel_value(rate_arg, 50000, "rate") : 0;
        if (rate_arg && !rate_kbps)
            throw std::invalid_argument("Rate must be positive");
        if (benchmark && (duration == 0 || rate_kbps == 0))
        {
            throw std::invalid_argument("Benchmark duration and rate must be positive");
        }
        if (message_mode && (size == 0 || size > MAX_PAYLOAD_SIZE))
        {
            std::fprintf(stderr, "Message must contain 1 to %zu bytes.\n", size_t{MAX_PAYLOAD_SIZE});
            return 2;
        }
        const int link_arg = stream ? 3 : (benchmark ? 5 : 4);
        const uint32_t channel_id = link_config::channel_id(argc > link_arg ? argv[link_arg] : nullptr,
                                                            argc > link_arg + 1 ? argv[link_arg + 1] : nullptr);
        if (sodium_init() < 0)
        {
            throw std::runtime_error("Unable to initialize libsodium");
        }

        std::vector<tags_item_t> tags;
        const std::vector<std::string> interfaces{argv[message_mode ? 1 : 2]};
        auto radio = init_radiotap_header(0, false, false, 20, link_config::mcs_index, false, 1);
        constexpr int session_announcements = 3;
        constexpr std::chrono::milliseconds session_interval(15);
        constexpr std::chrono::microseconds fragment_interval(2000);
        // Spread parity frames across one payload interval in paced stream mode.
        const uint32_t parity_delay = stream && rate_kbps && link_config::fec_n > link_config::fec_k
            ? stream_payload_size * 8000 / rate_kbps / (link_config::fec_n - link_config::fec_k)
            : 0;
        RawSocketTransmitter tx(link_config::fec_k, link_config::fec_n,
                                link_config::KeySource(key_file, link_config::drone_test_key).path(),
                                link_config::epoch, channel_id, message_mode ? fragment_interval.count() : parity_delay, tags,
                                interfaces, radio, FRAME_TYPE_DATA, false, 0, 0, 5000);
        tx.select_output(0);

        // Give the receiver several chances to install this session before sending data.
        for (int i = 0; i < session_announcements; ++i)
        {
            tx.send_session_key();
            std::this_thread::sleep_for(session_interval);
        }
        BenchmarkResult result{};
        if (benchmark)
        {
            result = send_benchmark(tx, duration, rate_kbps);
        }
        else if (stream)
        {
            send_stream(tx, rate_kbps);
        }
        else
        {
            tx.send_packet(reinterpret_cast<const uint8_t *>(message), size, 0);

            // Pace the padding fragments. The transmitter paces parity using fec_delay.
            for (int i = 1; i < link_config::fec_k; ++i)
            {
                std::this_thread::sleep_for(fragment_interval);
                tx.send_packet(nullptr, 0, WFB_PACKET_FEC_ONLY);
            }
        }

        uint32_t injected_packets = 0;
        uint32_t dropped_packets = 0;
        uint32_t injected_bytes = 0;
        tx.dump_stats(get_time_ms(), injected_packets, dropped_packets, injected_bytes);
        if (benchmark)
        {
            std::printf("BENCHMARK\t%llu\t%zu\t%llu\t%u\n",
                        static_cast<unsigned long long>(result.packets), benchmark_payload_size,
                        static_cast<unsigned long long>(result.elapsed_us), dropped_packets);
        }
        else if (dropped_packets != 0)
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
