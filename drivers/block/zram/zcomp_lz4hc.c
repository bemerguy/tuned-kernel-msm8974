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
#include <linux/mutex.h>
#include <linux/lz4.h>
#include <linux/vmalloc.h>
#include <linux/mm.h>

#include "zcomp_lz4hc.h"
#include "zcomp_lz4hc_dict.h"

/* 1..16; read on every page, can be changed at runtime */
static int lz4hc_level __read_mostly = 4;
module_param(lz4hc_level, int, 0644);
MODULE_PARM_DESC(lz4hc_level, "zram lz4hc compression level (1-16)");

/* Read-only pre-indexed 64 KB dictionary shared across all streams */
static LZ4_streamHC_t *zcomp_lz4hc_dict_stream __read_mostly;
static DEFINE_MUTEX(zcomp_lz4hc_dict_lock);

static int zcomp_lz4hc_ensure_dict(void)
{
	LZ4_streamHC_t *s;

	if (likely(zcomp_lz4hc_dict_stream))
		return 0;

	mutex_lock(&zcomp_lz4hc_dict_lock);
	if (!zcomp_lz4hc_dict_stream) {
		s = __vmalloc(sizeof(*s),
			      GFP_KERNEL | __GFP_HIGHMEM | __GFP_ZERO,
			      PAGE_KERNEL);
		if (!s) {
			mutex_unlock(&zcomp_lz4hc_dict_lock);
			return -ENOMEM;
		}
		LZ4_loadDictHC(s, (const char *)zcomp_lz4hc_dict,
			       sizeof(zcomp_lz4hc_dict));
		smp_wmb();
		zcomp_lz4hc_dict_stream = s;
	}
	mutex_unlock(&zcomp_lz4hc_dict_lock);
	return 0;
}

static void *zcomp_lz4hc_create(gfp_t flags)
{
	if (zcomp_lz4hc_ensure_dict())
		return NULL;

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
		level = 4;

	/* dst is the 2-page zcomp buffer, always >= compress bound */
	ret = LZ4_compress_HC_dirty_dict((const char *)src, (char *)dst,
					 PAGE_SIZE,
					 LZ4_compressBound(PAGE_SIZE), level,
					 private, zcomp_lz4hc_dict_stream);
	if (!ret)
		return -1;
	*dst_len = ret;
	return 0;
}

static int zcomp_lz4hc_decompress(const unsigned char *src, size_t src_len,
		unsigned char *dst)
{
	int ret = LZ4_decompress_safe_usingDict((const char *)src, (char *)dst,
			src_len, PAGE_SIZE,
			(const char *)zcomp_lz4hc_dict,
			sizeof(zcomp_lz4hc_dict));
	return (ret == PAGE_SIZE) ? 0 : -EIO;
}

struct zcomp_backend zcomp_lz4hc = {
	.compress = zcomp_lz4hc_compress,
	.decompress = zcomp_lz4hc_decompress,
	.create = zcomp_lz4hc_create,
	.destroy = zcomp_lz4hc_destroy,
	.name = "lz4hc",
};
