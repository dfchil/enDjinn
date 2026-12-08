#ifndef ENJ_DEFS_H
#define ENJ_DEFS_H

/*! \file
 *  \brief   Basic definitions for enDjinn library.
 *
 *  This file contains basic definitions, macros, and
 *  includes that are used throughout the enDjinn library.
 *
 *  \author    2025 Daniel Fairchild
 */

#include <kos.h>
#include <stdio.h>

#ifndef ENJ_MODE_STACK_SIZE
#define ENJ_MODE_STACK_SIZE 16
#endif

#ifndef ENJ_SHOWFRAMETIMES
#define ENJ_SHOWFRAMETIMES 0
#endif

#ifndef ENJ_FSAA
#define ENJ_FSAA 0
#endif

/* 1 calls enj_render_hooks_t's item_begin and item_end around each queued
 * renderer; 0 compiles those calls out. */
#ifndef ENJ_RENDER_ITEM_HOOKS
#define ENJ_RENDER_ITEM_HOOKS 0
#endif

#if ENJ_FSAA == 1
#define ENJ_XSCALE (int)2
#else
#define ENJ_XSCALE (int)1
#endif

#ifdef ENJ_DBG_PRINT
#define ENJ_DEBUG_PRINT(...)                                                       \
do {                                                                         \
  fprintf(stdout, __VA_ARGS__);                                              \
} while (0)
#else
#define ENJ_DEBUG_PRINT(...)                                                       \
do {                                                                         \
} while (0)
#endif

#ifndef ENJ_CBASEPATH
// fail build
#error "ENJ_CBASEPATH not defined"
#endif
#endif // ENJ_DEFS_H
