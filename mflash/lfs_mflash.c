/*
 * Copyright 2018-2021 NXP
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "lfs_mflash.h"
#include "fsl_debug_console.h"

/*******************************************************************************
 * Variables
 ******************************************************************************/

struct lfs_mflash_ctx LittleFS_ctx = {LITTLEFS_START_ADDR};

const struct lfs_config LittleFS_config = {
  .context = (void*)&LittleFS_ctx,
  .read = lfs_mflash_read,
  .prog = lfs_mflash_prog,
  .erase = lfs_mflash_erase,
  .sync = lfs_mflash_sync,
  .read_size = LITTLEFS_READ_SIZE,
  .prog_size = LITTLEFS_PROG_SIZE,
  .block_size = LITTLEFS_BLOCK_SIZE,
  .block_count = LITTLEFS_BLOCK_COUNT,
  .block_cycles = LITTLEFS_BLOCK_CYCLES,
  .cache_size = LITTLEFS_CACHE_SIZE,
  .lookahead_size = LITTLEFS_LOOKAHEAD_SIZE
};

/*******************************************************************************
 * Code
 ******************************************************************************/

int lfs_mflash_read(const struct lfs_config *lfsc, lfs_block_t block, lfs_off_t off, void *buffer, lfs_size_t size)
{
    struct lfs_mflash_ctx *ctx;
    uint32_t flash_addr;
    uint32_t block_off;

    assert(lfsc);
    ctx = (struct lfs_mflash_ctx *)lfsc->context;
    assert(ctx);

    /* The flash address is computed in steps, and every step that would wrap
     * around is rejected before its arithmetic is performed. These are runtime
     * checks rather than asserts so the protection also holds in release
     * builds, where assert() is compiled out. */

    /* A zero block size would make the division below a divide-by-zero. */
    if (lfsc->block_size == 0U)
        return LFS_ERR_INVAL;

    /* block * block_size must stay within uint32_t. */
    if ((uint32_t)block > UINT32_MAX / lfsc->block_size)
        return LFS_ERR_INVAL;
    block_off = (uint32_t)block * lfsc->block_size;

    /* Adding the intra-block offset must not overflow the block offset. */
    if (off > UINT32_MAX - block_off)
        return LFS_ERR_INVAL;
    block_off += off;

    /* Rebasing the offset onto the partition start must not overflow. */
    if (block_off > UINT32_MAX - ctx->start_addr)
        return LFS_ERR_INVAL;
    flash_addr = ctx->start_addr + block_off;

    if (mflash_drv_read(flash_addr, buffer, size) != kStatus_Success)
        return LFS_ERR_IO;

    return LFS_ERR_OK;
}

int lfs_mflash_prog(
    const struct lfs_config *lfsc, lfs_block_t block, lfs_off_t off, const void *buffer, lfs_size_t size)
{
    status_t status = kStatus_Success;
    struct lfs_mflash_ctx *ctx;
    uint32_t flash_addr;
    uint32_t block_off;

    assert(lfsc);
    ctx = (struct lfs_mflash_ctx *)lfsc->context;
    assert(ctx);

    /* Reject any step that would wrap around; see lfs_mflash_read. */

    /* A zero block size would make the division below a divide-by-zero. */
    if (lfsc->block_size == 0U)
        return LFS_ERR_INVAL;

    /* block * block_size must stay within uint32_t. */
    if ((uint32_t)block > UINT32_MAX / lfsc->block_size)
        return LFS_ERR_INVAL;
    block_off = (uint32_t)block * lfsc->block_size;

    /* Adding the intra-block offset must not overflow the block offset. */
    if (off > UINT32_MAX - block_off)
        return LFS_ERR_INVAL;
    block_off += off;

    /* Rebasing the offset onto the partition start must not overflow. */
    if (block_off > UINT32_MAX - ctx->start_addr)
        return LFS_ERR_INVAL;
    flash_addr = ctx->start_addr + block_off;

    /* The loop below advances one page at a time, so a non page-aligned size
     * would program past the requested range. */
    if (!mflash_drv_is_page_aligned(size))
        return LFS_ERR_INVAL;

    /* The last byte written is flash_addr + size - 1, so checking the whole
     * range once here keeps the loop body free of per-page overflow checks.
     * The subtraction is guarded against a zero size, and the comparison is
     * arranged so that neither side can wrap. */
    if ((size != 0U) && ((size - 1U) > (UINT32_MAX - flash_addr)))
        return LFS_ERR_INVAL;

    for (uint32_t page_ofs = 0; page_ofs < size; page_ofs += MFLASH_PAGE_SIZE)
    {
        status = mflash_drv_page_program(flash_addr + page_ofs, (void *)((uintptr_t)buffer + page_ofs));
        if (status != kStatus_Success)
            break;
    }

    if (status != kStatus_Success)
        return LFS_ERR_IO;

    return LFS_ERR_OK;
}

int lfs_mflash_erase(const struct lfs_config *lfsc, lfs_block_t block)
{
    status_t status = kStatus_Success;
    struct lfs_mflash_ctx *ctx;
    uint32_t flash_addr;
    uint32_t block_off;

    assert(lfsc);
    ctx = (struct lfs_mflash_ctx *)lfsc->context;
    assert(ctx);

    /* Reject any step that would wrap around; see lfs_mflash_read. */

    /* A zero block size would make the division below a divide-by-zero. */
    if (lfsc->block_size == 0U)
        return LFS_ERR_INVAL;

    /* block * block_size must stay within uint32_t. */
    if ((uint32_t)block > UINT32_MAX / lfsc->block_size)
        return LFS_ERR_INVAL;
    block_off = (uint32_t)block * lfsc->block_size;

    /* Rebasing the offset onto the partition start must not overflow. */
    if (block_off > UINT32_MAX - ctx->start_addr)
        return LFS_ERR_INVAL;
    flash_addr = ctx->start_addr + block_off;

    /* The last byte erased is flash_addr + block_size - 1, so the whole range
     * is checked once here instead of per sector inside the loop. block_size
     * is known to be non-zero, so the subtraction cannot wrap. */
    if ((lfsc->block_size - 1U) > (UINT32_MAX - flash_addr))
        return LFS_ERR_INVAL;

    for (uint32_t sector_ofs = 0; sector_ofs < lfsc->block_size; sector_ofs += MFLASH_SECTOR_SIZE)
    {
        status = mflash_drv_sector_erase(flash_addr + sector_ofs);
        if (status != kStatus_Success)
            break;
    }

    if (status != kStatus_Success)
        return LFS_ERR_IO;

    return LFS_ERR_OK;
}

int lfs_mflash_sync(const struct lfs_config *lfsc)
{
    return LFS_ERR_OK;
}

int lfs_get_default_config(struct lfs_config *lfsc)
{
    *lfsc = LittleFS_config; /* copy pre-initialized lfs config structure */
    return 0;
}

int lfs_storage_init(const struct lfs_config *lfsc)
{
    status_t status;

    /* initialize mflash */
    status = mflash_drv_init();

    return status;
}
