// Description: Memory access latency microbenchmark for BRAM and DDR3.
//              Times unrolled runs of single loads or stores (the CV32E40P
//              blocks on each load, so there is no overlap between accesses)
//              and reports cycles per access for:
//
//                BRAM load / store                          (baseline)
//                DDR load, line resident          (cache hit, if cached)
//                DDR load, line absent, clean victim         (clean miss)
//                DDR load, line absent, dirty victim   (miss + write-back)
//                DDR store, line resident                    (store hit)
//                DDR store, line absent                     (store miss)
//                DDR load of lines just written by store misses
//                           (hit if store misses allocate, miss if not)
//                DDR sequential loads, stride 4 B     (streaming, 1 miss per line)
//
//              "Resident" and "absent" only mean something with the System
//              Cache (32 KiB, 2-way, 32 B lines) enabled; without it, or with
//              it bypassed, every DDR row measures the uncached path. Regions
//              are 1 MiB (32x the cache) so that sweeping one evicts the
//              cache completely. Cycle counts include the loop overhead, which
//              is the same in every row, so the BRAM row is the reference.

#include "simplyv.h"
#include <stdint.h>

#define DDR_BASE     ((uint32_t)_peripheral_DDR3CH_0_start)
#define REGION       (1u << 20)                 // 1 MiB
#define LINE         32u                        // cache line, bytes
#define REGION_X     (DDR_BASE + 0x00800000u)   // clear of anything linked into DDR
#define REGION_Y     (DDR_BASE + 0x00a00000u)
#define REGION_Z     (DDR_BASE + 0x00c00000u)
#define REGION_H     (DDR_BASE + 0x00e00000u)   // small, for hits
#define HIT_BYTES    4096u
#define BRAM_WORDS   1024u

static volatile uint32_t bram_buf[BRAM_WORDS];
static volatile uint32_t sink;

static inline uint32_t rdcycle(void)
{
    uint32_t c;
    __asm__ volatile ("csrr %0, mcycle" : "=r"(c) :: "memory");
    return c;
}

// n accesses (multiple of 8), stride in bytes; returns cycles
static uint32_t __attribute__((noinline)) time_loads(uint32_t base, uint32_t n, uint32_t stride)
{
    uint32_t acc = 0;
    uint32_t t0 = rdcycle();
    for (uint32_t a = base, end = base + n * stride; a != end; a += 8 * stride) {
        acc += *(volatile uint32_t *)(a);
        acc += *(volatile uint32_t *)(a + 1 * stride);
        acc += *(volatile uint32_t *)(a + 2 * stride);
        acc += *(volatile uint32_t *)(a + 3 * stride);
        acc += *(volatile uint32_t *)(a + 4 * stride);
        acc += *(volatile uint32_t *)(a + 5 * stride);
        acc += *(volatile uint32_t *)(a + 6 * stride);
        acc += *(volatile uint32_t *)(a + 7 * stride);
    }
    uint32_t t1 = rdcycle();
    sink = acc;
    return t1 - t0;
}

static uint32_t __attribute__((noinline)) time_stores(uint32_t base, uint32_t n, uint32_t stride)
{
    uint32_t t0 = rdcycle();
    for (uint32_t a = base, end = base + n * stride; a != end; a += 8 * stride) {
        *(volatile uint32_t *)(a)              = a;
        *(volatile uint32_t *)(a + 1 * stride) = a;
        *(volatile uint32_t *)(a + 2 * stride) = a;
        *(volatile uint32_t *)(a + 3 * stride) = a;
        *(volatile uint32_t *)(a + 4 * stride) = a;
        *(volatile uint32_t *)(a + 5 * stride) = a;
        *(volatile uint32_t *)(a + 6 * stride) = a;
        *(volatile uint32_t *)(a + 7 * stride) = a;
    }
    return rdcycle() - t0;
}

// Leave the cache full of clean lines that belong to none of the timed regions
static void fill_clean(uint32_t region)
{
    time_loads(region, REGION / LINE, LINE);
}

static void report(const char *name, uint32_t cycles, uint32_t n)
{
    uint32_t x10 = (cycles * 10u + n / 2u) / n;   // cycles < 400 M here
    printf("%-44s %5u.%u cycles/access  (%u accesses)\n\r", name, x10 / 10u, x10 % 10u, n);
}

int main(void)
{
    simplyv_init();
    // CV32E40P resets with the counters inhibited; start mcycle
    __asm__ volatile ("csrw mcountinhibit, zero");

    printf("\n\r=== memory latency, cycles per access at %u MHz ===\n\r", (unsigned) MBUS_FREQ_MHz);

    // BRAM baseline (second pass, so nothing is first-touch)
    uint32_t bram = (uint32_t)bram_buf;
    time_stores(bram, BRAM_WORDS, 4);
    report("BRAM load",  time_loads(bram, BRAM_WORDS, 4), BRAM_WORDS);
    report("BRAM store", time_stores(bram, BRAM_WORDS, 4), BRAM_WORDS);

    // Load hit: small region touched once, then timed
    time_loads(REGION_H, HIT_BYTES / 4, 4);
    report("DDR load, line resident (hit)", time_loads(REGION_H, HIT_BYTES / 4, 4), HIT_BYTES / 4);

    // Clean miss: cache full of clean Y lines, then one load per line of X
    fill_clean(REGION_Y);
    report("DDR load, line absent, clean victim", time_loads(REGION_X, REGION / LINE, LINE), REGION / LINE);

    // Dirty miss: make Y resident with loads, dirty it with store hits, then
    // one load per line of the first 32 KiB of Z (covers every set in both
    // ways), so that each of these misses evicts a dirty Y line
    fill_clean(REGION_Y);
    time_stores(REGION_Y + REGION - 32768u, 32768u / LINE, LINE);   // last 32 KiB of Y = what is resident
    report("DDR load, line absent, dirty victim", time_loads(REGION_Z, 32768u / LINE, LINE), 32768u / LINE);

    // Store hit: small region written once, then timed
    time_stores(REGION_H, HIT_BYTES / 4, 4);
    report("DDR store, line resident (hit)", time_stores(REGION_H, HIT_BYTES / 4, 4), HIT_BYTES / 4);

    // Store miss: cache full of clean Y lines, then one store per line of the
    // last 16 KiB of X (fits the cache), then read those lines back
    fill_clean(REGION_Y);
    report("DDR store, line absent, clean victim", time_stores(REGION_X + REGION - 16384u, 16384u / LINE, LINE), 16384u / LINE);
    report("DDR load of lines just store-missed", time_loads(REGION_X + REGION - 16384u, 16384u / LINE, LINE), 16384u / LINE);

    // Streaming: sequential words over 1 MiB, from a cache of clean Y lines
    fill_clean(REGION_Y);
    report("DDR sequential load, stride 4 B", time_loads(REGION_Z, REGION / 4, 4), REGION / 4);

    printf("RESULT: DONE\n\r");
    return SIMPLYV_OK;
}
