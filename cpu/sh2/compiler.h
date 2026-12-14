int  sh2_drc_init(SH2 *sh2);
void sh2_drc_finish(SH2 *sh2);
void sh2_drc_wcheck_ram(u32 a, unsigned len, SH2 *sh2);
void sh2_drc_wcheck_da(u32 a, unsigned len, SH2 *sh2);

#ifdef DRC_SH2
void sh2_drc_mem_setup(SH2 *sh2);
void sh2_drc_flush_all(void);
void sh2_drc_flush_range(u32 addr, u32 size);
#else
#define sh2_drc_mem_setup(x)
#define sh2_drc_flush_all()
#define sh2_drc_flush_range(x, y)
#define sh2_drc_frame()
#endif

#define BLOCK_INSN_LIMIT 1024

/* op_flags */
#define OF_DELAY_OP   (1 << 0)
#define OF_BTARGET    (1 << 1)
#define OF_LOOP       (3 << 2) // NONE, IDLE, DELAY, POLL loop
#define OF_B_IN_DS    (1 << 4)
#define OF_DELAY_INSN (1 << 5) // DT, (TODO ADD+CMP?)
#define OF_POLL_INSN  (1 << 6) // MOV @(...),Rn (no post increment), TST @(...)
#define OF_BASIC_LOOP (1 << 7) // pinnable loop without any branches in it

#define OF_IDLE_LOOP  (1 << 2)
#define OF_DELAY_LOOP (2 << 2)
#define OF_POLL_LOOP  (3 << 2)

u16 scan_block(u32 base_pc, int is_slave, u8 *op_flags, u32 *end_pc,
		u32 *base_literals, u32 *end_literals);

#include "drc_sr.h"

#ifdef DRC_SR_REG
// The pinned SR register belongs to the SH2 whose generated code runs; a nested
// run installs its own and restores it on exit. Code that may run while the DRC
// owns SR uses these accessors, everything else the context copy, which
// sh2_execute_drc() and the IRQ path keep current.
extern SH2 *sh2_drc_owner;

#define SH2_SR_CUR(sh2) \
    ((s32)((sh2) == sh2_drc_owner ? (s32)_sh2_sr : (s32)(sh2)->sr))
#define SH2_SR_SET(sh2, v) do { \
    if ((sh2) == sh2_drc_owner) \
	_sh2_sr = (s32)(v); \
    else \
	(sh2)->sr = (v); \
} while (0)
#else
#define	DRC_DECLARE_SR
#define SH2_SR_CUR(sh2) ((s32)(sh2)->sr)
#define SH2_SR_SET(sh2, v) ((sh2)->sr = (v))
#endif

// Bus waits go to the SR cycle count, which the DRC holds in a host register
// (this needs DRC_DECLARE_SR), so billing costs no memory traffic.
#define sh2_burn_cycles(sh2, n) \
    SH2_SR_SET(sh2, SH2_SR_CUR(sh2) - ((n) << 12))

// C that reads the context copy directly (save states, register handlers) needs
// the count published; only the owner of the pinned register can do that.
#ifdef DRC_SR_REG
#define DRC_SAVE_SR(sh2) do { \
    if ((sh2) == sh2_drc_owner) \
	(sh2)->sr = (s32)_sh2_sr; \
} while (0)
#define DRC_RESTORE_SR(sh2) do { \
    if ((sh2) == sh2_drc_owner) \
	_sh2_sr = (s32)(sh2)->sr; \
} while (0)
#else
#define DRC_SAVE_SR(sh2)
#define DRC_RESTORE_SR(sh2)
#endif
