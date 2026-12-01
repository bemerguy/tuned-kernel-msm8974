/*
 * LZ4HC backend for zram, based on zcomp_lz4.c (Sergey Senozhatsky).
 *
 * Same stream format as lz4, so decompression (the swap-in / app launch
 * path) runs at lz4 speed; only compression is slower, and most of it
 * happens in kswapd.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version
 * 2 of the License, or (at your option) any later version.
 */

#include <linux/kernel.h>
#include <linux/cache.h>
#include <linux/module.h>
#include <linux/lz4.h>
#include <linux/vmalloc.h>
#include <linux/mm.h>

#include "zcomp_lz4hc.h"

/* 1..16; read on every page, can be changed at runtime */
static int lz4hc_level __read_mostly = LZ4HC_MIN_CLEVEL;
module_param(lz4hc_level, int, 0644);
MODULE_PARM_DESC(lz4hc_level, "zram lz4hc compression level (1-16)");

static void *zcomp_lz4hc_create(gfp_t flags)
{
	/*
	 * ~256 KB per stream: order-6 kmalloc would only stress compaction,
	 * go straight to vmalloc. Must be zeroed for LZ4_compress_HC_dirty().
	 */
	return __vmalloc(LZ4HC_MEM_COMPRESS,
			 flags | __GFP_HIGHMEM | __GFP_ZERO, PAGE_KERNEL);
}

static void zcomp_lz4hc_destroy(void *private)
{
	vfree(private);
}

static int zcomp_lz4hc_compress(const unsigned char *src, unsigned char *dst,
		size_t *dst_len, void *private)
{
	int level = ACCESS_ONCE(lz4hc_level);
	int ret;

	if (level < 1 || level > LZ4HC_MAX_CLEVEL)
		level = LZ4HC_DEFAULT_CLEVEL;

	/* dst is the 2-page zcomp buffer, always >= compress bound */
	ret = LZ4_compress_HC_dirty((const char *)src, (char *)dst, PAGE_SIZE,
				    LZ4_compressBound(PAGE_SIZE), level,
				    private);
	if (!ret)
		return -1;
	*dst_len = ret;
	return 0;
}

static int zcomp_lz4hc_decompress(const unsigned char *src, size_t src_len,
		unsigned char *dst)
{
	size_t dst_len = PAGE_SIZE;
	/* return  : Success if return 0 */
	return lz4_decompress_unknownoutputsize(src, src_len, dst, &dst_len);
}

struct zcomp_backend zcomp_lz4hc = {
	.compress = zcomp_lz4hc_compress,
	.decompress = zcomp_lz4hc_decompress,
	.create = zcomp_lz4hc_create,
	.destroy = zcomp_lz4hc_destroy,
	.name = "lz4hc",
};
