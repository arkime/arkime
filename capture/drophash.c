/******************************************************************************/
/* drophash.c  -- simple hash that locks on writes but not on reads
 *                used for dropping packets by ip:port before the packet copy
 *
 * Copyright 2018 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"

/******************************************************************************/
extern ArkimeConfig_t        config;

/******************************************************************************/
struct arkimedrophashitem_t {
    ArkimeDropHashItem_t *dhg_next, *dhg_prev;
    ArkimeDropHashItem_t *hnext;
    uint8_t               key[ARKIME_SESSIONID_LEN];
    uint32_t              last;
    uint32_t              goodFor;
    uint16_t              port;
    uint16_t              flags;
};

// Readers never lock, so a table is never changed in a way a reader could loop on. A bigger
// table is a new copy of every item, published whole, and the old table is freed later.
struct arkimedrophash_t {
    ArkimeDropHashItem_t **heads;
    uint32_t               cnt;
    uint32_t               mask;  // heads - 1, heads is a power of 2
};

#define ARKIME_DROPHASH_START_SIZE 64
// Grow 4x when a table averages more than 2 items a head
#define ARKIME_DROPHASH_MAX_LOAD   2
#define ARKIME_DROPHASH_MAX_SIZE   (1 << 24)

/******************************************************************************/
// Keyed, so captured addresses can't be picked to all land in one head
LOCAL inline uint32_t arkime_drophash_hash(const ArkimeDropHashGroup_t *group, const void *key)
{
    return arkime_string_hash_keyed_len(key, group->keyLen);
}

/******************************************************************************/
LOCAL ArkimeDropHash_t *arkime_drophash_alloc(uint32_t size)
{
    ArkimeDropHash_t *hash = ARKIME_TYPE_ALLOC(ArkimeDropHash_t);
    hash->mask  = size - 1;
    hash->heads = ARKIME_SIZE_ALLOC0("heads", size * sizeof(ArkimeDropHashItem_t *));
    hash->cnt   = 0;
    return hash;
}

/******************************************************************************/
LOCAL void arkime_drophash_make(ArkimeDropHashGroup_t *group, int port)
{
    ARKIME_LOCK(group->lock);
    if (!group->drops[port]) {
        ARKIME_THREAD_ATOMIC_STORE(group->drops[port], arkime_drophash_alloc(ARKIME_DROPHASH_START_SIZE));
    }
    ARKIME_UNLOCK(group->lock);
}

/******************************************************************************/
// A table that was replaced by a bigger one, with the items only it still has
LOCAL void arkime_drophash_free_table(void *ptr)
{
    ArkimeDropHash_t *hash = ptr;

    for (uint32_t h = 0; h <= hash->mask; h++) {
        ArkimeDropHashItem_t *item = hash->heads[h];
        while (item) {
            ArkimeDropHashItem_t *next = item->hnext;
            ARKIME_TYPE_FREE(ArkimeDropHashItem_t, item);
            item = next;
        }
    }
    ARKIME_SIZE_FREE("heads", hash->heads);
    ARKIME_TYPE_FREE(ArkimeDropHash_t, hash);
}

/******************************************************************************/
// Items removed together, linked by dhg_next, hnext is left for a reader still on them
LOCAL void arkime_drophash_free_list(void *ptr)
{
    ArkimeDropHashItem_t *item = ptr;
    while (item) {
        ArkimeDropHashItem_t *next = item->dhg_next;
        ARKIME_TYPE_FREE(ArkimeDropHashItem_t, item);
        item = next;
    }
}

/******************************************************************************/
// Lock held. Copies every item into a table 4x the size and publishes it, a reader still on
// the old table sees it unchanged until it is freed.
LOCAL void arkime_drophash_grow(ArkimeDropHashGroup_t *group, int port, ArkimeDropHash_t *hash)
{
    ArkimeDropHash_t *bigger = arkime_drophash_alloc((hash->mask + 1) * 4);
    ArkimeDropHashItem_t **pairs = g_new(ArkimeDropHashItem_t *, hash->cnt * 2);
    uint32_t               npairs = 0;

    for (uint32_t h = 0; h <= hash->mask; h++) {
        for (ArkimeDropHashItem_t *item = hash->heads[h]; item; item = item->hnext) {
            ArkimeDropHashItem_t *copy = ARKIME_TYPE_ALLOC(ArkimeDropHashItem_t);
            memcpy(copy, item, sizeof(*copy));

            const uint32_t nh = arkime_drophash_hash(group, item->key) & bigger->mask;
            copy->hnext = bigger->heads[nh];
            bigger->heads[nh] = copy;

            // Same place in the save order
            DLL_ADD_AFTER(dhg_, group, item, copy);
            DLL_REMOVE(dhg_, group, item);

            if (npairs < hash->cnt * 2) {
                pairs[npairs++] = item;
                pairs[npairs++] = copy;
            }
        }
    }
    bigger->cnt = hash->cnt;

    ARKIME_THREAD_ATOMIC_STORE(group->drops[port], bigger);

    // A reader on the old table may have moved an item's last after it was copied. Either it
    // sees the new table after its write and writes there too, or this sees its write.
    __sync_synchronize();
    for (uint32_t i = 0; i < npairs; i += 2) {
        const uint32_t last = ARKIME_THREAD_ATOMIC_LOAD(pairs[i]->last);
        if (last > pairs[i + 1]->last)
            pairs[i + 1]->last = last;
    }
    g_free(pairs);

    arkime_free_later(hash, arkime_drophash_free_table);
}

