#ifndef _ASM_POWERPC_ASM_ESPRESSO_H
#define _ASM_POWERPC_ASM_ESPRESSO_H

#include <asm/asm-const.h>

#ifdef __KERNEL__
#ifdef CONFIG_ESPRESSO_ERRATA
/* The Espresso has an undocumented erratum where every stwcx needs a
 * dcbst immediately before it.
 */
//#define PPCESPRESSO_ERRATA(ra,rb)	stringify_in_c(dcbst	ra, rb;)
#define PPCESPRESSO_ERRATA(ra,rb)
#else
#define PPCESPRESSO_ERRATA(ra,rb)
#endif
#endif

#endif /* _ASM_POWERPC_ASM_ESPRESSO_H */
