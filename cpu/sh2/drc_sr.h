/*
 * Host register pinned to the SH2 SR while the DRC runs. Kept out of compiler.h
 * so DRC_DECLARE_SR can be declared at file scope before a function
 * definition, as GCC requires of a global register variable.
 *
 * XXX MUST match SHR_SR in cpu/drc/emit_*.c
 * XXX no portable way to get the register size, hence DRC_REG_LL per arch
 */
#ifndef SH2_DRC_SR_H
#define SH2_DRC_SR_H

#if defined(DRC_SH2) && defined(__GNUC__) && !defined(__clang__)
#if defined(__arm__)
#define	DRC_SR_REG	"r10"
#define DRC_REG_LL	0	// 32 bit
#elif defined(__aarch64__)
#define	DRC_SR_REG	"r28"
#define DRC_REG_LL	(__ILP32__ || _WIN32)
#elif defined(__mips__)
#define	DRC_SR_REG	"s6"
#define DRC_REG_LL	(_MIPS_SZPTR > _MIPS_SZLONG) // (_MIPS_SIM == _ABIN32)
#elif defined(__riscv__) || defined(__riscv)
#define	DRC_SR_REG	"s11"
#define DRC_REG_LL	0	// no ABI for (__ILP32__ && __riscv_xlen != 32)
#elif defined(__powerpc__) || defined(__ppc__) || defined(__PPC__)
#define	DRC_SR_REG	"r28"
#define DRC_REG_LL	0	// no ABI for __ILP32__
//i386 only has 8 registers and reserving one of them causes too much spilling
//#elif defined(__i386__)
//#define	DRC_SR_REG	"edi"
//#define DRC_REG_LL	0	// 32 bit
#elif defined(__x86_64__)
#define	DRC_SR_REG	"rbx"
#define DRC_REG_LL	(__ILP32__ || _WIN32)
#endif
#endif

#ifdef DRC_SR_REG
// NB: sh2_sr MUST have register size if optimizing with -O3 (-fif-conversion)
#if DRC_REG_LL
#define	DRC_DECLARE_SR	register long long	_sh2_sr asm(DRC_SR_REG)
#else
#define	DRC_DECLARE_SR	register long		_sh2_sr asm(DRC_SR_REG)
#endif
#else
#define	DRC_DECLARE_SR
#endif

#endif /* SH2_DRC_SR_H */
