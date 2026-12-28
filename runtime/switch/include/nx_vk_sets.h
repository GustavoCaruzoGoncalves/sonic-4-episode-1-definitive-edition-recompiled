/* Descriptor sets used again within a batch. Included by rsx_vulkan_backend.c (patch_sources.py).
 *
 * Every draw took a new set from the pool and wrote 34 descriptors into it, though most draws
 * differ from an earlier one only in where their constants lie. Those two positions are dynamic
 * offsets now, given when the set is bound, and a set is found again by the textures and samplers
 * in it. A set lives until its pool is reset. Destroying a view or a sampler forgets all of them:
 * the driver copies what a view says into the set, and a new view may get the old one's handle. */
#ifndef NX_VK_SETS_H
#define NX_VK_SETS_H

enum { NX_SETS = 256, NX_SET_WORDS = 4 + 2 * RSX_MAX_TEXTURES };
typedef struct { u32 gen, n; VkDescriptorSet set; u64 k[NX_SET_WORDS]; } nx_set;
static nx_set s_nx_sets[NX_SETS];

static void nx_destroy_view(VkDevice d, VkImageView v, const VkAllocationCallbacks* a) { nx_sets_forget(); pvkDestroyImageView(d, v, a); }
static void nx_destroy_sampler(VkDevice d, VkSampler s, const VkAllocationCallbacks* a) { nx_sets_forget(); pvkDestroySampler(d, s, a); }

/* The entry for what the draw binds; its set is null when it has still to be made. */
static nx_set* nx_sets_find(const vk_eng_pipe* P, u32 vsb, u32 psb)
{
    u64 k[NX_SET_WORDS];
    u32 n = 0, m = s_e2.tex_mask & ((1u << RSX_MAX_TEXTURES) - 1u);
    k[n++] = (u64)(uintptr_t)s_eb.pool;
    k[n++] = (u64)(uintptr_t)s_eb.ub.buf;
    k[n++] = (u64)vsb << 32 | psb;
    k[n++] = (u64)P->cube_mask << 32 | m;
    for (; m; m &= m - 1u) {
        const u32 u = (u32)__builtin_ctz(m);
        const VkImageView v = vk_eng_sample_view(s_e2.tex[u], (int)((P->cube_mask >> u) & 1u));
        k[n++] = (u64)(uintptr_t)v;
        k[n++] = v ? (u64)(uintptr_t)(s_e2.cached_samp[u] ? s_e2.cached_samp[u] : vk_eng_sampler(&s_e2.samp[u])) : 0;
    }
    u64 h = 0;
    for (u32 i = 0; i < n; i++) h = (h ^ k[i]) * 0x9E3779B97F4A7C15ull, h ^= h >> 29;
    nx_set* e = NULL;
    for (u32 i = 0; i < 4; i++) {
        nx_set* c = &s_nx_sets[(h + i) % NX_SETS];
        if (c->gen != s_nx_sets_gen) { e = c; break; }
        if (c->n == n && !memcmp(c->k, k, n * sizeof *k)) return c;
        if (!e) e = c;
    }
    s_nx_sets_made++;
    e->gen = s_nx_sets_gen; e->n = n; e->set = VK_NULL_HANDLE;
    memcpy(e->k, k, n * sizeof *k);
    return e;
}
#endif
