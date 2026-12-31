// SPDX-License-Identifier: GPL-2.0-only
/*
 * Cryptographic API.
 *
 * Copyright (c) Huawei Technologies Co., Ltd. 2022. All rights reserved.
 * Description: LZ4KD 4KB compression algorithm for ZRAM (non-delta core)
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/crypto.h>
#include <linux/mm.h>
#include <linux/lz4kd.h>
#include <crypto/internal/scompress.h>

struct lz4kd_ctx {
	void *lz4kd_comp_mem;
};

static void *lz4kd_alloc_ctx(struct crypto_scomp *tfm)
{
	void *ctx = kvmalloc(lz4kd_encode_state_bytes_min(), GFP_KERNEL);

	if (!ctx)
		return ERR_PTR(-ENOMEM);
	return ctx;
}

static void lz4kd_free_ctx(struct crypto_scomp *tfm, void *ctx)
{
	kvfree(ctx);
}

static int lz4kd_init(struct crypto_tfm *tfm)
{
	struct lz4kd_ctx *ctx = crypto_tfm_ctx(tfm);

	ctx->lz4kd_comp_mem = lz4kd_alloc_ctx(NULL);
	if (IS_ERR(ctx->lz4kd_comp_mem))
		return -ENOMEM;
	return 0;
}

static void lz4kd_exit(struct crypto_tfm *tfm)
{
	struct lz4kd_ctx *ctx = crypto_tfm_ctx(tfm);

	lz4kd_free_ctx(NULL, ctx->lz4kd_comp_mem);
}

static int __lz4kd_compress(const u8 *src, unsigned int slen,
			    u8 *dst, unsigned int *dlen, void *ctx)
{
	int ret = lz4kd_encode(ctx, src, dst, slen, *dlen, *dlen);

	if (ret < 0)
		return -EINVAL;
	if (ret == 0)
		return -ENOSPC;
	*dlen = ret;
	return 0;
}

static int lz4kd_compress_crypto(struct crypto_tfm *tfm, const u8 *src,
				 unsigned int slen, u8 *dst,
				 unsigned int *dlen)
{
	struct lz4kd_ctx *ctx = crypto_tfm_ctx(tfm);

	return __lz4kd_compress(src, slen, dst, dlen, ctx->lz4kd_comp_mem);
}

static int lz4kd_scompress(struct crypto_scomp *tfm, const u8 *src,
			   unsigned int slen, u8 *dst, unsigned int *dlen,
			   void *ctx)
{
	return __lz4kd_compress(src, slen, dst, dlen, ctx);
}

static int __lz4kd_decompress(const u8 *src, unsigned int slen,
			      u8 *dst, unsigned int *dlen)
{
	int ret = lz4kd_decode(src, dst, slen, *dlen);

	if (ret <= 0)
		return -EINVAL;
	*dlen = ret;
	return 0;
}

static int lz4kd_decompress_crypto(struct crypto_tfm *tfm, const u8 *src,
				   unsigned int slen, u8 *dst,
				   unsigned int *dlen)
{
	return __lz4kd_decompress(src, slen, dst, dlen);
}

static int lz4kd_sdecompress(struct crypto_scomp *tfm, const u8 *src,
			     unsigned int slen, u8 *dst, unsigned int *dlen,
			     void *ctx)
{
	return __lz4kd_decompress(src, slen, dst, dlen);
}

static struct crypto_alg alg_lz4kd = {
	.cra_name		= "lz4kd",
	.cra_driver_name	= "lz4kd-generic",
	.cra_flags		= CRYPTO_ALG_TYPE_COMPRESS,
	.cra_ctxsize		= sizeof(struct lz4kd_ctx),
	.cra_module		= THIS_MODULE,
	.cra_init		= lz4kd_init,
	.cra_exit		= lz4kd_exit,
	.cra_u			= { .compress = {
	.coa_compress		= lz4kd_compress_crypto,
	.coa_decompress		= lz4kd_decompress_crypto } }
};

static struct scomp_alg scomp = {
	.alloc_ctx		= lz4kd_alloc_ctx,
	.free_ctx		= lz4kd_free_ctx,
	.compress		= lz4kd_scompress,
	.decompress		= lz4kd_sdecompress,
	.base			= {
		.cra_name	= "lz4kd",
		.cra_driver_name = "lz4kd-scomp",
		.cra_module	= THIS_MODULE,
	}
};

static int __init lz4kd_mod_init(void)
{
	int ret;

	ret = crypto_register_alg(&alg_lz4kd);
	if (ret)
		return ret;

	ret = crypto_register_scomp(&scomp);
	if (ret) {
		crypto_unregister_alg(&alg_lz4kd);
		return ret;
	}
	return 0;
}

static void __exit lz4kd_mod_fini(void)
{
	crypto_unregister_alg(&alg_lz4kd);
	crypto_unregister_scomp(&scomp);
}

module_init(lz4kd_mod_init);
module_exit(lz4kd_mod_fini);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("LZ4KD 4KB Compression Algorithm");
MODULE_ALIAS_CRYPTO("lz4kd");