/******************************************************************************/
int arkime_drophash_add(ArkimeDropHashGroup_t *group, int port, const void *key, uint32_t current, uint32_t goodFor)
{
    if (!group->drops[port]) {
        arkime_drophash_make(group, port);
    }

    ARKIME_LOCK(group->lock);
    // After the lock, another add may have grown the table
    ArkimeDropHash_t *hash = group->drops[port];
    const uint32_t    h = arkime_drophash_hash(group, key) & hash->mask;

    ArkimeDropHashItem_t *item;
    for (item = hash->heads[h]; item; item = item->hnext) {
        if (memcmp(key, item->key, group->keyLen) == 0) {
            ARKIME_UNLOCK(group->lock);
            return 0;
        }
    }

    item           = ARKIME_TYPE_ALLOC(ArkimeDropHashItem_t);
    item->hnext    = hash->heads[h];
    item->flags    = 0;
    item->port     = port;
    memcpy(item->key, key, group->keyLen);
    item->last     = current;
    item->goodFor  = goodFor;
    // Release, so a reader that finds the item sees it filled in
    ARKIME_THREAD_ATOMIC_STORE(hash->heads[h], item);
    hash->cnt++;

    DLL_PUSH_TAIL(dhg_, group, item);
    group->changed++;

    if (hash->cnt > (hash->mask + 1) * ARKIME_DROPHASH_MAX_LOAD && hash->mask + 1 < ARKIME_DROPHASH_MAX_SIZE) {
        arkime_drophash_grow(group, port, hash);
    }
    ARKIME_UNLOCK(group->lock);
    return 1;
}

/******************************************************************************/
// Intentionally lockless for performance. Readers may see stale data during
// concurrent writes, but this is fail-open: worst case a packet isn't dropped
// when it should be. arkime_free_later prevents use-after-free on deletion.
int arkime_drophash_should_drop(ArkimeDropHashGroup_t *group, int port, const void *key, uint32_t current)
{
    const ArkimeDropHash_t *hash = ARKIME_THREAD_ATOMIC_LOAD(group->drops[port]);
again:;
    const uint32_t          h = arkime_drophash_hash(group, key) & hash->mask;

    ArkimeDropHashItem_t *item;
    for (item = hash->heads[h]; item; item = item->hnext) {
        if (memcmp(key, item->key, group->keyLen) == 0) {

            // Same time as last time, drop
            if (likely(item->last == current))
                return 1;

            // Check if within the window, drop
            if (item->last + item->goodFor >= current) {
                item->last = current;

                // A grow may have copied the item before this write, write the copy too
                __sync_synchronize();
                const ArkimeDropHash_t *now = ARKIME_THREAD_ATOMIC_LOAD(group->drops[port]);
                if (now != hash) {
                    hash = now;
                    goto again;
                }
                return 1;
            }

            // Outside the window, need to remove, don't drop
            arkime_drophash_delete(group, port, key);
            return 0;
        }
    }
    return 0;
}

/******************************************************************************/
LOCAL void arkime_drophash_free(void *ptr)
{
    ARKIME_TYPE_FREE(ArkimeDropHashItem_t, ptr);
}

/******************************************************************************/
// Lock held. Takes item out of its head's list, the item keeps its hnext so a reader on it
// can go on.
LOCAL void arkime_drophash_unlink(ArkimeDropHashGroup_t *group, ArkimeDropHash_t *hash, ArkimeDropHashItem_t *item)
{
    const uint32_t h = arkime_drophash_hash(group, item->key) & hash->mask;

    if (hash->heads[h] == item) {
        hash->heads[h] = item->hnext;
    } else {
        for (ArkimeDropHashItem_t *parent = hash->heads[h]; parent; parent = parent->hnext) {
            if (parent->hnext == item) {
                parent->hnext = item->hnext;
                break;
            }
        }
    }
    hash->cnt--;
    DLL_REMOVE(dhg_, group, item);
    group->changed++;
}

/******************************************************************************/
void arkime_drophash_delete(ArkimeDropHashGroup_t *group, int port, const void *key)
{
    ARKIME_LOCK(group->lock);
    ArkimeDropHash_t *hash = group->drops[port];
    const uint32_t    h = arkime_drophash_hash(group, key) & hash->mask;

    for (ArkimeDropHashItem_t *item = hash->heads[h]; item; item = item->hnext) {
        if (memcmp(key, item->key, group->keyLen) == 0) {
            arkime_drophash_unlink(group, hash, item);
            arkime_free_later(item, arkime_drophash_free);
            break;
        }
    }
    ARKIME_UNLOCK(group->lock);
}

