#include <gst/app/gstappsink.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* video_tag.hpp emits one user_data_unregistered message per SEI NAL.
 * Its UUID and payload are printable ASCII, so no emulation-prevention
 * bytes occur inside the UUID or fields. */
static void print_telemetry(const guint8 *data, gsize size)
{
    while (size > 0 && *data == 0) {
        ++data;
        --size;
    }
    if (size < 4 || data[0] != 1 || (data[1] & 0x1f) != 6 || data[2] != 5)
        return;
    data += 3;
    size -= 3;

    gsize length = 0;
    guint byte;
    do {
        if (!size) return;
        byte = *data++;
        --size;
        if (length > 4096 - byte) return;
        length += byte;
    } while (byte == 255);
    if (length > size || length < 17 || memcmp(data, "WFB-OSD-2026-V0", 15) ||
        data[15] < '1' || data[15] > '3' || data[16] != '|')
        return;
    for (gsize i = 17; i < length; ++i)
        if (!g_ascii_isprint(data[i])) return;

    gchar *payload = g_strndup((const gchar *)data, length);
    gchar **fields = g_strsplit(payload, "|", -1);
    const guint version = data[15] - '0';
    const guint count = version == 1 ? 5 : version == 2 ? 10 : 17;
    static const char *keys[] = {
        "version", "board_stamp_us", "cpu_mC", "fps_x100", "video_kbps",
        "capture_format", "encoder", "rate_control", "frame_dequeue_us",
        "frame_encode_us", "avg_dequeue_us", "avg_before_encode_us",
        "avg_encode_us", "avg_tx_queue_us", "avg_packetize_us",
        "avg_udp_send_us", "avg_capture_to_rtp_us"
    };
    if (g_strv_length(fields) == count + 1 && !*fields[count]) {
        for (guint i = 0; i < count; ++i)
            printf("%s%s=%s", i ? "\t" : "", keys[i], fields[i]);
        putchar('\n');
    }
    g_strfreev(fields);
    g_free(payload);
}

static GstFlowReturn on_sample(GstAppSink *sink, gpointer unused)
{
    (void)unused;
    GstSample *sample = gst_app_sink_pull_sample(sink);
    if (!sample) return GST_FLOW_EOS;
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        print_telemetry(map.data, map.size);
        gst_buffer_unmap(buffer, &map);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

int main(int argc, char **argv)
{
    gst_init(&argc, &argv);
    char *end = NULL;
    errno = 0;
    long port = argc > 1 ? strtol(argv[1], &end, 10) : 5600;
    gboolean view = argc == 3 && !strcmp(argv[2], "--view");
    if (errno || (end && *end) || port < 1 || port > 65535 ||
        (argc > 2 && !view)) {
        fprintf(stderr, "Usage: %s [PORT [--view]]\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *branches = view ?
        "tee name=t t. ! queue ! appsink name=sei "
        "t. ! queue ! h264parse ! avdec_h264 ! videoconvert ! autovideosink sync=false" :
        "appsink name=sei";
    gchar *description = g_strdup_printf(
        "udpsrc port=%ld reuse=false caps=\"application/x-rtp,media=video,"
        "encoding-name=H264,clock-rate=90000,payload=96\" ! "
        "rtpjitterbuffer latency=50 ! rtph264depay ! "
        "video/x-h264,stream-format=byte-stream,alignment=nal ! %s", port, branches);
    GError *error = NULL;
    GstElement *pipeline = gst_parse_launch(description, &error);
    g_free(description);
    if (error) {
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
        if (pipeline) gst_object_unref(pipeline);
        return 1;
    }
    GstElement *sink = gst_bin_get_by_name(GST_BIN(pipeline), "sei");
    g_object_set(sink, "emit-signals", TRUE, "sync", FALSE, "async", FALSE, NULL);
    g_signal_connect(sink, "new-sample", G_CALLBACK(on_sample), NULL);
    gst_object_unref(sink);

    GstBus *bus = gst_element_get_bus(pipeline);
    int status = 0;
    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE)
        status = 1;
    GstMessage *msg = gst_bus_timed_pop_filtered(bus, status ? 0 : GST_CLOCK_TIME_NONE,
                                                 GST_MESSAGE_ERROR | GST_MESSAGE_EOS);
    if (msg && GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
        gst_message_parse_error(msg, &error, NULL);
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
        status = 1;
    }
    if (msg) gst_message_unref(msg);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(bus);
    gst_object_unref(pipeline);
    return status;
}
