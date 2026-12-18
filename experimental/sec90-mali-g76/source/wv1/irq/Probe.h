/* SPDX-License-Identifier: GPL-2.0
 * N976N IRQ1 derivative of ilyatbn/exynos-woa MaliG76Probe,
 * based on gahingwoo's m1probe 16f7e7c6. See NOTICE and LICENSE.
 */
#pragma once
typedef unsigned int G76Word;
typedef unsigned long long G76Address;
typedef char G76WordIs32Bits[(sizeof(G76Word) == 4) ? 1 : -1];
typedef char G76AddressIs64Bits[(sizeof(G76Address) == 8) ? 1 : -1];

/* G76J presents control, MMU and JOB as separate pages. */
#define G76_JOB_BASE 0x18501000ull
#define G76_JOB_BYTES 0x1000u
enum G76Window { G76_PMU, G76_CMU, G76_GPU, G76_TOP, G76_MMU, G76_JOB, G76_WINDOWS };
#define G76_PAGE 0x1000u
#define G76_EMBEDDED_CONFIG 0x100u
#define G76_DOMAIN_CONFIG   0x380u
#define G76_PCLK_GATE       0x000u
#define G76_EMBEDDED_STATUS 0x104u
#define G76_DOMAIN_STATUS   0x384u
#define G76_GPU_GATE        0x004u
#define G76_GATE_ON         0x00200000u
#define G76_ID              0x72110000u
#define G76_SHADERS         0x00770077u
#define G76_RESET_IRQ       0x100u
#define G76_POWER_IRQ       0x600u
static const G76Address G76Pa[G76_WINDOWS] = {0x15862000ull,0x18402000ull,0x18500000ull,0x1a240000ull,0x18502000ull,G76_JOB_BASE};
static const G76Word G76Len[G76_WINDOWS] = {G76_PAGE,G76_PAGE,G76_PAGE,3*G76_PAGE,G76_PAGE,G76_JOB_BYTES};

#define G76_GSI 321u
#define G76_IRQS 3u
static const G76Word G76Gsi[G76_IRQS] = { G76_GSI,319u,320u };
typedef struct { G76Word RawGsi, Vector, Irql; } G76ExtraIrq;
typedef struct {
    void *ctx;
    G76Word (*read)(void *, unsigned, unsigned);
    int (*write)(void *, unsigned, G76Word);
    G76Address (*now)(void);
    void (*wait)(void);
} G76Io;
int G76Resource(unsigned index, G76Address raw, G76Address translated, G76Word rawBytes, G76Word bytes);
int G76Permitted(unsigned offset, G76Word value);
int G76Domain(const G76Io *io);
int G76Clock(const G76Io *io);
int G76Preflight(const G76Io *io);
int G76Acquire(const G76Io *io);
int G76Retire(const G76Io *io);
