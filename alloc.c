#include <stdlib.h>
#include <string.h>

#include "paint.h"

/* All of Paint's allocations go through these. They return NULL when
 * memory runs out, and callers refuse the operation instead of dying. */

#ifdef ALLOC_HOOK
#include <stdio.h>
#include <sys/stat.h>

/* Test builds can make allocations fail: with MSPAINT_ALLOC_FAIL set to
 * "MIN:COUNT:PATH", every allocation of at least MIN bytes fails while
 * the file PATH exists, the first COUNT of them only if COUNT is not 0. */
static int fail(size_t n)
{
	static int init, count, failed;
	static size_t min;
	static char path[4096];
	if (!init) {
		const char *e = getenv("MSPAINT_ALLOC_FAIL");
		unsigned long m;
		int pos = 0;
		init = e && sscanf(e, "%lu:%d:%n", &m, &count, &pos) == 2 && pos && strlen(e + pos) < sizeof path
		       ? 1 : -1;
		if (init == 1) {
			min = m;
			strcpy(path, e + pos);
		}
	}
	struct stat st;
	if (init != 1 || n < min || (count && failed >= count) || stat(path, &st) != 0)
		return 0;
	failed++;
	return 1;
}
#else
#define fail(n) 0
#endif

void *xmalloc(size_t n)
{
	return fail(n) ? NULL : malloc(n);
}

void *xcalloc(size_t n, size_t size)
{
	if (size && n > (size_t)-1 / size)
		return NULL;
	return fail(n * size) ? NULL : calloc(n, size);
}

void *xrealloc(void *p, size_t n)
{
	return fail(n) ? NULL : realloc(p, n);
}
