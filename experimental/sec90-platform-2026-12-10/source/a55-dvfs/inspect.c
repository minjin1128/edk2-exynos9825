/* SPDX-License-Identifier: MIT
 * Host-side SEC90 reader for the two explicit input formats. No ADB/KD,
 * hardware addresses or ring data are accessed through this entry point. */
#include "Dvfs.h"
#include <libfdt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool prop_is(const void *dt, int node, const char *key, const char *value)
{
    int len;
    const char *s = fdt_getprop(dt, node, key, &len);
    return s && len == (int)strlen(value) + 1 && !memcmp(s, value, (size_t)len);
}

static bool cells_are(const void *dt, int node, const char *key, const uint32_t *values, int n)
{
    int len;
    const fdt32_t *p = fdt_getprop(dt, node, key, &len);
    if (!p || len != n * (int)sizeof(*p)) return false;
    for (int i = 0; i < n; ++i)
        if (fdt32_to_cpu(p[i]) != values[i]) return false;
    return true;
}

static bool enabled(const void *dt, int node)
{
    int len;
    return node >= 0 && (!fdt_getprop(dt, node, "status", &len) ||
        prop_is(dt, node, "status", "okay") || prop_is(dt, node, "status", "ok"));
}

static int root_device(const void *dt, const char *compatible)
{
    int n = fdt_node_offset_by_compatible(dt, -1, compatible);
    if (!enabled(dt, n) || fdt_parent_offset(dt, n) != 0 ||
        fdt_node_offset_by_compatible(dt, n, compatible) != -FDT_ERR_NOTFOUND) return -1;
    return n;
}

static bool check_board(const void *dt, size_t bytes)
{
    if (fdt_check_full(dt, bytes) != 0 ||
        fdt_node_check_compatible(dt, 0, "samsung,armv8") != 0 ||
        (fdt_node_check_compatible(dt, 0, "samsung,exynos9825") != 0 &&
         fdt_node_check_compatible(dt, 0, "samsung,exynos9820") != 0) ||
        !cells_are(dt, 0, "#address-cells", (uint32_t[]){2}, 1) ||
        !cells_are(dt, 0, "#size-cells", (uint32_t[]){1}, 1)) return false;
    int clock = root_device(dt, "samsung,exynos9820-clock");
    int notify = root_device(dt, "samsung,exynos-acpm-dvfs");
    int ipc = root_device(dt, "samsung,exynos-acpm-ipc");
    int cpu = fdt_path_offset(dt, "/cpufreq/domain@0");
    return clock >= 0 && notify >= 0 && ipc >= 0 && enabled(dt, cpu) &&
        enabled(dt, fdt_parent_offset(dt, cpu)) && prop_is(dt, cpu, "device_type", "cpufreq-domain") &&
        prop_is(dt, cpu, "sibling-cpus", "0-3") &&
        cells_are(dt, cpu, "cal-id", (uint32_t[]){0x0b040002}, 1) &&
        cells_are(dt, cpu, "max-freq", (uint32_t[]){1950000}, 1) &&
        cells_are(dt, clock, "reg", (uint32_t[]){0,0x1a240000,0x8000}, 3) &&
        cells_are(dt, clock, "acpm-ipc-channel", (uint32_t[]){DvfsRateChannel}, 1) &&
        cells_are(dt, notify, "acpm-ipc-channel", (uint32_t[]){DvfsMifNotifyChannel}, 1) &&
        cells_are(dt, ipc, "initdata-base", (uint32_t[]){DvfsFramework}, 1) &&
        cells_are(dt, ipc, "reg", (uint32_t[]){0,0x15900000,0x1000,0,0x02039000,DvfsSramBytes}, 6);
}

typedef struct { const unsigned char *data; size_t size; } Bytes;

static bool word_at(void *ctx, uint32_t offset, uint32_t *word)
{
    const Bytes *b = ctx;
    if ((offset & 3u) || b->size < 4 || offset > b->size - 4) return false;
    const unsigned char *p = b->data + offset;
    *word = p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return true;
}

static unsigned char *load_file(const char *path, size_t cap, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    long end = -1;
    if (fseek(f, 0, SEEK_END) == 0) end = ftell(f);
    unsigned char *data = NULL;
    if (end > 0 && (unsigned long)end <= cap && fseek(f, 0, SEEK_SET) == 0) {
        data = malloc((size_t)end);
        if (data && fread(data, 1, (size_t)end, f) != (size_t)end) { free(data); data = NULL; }
    }
    fclose(f);
    if (data) *len = (size_t)end;
    return data;
}

int main(int argc, char **argv)
{
    if (argc != 4 || (strcmp(argv[2], "--sram") && strcmp(argv[2], "--hxj2-sboot"))) {
        fprintf(stderr, "usage: %s board.dtb {--sram sram.bin | --hxj2-sboot sboot.bin}\n", argv[0]);
        return 2;
    }
    size_t dt_size = 0;
    unsigned char *dt = load_file(argv[1], 2u << 20, &dt_size);
    bool admitted = dt && check_board(dt, dt_size);
    free(dt);
    if (!admitted) { fprintf(stderr, "Unrecognized board or ACPM/CPU binding\n"); return 1; }
    bool template = !strcmp(argv[2], "--hxj2-sboot");
    size_t size = 0;
    unsigned char *file = load_file(argv[3], template ? (4u << 20) : DvfsSramBytes, &size);
    if (!file) { fprintf(stderr, "Cannot read the bounded input file\n"); return 1; }
    DvfsTopology topology;
    DvfsStatus status = DvfsBadLayout;
    Bytes view = {file, size};
    if (template && size == (4u << 20)) {
        /* Offset in the specific HXJ2 stock file, never an SRAM offset.
         * Corroborate with the historical channel 3 mailbox BUFFER anchors. */
        view.data += 0x2cb0c;
        view.size = 11 * DvfsDescriptorBytes;
        uint32_t tx, rx, type;
        uint32_t ch3 = 3 * DvfsDescriptorBytes;
        if (word_at(&view, ch3 + 24, &tx) && tx == 0xa5900080 &&
            word_at(&view, ch3 + 48, &rx) && rx == 0xa5900088 &&
            word_at(&view, ch3 + 12, &type) && type == 2)
            status = DvfsDescribeApTable(word_at, &view, 0, 11, &topology);
    } else if (!template && size == DvfsSramBytes) {
        status = DvfsObserveSram(word_at, &view, &topology);
    }
    free(file);
    if (status != DvfsOk) { fprintf(stderr, "ACPM topology rejected (%d)\n", (int)status); return 1; }
    printf("{\"source\":\"%s\",\"ap_channels\":%u,\"rate_channel\":0,"
           "\"rate_slots\":%u,\"rate_element_bytes\":%u,\"mif_notify_channel\":5,"
           "\"notify_slots\":%u,\"notify_element_bytes\":%u,\"transactions_sent\":0}\n",
           template ? "stock_static_template" : "offline_sram_snapshot",
           topology.ap_count, topology.rate.slots, topology.rate.element_bytes,
           topology.mif_notify.slots, topology.mif_notify.element_bytes);
    return 0;
}
