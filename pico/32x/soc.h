/*
 * SoC-side SH2 bus access helpers. DMA, the 68k and reset/IDL can touch SH2
 * memory while no SH2 run is active: that is not SH2 instruction time, so the
 * count is put back, while the polling flag a handler may set in SR stays.
 */
#ifndef P32X_SOC_H
#define P32X_SOC_H

/* SR packs the remaining cycle count in bits 12+ and the SH2 flags and the
 * polling bit below; the enter returns what the leave puts back. The polling
 * bit is SR bit 10 in both builds, so take it back into no_polling here: that
 * is where the interpreter keeps it until its next bus handler folds it in
 * again (IP_COMBINE_SR in pico/32x/memory.c) */
static inline u32 p32x_soc_enter(SH2 *sh2)
{
  return SH2_SR_CUR(sh2);
}

static inline void p32x_soc_leave(SH2 *sh2, u32 sr)
{
  u32 cur = SH2_SR_CUR(sh2);

  sh2->no_polling = cur & SH2_NO_POLLING;
  SH2_SR_SET(sh2, (cur & 0xfff) | (sr & ~0xfff));
}

/* unscoped variants, for callers that already hold the SoC scope */
u32 p32x_soc_read8_raw(u32 a, SH2 *sh2);
u32 p32x_soc_read16_raw(u32 a, SH2 *sh2);
u32 p32x_soc_read32_raw(u32 a, SH2 *sh2);
void p32x_soc_write8_raw(u32 a, u32 d, SH2 *sh2);
void p32x_soc_write16_raw(u32 a, u32 d, SH2 *sh2);
void p32x_soc_write32_raw(u32 a, u32 d, SH2 *sh2);

/* DMA */
int p32x_soc_memcpy(u32 dst, u32 src, int count, int size, SH2 *sh2);

#endif /* P32X_SOC_H */
