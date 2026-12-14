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
/* dram/fb write fifo (32X manual 4.1): 3 clocks with room, 5 when full; bill
 * the middle of the range. */
#define P32X_DRAM_WR_CLOCKS   (P32X_BUS_MIN + 2)   /* dram/fb write, fifo 3..5 */
#define P32X_DRAM_WR32_CLOCKS (P32X_BUS_MIN + 5)
#define P32X_SDRAM_RD_CLOCKS  12                   /* 8 word burst, any size */
#define P32X_SDRAM_WR_CLOCKS  1                    /* per 16 bit word, buffered */
#define P32X_ROM_CLOCKS       8                    /* cart, 6 wait min */
#define P32X_ROM32_CLOCKS     15                   /* two 16 bit cycles */

/* internal peripheral I/O, Technical Bulletin #32 */
#define P32X_PERI_SCI_CLOCKS  11                   /* SCI, FRT, WDT */
#define P32X_PERI_INTC_CLOCKS 4                    /* INTC, MDC */
#define P32X_PERI_DMAC_CLOCKS 3                    /* DMAC, DIVU, UBC, BSC */

/* SH7604 write buffer (manual 7.11.2): one entry, so buffered stores cost one
 * clock per 16 bit word, also when a stream drains it. DRAM/fb writes keep
 * their cost, the fifo already hides them (4.1). */

/* Costs are the minimum waits from 32X manual 4.4 and Technical Bulletin #32
 * plus the 2 clock bus cycle. Max waits are bus contention and not modelled.
 * SDRAM bursts bill 12 clocks (new row; jgenesis measures 10-11 with the row
 * open), and a longword SDRAM write bills two 16 bit words. Pipeline effects
 * (the sega-16 loop and zenodo load/use measurements below) are not modelled,
 * so uncached accesses measure close and cached rows depend on the miss rate. */

/* vdp reg/pal cost on top of the cs0 base burn */
#define P32X_VDP_EXTRA_BURN \
  (P32X_BUS_BURN(P32X_VDP_CLOCKS) - P32X_BUS_BURN(P32X_CS0_CLOCKS))

/* SH7604 cache: 4 kbyte, 64 sets of 16 bytes, 4-way, write-through (manual
 * 8.1); CCR.TW (0xfffffe92 bit 3) makes it 2 kbyte, 2-way (manual 8.2).
 * Cached areas alias at +0x20000000, data array at 0xc0000000, purge at
 * 0x40000000 + addr.
 *
 * A map entry holds one cost, so cached reads bill mean miss rate * fill
 * (SDRAM fills in 12 clocks, DRAM/cart in four transfers). Rates are the
 * 60-title 1800-frame cached-window data-read rates (master+slave,
 * read-weighted, cache-through/fetch excluded): 4k 1.386% cart, 9.074% DRAM,
 * 1.214% SDRAM; 2k 2.140%, 9.310%, 1.688%. One mean does not model strided
 * rows like 32xspd's, which need per-line tags.
 *
 * The mean is not a latency: a DRAM miss stalls 52 clocks and bills 5.
 *
 * Sources:
 *  SH7604 manual 5.2, 8.1-8.2, 8.4, 8.5.4
 *   https://segaretro.org/images/2/2c/SH7604_Hardware_Manual.pdf
 *  32X manual 4.4, SDRAM chapter: one 16-byte burst per access, fill too
 *   https://consolemods.org/wiki/images/e/e9/32X_Hardware_Manual_1994_Sega_text.pdf
 *  32XDK wiki, SH2 on the 32X: SDRAM bursts, 12 clocks per 8 words
 *   https://github.com/viciious/32XDK/wiki/SH2-on-the-32X
 *  jgenesis, [32X] memory benchmark: 10/11/12 clocks per open-row/post
 *  refresh/new-row read, 1/3 per write, cart 8, no 16/32 bit difference
 *   https://github.com/jsgroth/jgenesis/issues/493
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

/* miss rate in percent * 100 for data reads, per area; CCR.TW selects the
 * geometry (see Pico32xSetCCR()). 60-title logs, 2-decimal percentages,
 * so counts and rates are approximate. */
#define P32X_CACHE_MISS_BP_4K_ROM   139   /* cart, 1.386%, 1 clock */
#define P32X_CACHE_MISS_BP_4K_DRAM  907   /* dram, 9.074%, 5 clocks */
#define P32X_CACHE_MISS_BP_4K_SDRAM 121   /* sdram, 1.214%, rounds to a hit */
#define P32X_CACHE_MISS_BP_2K_ROM   214   /* cart, 2.140%, 1 clock */
#define P32X_CACHE_MISS_BP_2K_DRAM  931   /* dram, 9.310%, 5 clocks */
#define P32X_CACHE_MISS_BP_2K_SDRAM 169   /* sdram, 1.688%, rounds to a hit */

#define P32X_CACHE_BP(tw, area) \
  ((tw) ? P32X_CACHE_MISS_BP_2K_##area : P32X_CACHE_MISS_BP_4K_##area)

/* mean burn of a cached read, rounded: flooring would make a cached SDRAM read
 * free (0.95 clocks) */
#define P32X_CACHE_RD(bp, fill) (((fill) * (bp) + 5000) / 10000)

#define P32X_DRAM_RD_CACHE_ON(bp)  P32X_CACHE_RD((bp), P32X_DRAM_FILL_BURN)
#define P32X_SDRAM_RD_CACHE_ON(bp) P32X_CACHE_RD((bp), P32X_SDRAM_FILL_BURN)
#define P32X_ROM_RD_CACHE_ON(bp)   P32X_CACHE_RD((bp), P32X_ROM_FILL_BURN)

/* the wait must fit the map's shifted field, check the 2-way rate */
#if P32X_DRAM_RD_CACHE_ON(P32X_CACHE_MISS_BP_2K_DRAM) > 0xfff || \
    P32X_SDRAM_RD_CACHE_ON(P32X_CACHE_MISS_BP_2K_SDRAM) > 0xfff || \
    P32X_ROM_RD_CACHE_ON(P32X_CACHE_MISS_BP_2K_ROM) > 0xfff
#error "cache-on wait does not fit the sh2_memmap wait word"
#endif

/* Static reads bake the cached wait for the CCR mode at translation, so a CCR
 * write does not drop the tcache. Define 0 to read the map wait instead. */
#ifndef P32X_DRC_ASSUME_CACHE_ON
#define P32X_DRC_ASSUME_CACHE_ON 1
#endif

#endif /* P32X_BUS_H */
