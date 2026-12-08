/* shim_kernel.c - the kernel's global anchor.
 *
 * The game dereferences KernelBase->kb_CurrentTask->t.n_Item during
 * game_initialise(), before anything else.  On the real 3DO that pointer is
 * set up by the boot code; here we provide a static task so the very first
 * line of game_initialise() works.
 */
#include <Portfolio.h>
#include <kernel.h>
#include <task.h>
#include <stdio.h>
#include <string.h>

static Task              sf_boot_task;
static struct KernelBase sf_kernel_base;

struct KernelBase *KernelBase = &sf_kernel_base;

__attribute__((constructor))
static void sf_kernel_boot(void)
{
    memset(&sf_kernel_base, 0, sizeof sf_kernel_base);
    memset(&sf_boot_task, 0, sizeof sf_boot_task);
    sf_boot_task.t.n_Item = 1;
    sf_kernel_base.kb_CurrentTask = &sf_boot_task;
    if (getenv("SF_TRACE")) {
        printf("TRACE kernel base ready\n");
        fflush(NULL);
    }
}
