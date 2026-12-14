/*
 * SH2 bus timing, in SH2 clocks. An access costs P32X_BUS_MIN plus its waits
 * (32X manual 4.4); the CPU core billed the address phase, so the maps hold
 * total - P32X_INS_CYCLE.
 */
#ifndef P32X_BUS_H
#define P32X_BUS_H

#define P32X_BUS_MIN    2              /* clocks for an access with no waits */
#define P32X_INS_CYCLE  1              /* already billed by the CPU core */
#define P32X_BUS_BURN(clocks) ((clocks) - P32X_INS_CYCLE)

/* total clocks of one access */
#define P32X_CS0_CLOCKS       (P32X_BUS_MIN + 1)   /* sys regs, 1 wait */
#define P32X_VDP_CLOCKS       (P32X_BUS_MIN + 5)   /* vdp reg/pal, 5 wait */
#define P32X_DRAM_RD_CLOCKS   (P32X_BUS_MIN + 5)   /* dram/fb read, 5 wait */
#define P32X_DRAM_RD32_CLOCKS (2 * (P32X_BUS_MIN + 5) - 1) /* one address phase */
/* The frame buffer and the overwrite image have a 4 word write fifo: 3 clocks
 * while it has room, 5 when full, and an idle cycle in between shortens the
 * next write by that much, never below 3 (32X manual 4.1). The costs below
 * take the middle of the range. */
#define P32X_DRAM_WR_CLOCKS   (P32X_BUS_MIN + 2)   /* dram/fb write, fifo 3..5 */
#define P32X_DRAM_WR32_CLOCKS (P32X_BUS_MIN + 5)
#define P32X_SDRAM_RD_CLOCKS  12                   /* 8 word burst, any size */
#define P32X_SDRAM_WR_CLOCKS  2                    /* per 16 bit word */
#define P32X_ROM_CLOCKS       8                    /* cart, 6 wait min */
#define P32X_ROM32_CLOCKS     15                   /* two 16 bit cycles */

/* internal peripheral I/O, Technical Bulletin #32 */
#define P32X_PERI_SCI_CLOCKS  11                   /* SCI, FRT, WDT */
#define P32X_PERI_INTC_CLOCKS 4                    /* INTC, MDC */
#define P32X_PERI_DMAC_CLOCKS 3                    /* DMAC, DIVU, UBC, BSC */

/* The SH7604 write buffer is not modelled (SH7604 manual 7.11.2): a lone store
 * is overcharged by at most its own burn, a store stream by nothing. Only the
 * external areas are buffered. */

/* vdp reg/pal cost on top of the cs0 base burn */
#define P32X_VDP_EXTRA_BURN \
  (P32X_BUS_BURN(P32X_VDP_CLOCKS) - P32X_BUS_BURN(P32X_CS0_CLOCKS))

