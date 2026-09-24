// Description: CPU memory test for the DDR3 channel (Arty A7-35T).
//              Runs from BRAM and exercises DDR3 through the system cache:
//              1. address lines: one word per address bit over the whole
//                 device, all written before any is read back, so a dead or
//                 shorted line shows up as one location overwriting another
//              2. data lines: walking 1 / walking 0 on all 32 bits
//              3. byte and halfword writes merged into words (narrow
//                 transfers into the 128-bit controller port)
//              4. a region much larger than the cache, written with an
//                 address pattern and then its inverse, so lines are evicted
//                 and written back and the read-back really comes from DRAM
//              Ends at _exit_wfi_ok on success, _exit_wfi_error otherwise.

#include "simplyv.h"
#include <stdint.h>

// DDR3 channel range from the config flow (simplyv_conf.h)
#define DDR_BASE        ((uint32_t)_peripheral_DDR3CH_0_start)
#define DDR_SIZE        ((uint32_t)(_peripheral_DDR3CH_0_end - _peripheral_DDR3CH_0_start))
#define REGION_SIZE     0x00400000u     // 4 MiB = 128 x the 32 KiB cache
#define DATA_OFFSET     0x00000300u     // no power-of-two offset in 0x300-0x3ff

static inline uint32_t rdcycle(void)
{
    uint32_t c;
    asm volatile ("csrr %0, mcycle" : "=r"(c));
    return c;
}

static uint32_t check(volatile uint32_t *p, uint32_t want, uint32_t errors)
{
    uint32_t got = *p;
    if (got != want) {
        if (errors < 16)
            printf("  FAIL 0x%08x: got 0x%08x, expected 0x%08x\n\r", (uint32_t)p, got, want);
        errors++;
    }
    return errors;
}

static uint32_t test_address_lines(void)
{
    uint32_t errors = 0;
    uint32_t off;

    *(volatile uint32_t *)(DDR_BASE) = 0xa5a5a5a5u;
    for (off = 4; off < DDR_SIZE; off <<= 1)
        *(volatile uint32_t *)(DDR_BASE + off) = off ^ 0xa5a5a5a5u;
    *(volatile uint32_t *)(DDR_BASE + DDR_SIZE - 4) = (DDR_SIZE - 4) ^ 0xa5a5a5a5u;

    errors = check((volatile uint32_t *)(DDR_BASE), 0xa5a5a5a5u, errors);
    for (off = 4; off < DDR_SIZE; off <<= 1)
        errors = check((volatile uint32_t *)(DDR_BASE + off), off ^ 0xa5a5a5a5u, errors);
    errors = check((volatile uint32_t *)(DDR_BASE + DDR_SIZE - 4), (DDR_SIZE - 4) ^ 0xa5a5a5a5u, errors);
    return errors;
}

static uint32_t test_data_lines(void)
{
    volatile uint32_t *ones  = (volatile uint32_t *)(DDR_BASE + DATA_OFFSET);
    volatile uint32_t *zeros = ones + 32;
    uint32_t errors = 0;
    uint32_t i;

    for (i = 0; i < 32; i++) {
        ones[i]  =  (1u << i);
        zeros[i] = ~(1u << i);
    }
    for (i = 0; i < 32; i++) {
        errors = check(&ones[i],   (1u << i), errors);
        errors = check(&zeros[i], ~(1u << i), errors);
    }
    return errors;
}

static uint32_t test_narrow_writes(void)
{
    volatile uint32_t *w = (volatile uint32_t *)(DDR_BASE + 0x1000);
    volatile uint8_t  *b = (volatile uint8_t  *)w;
    volatile uint16_t *h = (volatile uint16_t *)w;
    uint32_t errors = 0;

    w[0] = 0x11223344u;
    w[1] = 0x55667788u;
    b[1] = 0xab;            // w[0] -> 0x1122ab44
    b[7] = 0xcd;            // w[1] -> 0xcd667788
    h[1] = 0xbeef;          // w[0] -> 0xbeefab44
    h[2] = 0x1234;          // w[1] -> 0xcd661234
    errors = check(&w[0], 0xbeefab44u, errors);
    errors = check(&w[1], 0xcd661234u, errors);
    if (b[3] != 0xbe || h[3] != 0xcd66) {
        printf("  FAIL narrow reads: b[3]=0x%02x h[3]=0x%04x\n\r", b[3], h[3]);
        errors++;
    }
    return errors;
}

static uint32_t test_region(uint32_t invert)
{
    volatile uint32_t *p = (volatile uint32_t *)DDR_BASE;
    uint32_t n = REGION_SIZE / 4;
    uint32_t errors = 0;
    uint32_t i, t0, t1, t2;

    t0 = rdcycle();
    for (i = 0; i < n; i++)
        p[i] = ((uint32_t)&p[i]) ^ invert;
    t1 = rdcycle();
    for (i = 0; i < n; i++)
        errors = check(&p[i], ((uint32_t)&p[i]) ^ invert, errors);
    t2 = rdcycle();

    printf("  %u words: write %u cycles, read+check %u cycles\n\r", n, t1 - t0, t2 - t1);
    return errors;
}

int main()
{
    uint32_t errors = 0;
    uint32_t e;

    simplyv_init();
    // CV32E40P resets with the counters inhibited; start mcycle
    asm volatile ("csrw mcountinhibit, zero");
    printf("DDR3 memtest: base 0x%08x, size 0x%08x\n\r", DDR_BASE, DDR_SIZE);

    e = test_address_lines();
    printf("address lines: %u errors\n\r", e);
    errors += e;

    e = test_data_lines();
    printf("data lines:    %u errors\n\r", e);
    errors += e;

    e = test_narrow_writes();
    printf("narrow writes: %u errors\n\r", e);
    errors += e;

    printf("region 0x%08x bytes, address pattern:\n\r", REGION_SIZE);
    e = test_region(0);
    printf("  %u errors\n\r", e);
    errors += e;

    printf("region 0x%08x bytes, inverted pattern:\n\r", REGION_SIZE);
    e = test_region(0xffffffffu);
    printf("  %u errors\n\r", e);
    errors += e;

    printf("DDR3 memtest %s (%u errors)\n\r", errors ? "FAIL" : "PASS", errors);
    return errors ? SIMPLYV_ERROR : SIMPLYV_OK;
}
