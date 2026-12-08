/**
 * Secret wiping for lrzip.
 *
 * Copyright (C) 2026 Con Kolivas
 */
#ifndef LRZIP_WIPE_H
#define LRZIP_WIPE_H

#include <stddef.h>

/* Zero memory that held keys or other secrets. A plain memset() of a
 * buffer about to go out of scope or be freed is a dead store the
 * compiler may remove; volatile stores and the barrier keep this one. */
static inline void lrz_secure_wipe(void *p, size_t n)
{
	volatile unsigned char *vp = (volatile unsigned char *)p;

	if (!p)
		return;
	while (n--)
		*vp++ = 0;
#if defined(__GNUC__) || defined(__clang__)
	__asm__ __volatile__("" : : "r"(p) : "memory");
#endif
}

#endif