/* ------------------------------------------------------------------------
 * SH7604 cache
 *
 * 4 kbytes, 64 sets of 16 bytes, 4-way, write-through (manual 8.1). Cached
 * areas alias at +0x20000000, the data array at 0xc0000000, 0x40000000+addr
 * purges. A hit costs the cycle the core already billed, a miss fills the line.
 *
 * CCR 0xfffffe92 (manual 8.2): bit 3 TW makes ways 0/1 a 2 kbyte 2-way cache,
 * bit 0 CE enables the cache. Lines stay 16 bytes either way, so the two only
 * change the miss rate. A map entry cannot hold a hit and a miss, so the maps
 * bill the mean: miss rate * fill, where the fill is what the bus above
 * charges - SDRAM bursts the line in 12 clocks, DRAM and the cart move one
 * longword per transfer, so four of them. Rates for general-purpose code,
 * 8.68% for 4k/4-way and 12.23% for 2k/2-way (Hill and Smith 1989, table III);
 * an inner loop reuses its lines more often, a framebuffer stream almost never.
 *
 * The mean is not a latency: a DRAM miss really stalls 56 clocks and this
 * bills 5, so aggregate timing comes out right and stalls do not.
 *
 * Sources:
 *  SH7604 manual 5.2, 8.1-8.2, 8.4, 8.5.4
 *   https://segaretro.org/images/2/2c/SH7604_Hardware_Manual.pdf
 *  32X manual 4.4, SDRAM chapter: one 16-byte burst per access, fill too
 *   https://consolemods.org/wiki/images/e/e9/32X_Hardware_Manual_1994_Sega_text.pdf
 *  32XDK wiki, SH2 on the 32X: SDRAM bursts, 12 clocks per 8 words
 *   https://github.com/viciious/32XDK/wiki/SH2-on-the-32X
 *  sega-16, busting 32x performance myths: 11 clocks per all-cached loop
 *   https://web.archive.org/web/20220714133147/https://www.sega-16.com/
 *   forum/showthread.php?34312-busting-32x-performance-myths
 *  Chilly Willy, 32X Super Scalar Project: SDRAM bursts 8 words in 12,
 *  nothing else bursts, so other fills load the cache slower
 *   https://gendev.spritesmind.net/forum/viewtopic.php?start=15&t=3289
 *  Sonic Retro, 32X framebuffer questions: cache-through is +0x20000000
 *  and cached writes to it flood the cache
 *   https://forums.sonicretro.org/threads/32x-framebuffer-questions.19935
 *  Hill and Smith, Associativity in CPU Caches, IEEE TC 38(12) 1989, table III
 *   https://minds.wisconsin.edu/bitstream/handle/1793/9678/file_1.pdf
 *  measured 1.49-1.50 clocks per cached load, 25MHz SH7604-class part
 *   https://doi.org/10.5281/zenodo.23477987
 * ------------------------------------------------------------------------ */

#define P32X_CACHE_LINE_BYTES 16
#define P32X_CACHE_SETS       64

/* burn of one line fill, the access that missed is already billed */
#define P32X_DRAM_FILL_BURN \
  ((P32X_CACHE_LINE_BYTES / 4) * P32X_DRAM_RD32_CLOCKS - P32X_INS_CYCLE)
#define P32X_SDRAM_FILL_BURN \
  (P32X_SDRAM_RD_CLOCKS - P32X_INS_CYCLE)
#define P32X_ROM_FILL_BURN \
  ((P32X_CACHE_LINE_BYTES / 4) * P32X_ROM32_CLOCKS - P32X_INS_CYCLE)

/* miss rate in percent * 100, CCR.TW picks one, see Pico32xSetCCR() */
#define P32X_CACHE_MISS_BP_4K 868   /* 8.68%, 4 kbyte, 4-way */
#define P32X_CACHE_MISS_BP_2K 1223  /* 12.23%, 2 kbyte, 2-way */

/* mean burn of a cached read, rounded: flooring would make a cached SDRAM read
 * free (0.95 clocks) */
#define P32X_CACHE_RD(bp, fill) (((fill) * (bp) + 5000) / 10000)

#define P32X_DRAM_RD_CACHE_ON(bp)  P32X_CACHE_RD((bp), P32X_DRAM_FILL_BURN)
#define P32X_SDRAM_RD_CACHE_ON(bp) P32X_CACHE_RD((bp), P32X_SDRAM_FILL_BURN)
#define P32X_ROM_RD_CACHE_ON(bp)   P32X_CACHE_RD((bp), P32X_ROM_FILL_BURN)

/* the wait must fit the map's shifted field, check the 2-way rate */
#if P32X_DRAM_RD_CACHE_ON(P32X_CACHE_MISS_BP_2K) > 0xfff || \
    P32X_SDRAM_RD_CACHE_ON(P32X_CACHE_MISS_BP_2K) > 0xfff || \
    P32X_ROM_RD_CACHE_ON(P32X_CACHE_MISS_BP_2K) > 0xfff
#error "cache-on wait does not fit the sh2_memmap wait word"
#endif

/* A static read bakes the cached wait of the mode CCR selects when its block is
 * translated, so a CCR write does not drop the tcache. Define to 0 to take the
 * wait from the map instead, which Pico32xSetCCR() keeps current. */
#ifndef P32X_DRC_ASSUME_CACHE_ON
#define P32X_DRC_ASSUME_CACHE_ON 1
#endif

#endif /* P32X_BUS_H */
