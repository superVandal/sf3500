/* host_prelude.h - force-included before every game source on a host build.
 *
 * The 3DO SDK headers are written for ARM's Norcroft compiler and use
 * attributes that GCC/Clang do not understand.  Neutralising them here lets
 * the *real* SDK headers supply all the types and prototypes, which is far
 * safer than hand-writing a parallel set of headers.
 */
#ifndef SF_HOST_PRELUDE_H
#define SF_HOST_PRELUDE_H

#ifndef __swi
#define __swi(x)
#endif
#ifndef __swi_indirect
#define __swi_indirect(x)
#endif
#ifndef __packed
#define __packed
#endif
#ifndef __irq
#define __irq
#endif
#ifndef __value_in_regs
#define __value_in_regs
#endif
#ifndef __softfp
#define __softfp
#endif
#ifndef __pure
#define __pure
#endif

/* The SDK headers gate real definitions on the Norcroft compiler macro:
 * without it, e.g. subsqueue/SubsChannel types in subscriberutils.h vanish.
 * We are compiling for the same ABI, so claim the macro and neutralise the
 * ARM-only attributes above. */
#ifndef __CC_NORCROFT
#define __CC_NORCROFT 1
#endif

/* The ARM compiler treated a plain `int` as 32-bit; so do all our hosts. */

#endif /* SF_HOST_PRELUDE_H */
