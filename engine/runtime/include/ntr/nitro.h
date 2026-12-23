/*
 * Generic replacements for NitroSDK routines, used as recompiler hooks (<game>/config/<code>/hooks.txt).
 * Hooks that need game-specific addresses are wrapped by the game's own glue code.
 */
#ifndef NTR_NITRO_H
#define NTR_NITRO_H

#include "ntr/recomp.h"

#ifdef __cplusplus
extern "C" {
#endif

void ntr_nitro_save_context(NtrCpu* c); /* OS_SaveContext */
void ntr_nitro_load_context(NtrCpu* c); /* OS_LoadContext */
void ntr_nitro_init_context(NtrCpu* c); /* OS_InitContext */
void ntr_arm7_save_context(NtrCpu* c);  /* ARM7 OS_SaveContext */
void ntr_arm7_load_context(NtrCpu* c);  /* ARM7 OS_LoadContext */
void ntr_arm7_init_context(NtrCpu* c);  /* ARM7 OS_InitContext */
void ntr_arm7_irq_handler(NtrCpu* c);   /* ARM7 OS_IrqHandler (NitroSDK), whichever game's */
int ntr_arm7_nested_switch(NtrCpu* c);  /* "at" the `bx r0` that leaves the nested-interrupt wrapper by the thread switch */

/* DS Protect detection checks ("flashcart", "emulator", ...): report nothing detected, as on a genuine cartridge. */
void ntr_dsprot_not_detected(NtrCpu* c);

#ifdef __cplusplus
}

namespace ntr::nitro {
/* OS_IrqHandler, given the addresses of OS_IRQTable and OS_IrqHandler_ThreadSwitch. */
void irq_handler(NtrCpu* c, uint32_t irq_table, uint32_t thread_switch);

/* CARDi_RequestStreamCommand, given the address of the card library's common state (cardi_common): a synchronous
   backup read, write or verify, done on the save memory at once. Returns false (nothing done) for any other request,
   which then has to run as usual. */
bool card_backup_request(NtrCpu* c, uint32_t common);
}  // namespace ntr::nitro

namespace ntr::arm7 {
/* ARM7 OS_IrqHandler, given OS_IRQTable, optional IE2/IF2 table (0 on pure NDS), save_area, and ThreadSwitch. */
void irq_dispatch(NtrCpu* c, uint32_t table, uint32_t table2, uint32_t save_area, uint32_t thread_switch);
}  // namespace ntr::arm7
#endif

#endif
