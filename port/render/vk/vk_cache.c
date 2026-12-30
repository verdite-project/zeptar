/*
 * The pipeline cache kept on disk (docs/VULKAN.md, "Pipelines made ahead"): what the driver made of the shaders in an
 * earlier run, so that this one makes its pipelines in a moment even where the driver keeps no cache of its own. The
 * driver's bytes come after a header of ours, checked before the driver sees them: a file cut short or damaged, or of
 * another GPU or driver, is left alone and written anew.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vk_internal.h"

#define CACHE_MAX (64u << 20)

typedef struct {
    char magic[8];
    uint32_t vendor, device, driver, size;
    uint8_t uuid[VK_UUID_SIZE];
    uint64_t hash;
} CacheHeader;

static uint64_t hash_of(const unsigned char *p, size_t n) {
    uint64_t h = 14695981039346656037ull;

    while (n-- > 0) {
        h = (h ^ *p++) * 1099511628211ull;
    }
    return h;
}

static void header_for(CacheHeader *h, const unsigned char *data, size_t size) {
    memset(h, 0, sizeof *h);
    memcpy(h->magic, "ZEPTVKC1", 8);
    h->vendor = vkd.props.vendorID;
    h->device = vkd.props.deviceID;
    h->driver = vkd.props.driverVersion;
    h->size = (uint32_t)size;
    memcpy(h->uuid, vkd.props.pipelineCacheUUID, VK_UUID_SIZE);
    h->hash = hash_of(data, size);
}

size_t vkd_cache_load(const char *path) {
    FILE *f = fopen(path, "rb");
    CacheHeader have, want;
    unsigned char *data = NULL;
    size_t loaded = 0;

    if (f == NULL) {
        return 0;
    }
    if (fread(&have, sizeof have, 1, f) == 1 && memcmp(have.magic, "ZEPTVKC1", 8) == 0 && have.size > 0 &&
            have.size <= CACHE_MAX && (data = malloc(have.size)) != NULL && fread(data, 1, have.size, f) == have.size) {
        header_for(&want, data, have.size);
        if (memcmp(&have, &want, sizeof have) == 0) {
            VkPipelineCacheCreateInfo info;
            VkPipelineCache read = VK_NULL_HANDLE;

            memset(&info, 0, sizeof info);
            info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
            info.initialDataSize = have.size;
            info.pInitialData = data;
            if (vkCreatePipelineCache(vkd.device, &info, NULL, &read) == VK_SUCCESS) {
                if (vkMergePipelineCaches(vkd.device, vkd.pipeline_cache, 1, &read) == VK_SUCCESS) {
                    loaded = have.size;
                }
                vkDestroyPipelineCache(vkd.device, read, NULL);
            }
        }
    }
    free(data);
    fclose(f);
    return loaded;
}

int vkd_cache_save(const char *path) {
    char tmp[1200];
    CacheHeader h;
    unsigned char *data;
    size_t size = 0;
    FILE *f;
    int ok;

    if (vkGetPipelineCacheData(vkd.device, vkd.pipeline_cache, &size, NULL) != VK_SUCCESS || size == 0 ||
            size > CACHE_MAX || (data = malloc(size)) == NULL) {
        return -1;
    }
    if (vkGetPipelineCacheData(vkd.device, vkd.pipeline_cache, &size, data) != VK_SUCCESS) {
        free(data);
        return -1;
    }
    header_for(&h, data, size);
    snprintf(tmp, sizeof tmp, "%s.tmp", path); /* (written whole, then put in place) */
    f = fopen(tmp, "wb");
    ok = f != NULL && fwrite(&h, sizeof h, 1, f) == 1 && fwrite(data, 1, size, f) == size;
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    free(data);
    if (ok) {
        remove(path); /* (Windows' rename does not replace) */
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        fprintf(stderr, "[vulkan] cannot write %s\n", path);
        return -1;
    }
    return 0;
}
