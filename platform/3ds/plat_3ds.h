#ifndef PLAT_3DS_H
#define PLAT_3DS_H

// the dynarec can be used (Luma3DS svcs are available)
extern int ctr_can_drc;

void ctr_menu_init(void);

// utils.S
void ctr_clear_cache(void);
void ctr_clear_cache_range(void *start, void *end);

#endif