/******************************************************************************/
// Remove the items whose window ended before current, a packet time. A drop is otherwise only
// removed when a packet with its key comes after the window, so most never were.
void arkime_drophash_expire(ArkimeDropHashGroup_t *group, uint32_t current)
{
    if (current == 0 || DLL_COUNT(dhg_, group) == 0)
        return;

    ArkimeDropHashItem_t *item, *next, *freeList = NULL;

    ARKIME_LOCK(group->lock);
    DLL_FOREACH_REMOVABLE(dhg_, group, item, next) {
        if (item->last + item->goodFor >= current)
            continue;

        arkime_drophash_unlink(group, group->drops[item->port], item);
        item->dhg_next = freeList;
        freeList = item;
    }
    ARKIME_UNLOCK(group->lock);

    // One free later for all of them, the free later queue has a fixed size
    if (freeList)
        arkime_free_later(freeList, arkime_drophash_free_list);
}

/******************************************************************************/
void arkime_drophash_init(ArkimeDropHashGroup_t *group, const char *file, int keyLen)
{
    ARKIME_LOCK_INIT(group->lock);
    group->keyLen = keyLen;
    DLL_INIT(dhg_, group);

    if (!file)
        return;

    group->file = g_strdup(file);

    FILE *fp = arkime_state_file_open(group->file, "r");
    if (!fp)
        return;

    struct timespec currentTime;
    clock_gettime(CLOCK_REALTIME_COARSE, &currentTime);

    int      cnt;
    int      ver;
    char     fkeyLen;
    char     key[ARKIME_SESSIONID_LEN];
    uint32_t last;
    uint32_t goodFor;
    uint16_t flags;
    uint16_t port;

    if (!fread(&ver, 4, 1, fp)) {
        fclose(fp);
        LOG("ERROR - `%s` corrupt", group->file);
        return;
    }

    if (ver != 2) {
        fclose(fp);
        LOG("ERROR - Unknown save file version %d for `%s`", ver, group->file);
        return;
    }

    if (!fread(&fkeyLen, 1, 1, fp)) {
        fclose(fp);
        LOG("ERROR - `%s` corrupt", group->file);
        return;
    }

    if (fkeyLen == 0)
        fkeyLen = 16;
    else if (fkeyLen == 1)
        fkeyLen = 4;

    if (fkeyLen != keyLen) {
        fclose(fp);
        // The key has the vlan/vni when sessionIdTracking says so. Saved again at the next save,
        // empty if need be, so this isn't said on every start.
        LOG("WARNING - `%s` not loaded and will be replaced, keyLen mismatch %d != %d, sessionIdTracking changed or it is from an older version", group->file, fkeyLen, keyLen);
        group->changed = 1;
        return;
    }

    if (keyLen > (int)sizeof(key)) {
        fclose(fp);
        LOG("ERROR - keyLen %d larger than internal buffer %zu for `%s`", keyLen, sizeof(key), group->file);
        return;
    }

    if (!fread(&cnt, 4, 1, fp)) {
        fclose(fp);
        LOG("ERROR - `%s` corrupt", group->file);
        return;
    }
    for (int i = 0; i < cnt; i++) {
        int read = 0;
        read += fread(&port, 2, 1, fp);
        read += fread(key, keyLen, 1, fp);
        read += fread(&last, 4, 1, fp);
        read += fread(&goodFor, 4, 1, fp);
        read += fread(&flags, 2, 1, fp);

        if (read != 5) {
            LOG("ERROR - `%s` corrupt", group->file);
            break;
        }

        if (last + goodFor >= currentTime.tv_sec)
            arkime_drophash_add(group, port, key, last, goodFor);
    }
    group->changed = 0; // Reset changes so we don't save right away
    fclose(fp);
}

/******************************************************************************/
void arkime_drophash_save(ArkimeDropHashGroup_t *group)
{
    FILE *fp;
    const ArkimeDropHashItem_t *item;

    if (!group->file)
        return;

    if (!(fp = arkime_state_file_open(group->file, "w"))) {
        return;
    }
    ARKIME_LOCK(group->lock);
    group->changed = 0;
    int ver = 2;

    fwrite(&ver, 4, 1, fp);
    fwrite(&group->keyLen, 1, 1, fp);
    fwrite(&group->dhg_count, 4, 1, fp);
    DLL_FOREACH(dhg_, group, item) {
        fwrite(&item->port, 2, 1, fp);
        fwrite(item->key, group->keyLen, 1, fp);
        fwrite(&item->last, 4, 1, fp);
        fwrite(&item->goodFor, 4, 1, fp);
        fwrite(&item->flags, 2, 1, fp);
    }
    ARKIME_UNLOCK(group->lock);
    fclose(fp);
}
