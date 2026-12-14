/*
 * 32X boot ROM work the HLE does itself, in SH2 clocks; bus.h holds the cost of
 * the single accesses these loops are made of.
 */
#ifndef P32X_32X_H
#define P32X_32X_H

#include "bus.h"

/* initial data load, 0x298: per longword, six instructions (the taken bf makes
 * 8 cycles), a long cart read through the cache-through alias and a cached
 * SDRAM write */
#define P32X_IDL_LW_BURN \
  (8 + P32X_BUS_BURN(P32X_ROM32_CLOCKS) + P32X_BUS_BURN(2 * P32X_SDRAM_WR_CLOCKS))

/* SDRAM bring-up over the 2 Mbit part, 0x1c6/0x1e6/0x212: write test, 8 bytes
 * per 8 clocks plus four buffered word stores; read-back verify, one
 * cache-through word per 22; clear of the whole part, 16 bytes per 4 clocks
 * plus eight buffered word stores */
#define P32X_SDRAM_BYTES       0x40000
#define P32X_SDRAM_TEST_BURN \
  ((P32X_SDRAM_BYTES / 8) * (8 + 4 * P32X_SDRAM_WR_CLOCKS))
#define P32X_SDRAM_VERIFY_BURN ((P32X_SDRAM_BYTES / 2) * 22)
#define P32X_SDRAM_CLEAR_BURN \
  ((P32X_SDRAM_BYTES / 16) * (4 + 8 * P32X_SDRAM_WR_CLOCKS))

#endif /* P32X_32X_H */
