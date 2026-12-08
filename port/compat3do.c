/*
 * compat3do.c - fills the two gaps needed to link the original Star Fighter
 * binary against the 3DO-DevKit libraries.
 *
 *  1. The shipped SDK had a "displayutils" library (CreateBasicDisplay /
 *     DeleteBasicDisplay) plus the legacy OpenGraphics/CloseGraphics
 *     aliases.  DevKit ships displayutils.h but no displayutils.lib.
 *  2. The DataStream subscriber library was written on the Mac and calls
 *     NewPtr/FreePtr directly instead of going through the umemory.h
 *     macros.  Those map onto Lib3DO's Malloc/Free.
 */

#include <graphics.h>
#include <displayutils.h>
#include <mem.h>
#include <types.h>

#ifndef TRUE
#define TRUE 1
#endif

/* Lib3DO allocation entry points (declared in umemory.h, which we avoid
   because it #defines NewPtr/FreePtr onto these names). */
extern void *Malloc(u32 size, u32 memtype);
extern void *Free(void *ptr);

/* Mac-toolbox style allocation used by CPakSubscriber.c.o */
void *NewPtr(u32 size, u32 memtype)
{
    return Malloc(size, memtype);
}

void FreePtr(void *ptr)
{
    Free(ptr);
}

/* Legacy wrappers documented (commented out) in displayutils.h */
int32 OpenGraphics(ScreenContext *sc, int32 numScreens)
{
    return CreateBasicDisplay(sc, DI_TYPE_DEFAULT, numScreens) >= 0 ? TRUE : FALSE;
}

void CloseGraphics(ScreenContext *sc)
{
    DeleteBasicDisplay(sc);
}
