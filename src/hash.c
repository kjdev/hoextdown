#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "hash.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

#if defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "bcrypt.lib")
#endif
#elif defined(__linux__)
#include <sys/random.h>
#endif

#define HOEDOWN_HASH_ITEM_SIZE 255
#define HOEDOWN_HASH_FNV_PRIME 0x01000193
#define HOEDOWN_HASH_FNV_OFFSET_BASIS 0x811c9dc5

static char *
hoedown_hash_strndup(const char* str, size_t n)
{
    if (str) {
        char *s = (char *)malloc(sizeof(char) * (n + 1));
        if (s) {
            memcpy(s, str, n);
            s[n] = '\0';
        }
        return s;
    }
    return NULL;
}

unsigned int
hoedown_hash_seed(void)
{
    unsigned int seed = 0;

#if defined(_WIN32)
    if (BCryptGenRandom(NULL, (PUCHAR)&seed, sizeof(seed),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 && seed != 0)
        return seed;
#elif defined(__linux__)
    if (getentropy(&seed, sizeof(seed)) == 0 && seed != 0)
        return seed;
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || \
      defined(__NetBSD__) || defined(__DragonFly__)
    arc4random_buf(&seed, sizeof(seed));
    if (seed != 0)
        return seed;
#endif

    /* Fallback for platforms without an OS entropy call above (or
     * if it fails): mix the time, the process clock, an address and
     * a counter.  This is not cryptographically unpredictable; it
     * only keeps the seed from being a fixed constant, so treat it
     * as best-effort hardening rather than a security boundary. */
    {
        static unsigned int counter = 0;
        unsigned int x = (unsigned int)time(NULL);

        x ^= (unsigned int)clock() * 0x9e3779b1u;
        x ^= (unsigned int)(size_t)&seed >> 4;
        x += ++counter * 0x85ebca6bu;
        x ^= x >> 16;
        x *= 0x85ebca6bu;
        x ^= x >> 13;
        x *= 0xc2b2ae35u;
        x ^= x >> 16;
        return x ? x : 0x9e3779b1u;
    }
}

unsigned int
hoedown_hash_keyed(unsigned int seed, const char *key, size_t key_len,
                   int fold_case)
{
    /* FNV-1a with the seed mixed into the initial state and an
     * xor-shift after every byte, finished with a full avalanche.
     * Seeding the initial state of a plain polynomial hash would
     * not be enough: for equal-length keys the seed term cancels
     * out of the difference, so offline collisions would stay
     * collisions for every seed.  The per-byte mixing breaks that
     * affinity, so a collision set built for one seed disperses
     * under another.  This is keyed best-effort hardening, not a
     * cryptographic hash. */
    unsigned int hash = HOEDOWN_HASH_FNV_OFFSET_BASIS ^ seed;
    size_t i;

    for (i = 0; i < key_len; ++i) {
        unsigned char c = (unsigned char)key[i];

        if (fold_case)
            c = (unsigned char)tolower(c);
        hash ^= c;
        hash *= HOEDOWN_HASH_FNV_PRIME;
        hash ^= hash >> 13;
    }

    hash ^= hash >> 16;
    hash *= 0x85ebca6bu;
    hash ^= hash >> 13;
    hash *= 0xc2b2ae35u;
    hash ^= hash >> 16;
    return hash;
}

static unsigned int
hoedown_hash_bucket(const hoedown_hash *hash, const char *key, size_t key_len)
{
    return hoedown_hash_keyed(hash->seed, key, key_len, 0) % hash->asize;
}

static hoedown_hash_item *
hoedown_hash_item_new(void)
{
    hoedown_hash_item *item;

    item = (hoedown_hash_item *)malloc(sizeof(hoedown_hash_item));
    if (!item) {
        return NULL;
    }

    item->key = NULL;
    item->value = NULL;
    item->destruct = NULL;
    item->next = NULL;
    item->tail = NULL;

    return item;
}

static void
hoedown_hash_item_free(hoedown_hash_item *item)
{
    if (item) {
        if (item->next) {
            hoedown_hash_item_free(item->next);
        }
        if (item->key) {
            free(item->key);
        }
        if (item->destruct) {
            (item->destruct)(item->value);
        }
        free(item);
    }
}

static int
hoedown_hash_item_push(hoedown_hash_item *item, const char *key, size_t key_len,
                       void *value, hoedown_hash_value_destruct *destruct)
{
    hoedown_hash_item *entry;

    if (!item || !key || !value) {
        return 1;
    }

    if (item->key != NULL) {
        entry = hoedown_hash_item_new();
        if (!entry) {
            return 1;
        }
    } else {
        entry = item;
    }

    entry->key = hoedown_hash_strndup(key, key_len);
    entry->key_len = key_len;
    entry->value = value;
    entry->destruct = destruct;

    if (item->tail) {
        item->tail->next = entry;
    } else if (item != entry) {
        item->next = entry;
    }
    item->tail = entry;

    return 0;
}

/* hoedown_hash_grow: double the bucket array and rehash every entry.
 * The table used to keep its initial size forever, so lookups in a
 * document with many header ids degraded to scanning chains of
 * count / asize entries.  On allocation failure the old table is
 * kept and lookups simply stay correct, only slower. */
static void
hoedown_hash_grow(hoedown_hash *hash)
{
    size_t new_size = hash->asize * 2;
    hoedown_hash_item **new_items;
    size_t i;

    if (new_size <= hash->asize)
        return;
    new_items = (hoedown_hash_item **)calloc(new_size, sizeof(hoedown_hash_item *));
    if (!new_items)
        return;

    for (i = 0; i < hash->asize; ++i) {
        hoedown_hash_item *item = hash->items[i];
        while (item != NULL) {
            hoedown_hash_item *next = item->next;
            if (item->key != NULL) {
                unsigned int h = hoedown_hash_keyed(hash->seed, item->key,
                    item->key_len, 0) % new_size;
                item->next = NULL;
                item->tail = NULL;
                if (new_items[h] == NULL) {
                    new_items[h] = item;
                    item->tail = item;
                } else {
                    new_items[h]->tail->next = item;
                    new_items[h]->tail = item;
                }
            } else {
                /* empty bucket head that never received an entry */
                free(item);
            }
            item = next;
        }
    }
    free(hash->items);
    hash->items = new_items;
    hash->asize = new_size;
}

hoedown_hash *
hoedown_hash_new(size_t size)
{
    hoedown_hash *hash;
    size_t items_size;

    hash = (hoedown_hash *)malloc(sizeof(hoedown_hash));
    if (!hash) {
        return NULL;
    }

    if (size == 0) {
        size = HOEDOWN_HASH_ITEM_SIZE;
    }

    items_size = sizeof(hoedown_hash_item *) * size;

    hash->items = (hoedown_hash_item **)malloc(items_size);
    if (!hash->items) {
        free(hash);
        return NULL;
    }

    memset(hash->items, 0, items_size);

    hash->asize = size;
    hash->count = 0;
    hash->seed = hoedown_hash_seed();

    return hash;
}

void
hoedown_hash_free(hoedown_hash *hash)
{
    if (hash) {
        if (hash->items) {
            size_t i = 0;
            while (i < hash->asize) {
                if (hash->items[i]) {
                    hoedown_hash_item_free(hash->items[i]);
                }
                ++i;
            }
            free(hash->items);
        }
        free(hash);
    }
}

int
hoedown_hash_add(hoedown_hash *hash, const char *key, size_t key_len,
                 void *value, hoedown_hash_value_destruct *destruct)
{
    unsigned int h;

    if (!hash || !key || !value) {
        return 1;
    }

    if (hash->count + 1 > hash->asize)
        hoedown_hash_grow(hash);

    h = hoedown_hash_bucket(hash, key, key_len);

    if (!hash->items[h]) {
        hash->items[h] = hoedown_hash_item_new();
        if (!hash->items[h]) {
            return 1;
        }
    }

    if (hoedown_hash_item_push(hash->items[h], key, key_len,
                               value, destruct) != 0) {
        return 1;
    }
    hash->count++;

    return 0;
}

void *
hoedown_hash_find(hoedown_hash *hash, char *key, size_t key_len)
{
    unsigned int h;

    if (!hash || !key) {
        return NULL;
    }

    h = hoedown_hash_bucket(hash, key, key_len);

    if (hash->items[h]) {
        hoedown_hash_item *item = hash->items[h];
        while (item != NULL) {
            if (item->key && item->key_len == key_len &&
                memcmp(item->key, key, key_len) == 0) {
                return item->value;
            }
            item = item->next;
        }
    }

    return NULL;
}
