/* Render GPU choice, independent of DXGI so the policy can be tested.
 *
 * The caller lists adapters in high-performance order (the order a
 * DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE enumeration returns them) and gives
 * each its position in minimum-power order. A policy is "auto" (the first
 * eligible hardware adapter in high-performance order), "power-saving" (the
 * first in minimum-power order) or an adapter label. Labels are adapter
 * names; identical names get " (2)", " (3)"... in high-performance order, so
 * one of two identical cards can still be chosen. Names compare without
 * regard to ASCII case or surrounding spaces. */
#ifndef RSX_ADAPTER_SELECT_H
#define RSX_ADAPTER_SELECT_H
#include <stdio.h>
#include <string.h>

#define RSX_ADAPTER_NAME_MAX 128
#define RSX_ADAPTER_MAX 16

typedef struct {
    char name[RSX_ADAPTER_NAME_MAX];
    int software;     /* WARP / Basic Render Driver */
    int supported;    /* creates a feature level 11_0 D3D12 device */
    unsigned power_rank;  /* position in minimum-power order */
} rsx_adapter_entry;

enum { RSX_ADAPTER_FALLBACK_NONE = 0, RSX_ADAPTER_FALLBACK_NOT_FOUND = 1,
       RSX_ADAPTER_FALLBACK_UNSUPPORTED = 2 };

static void rsx_adapter_label(const rsx_adapter_entry* list, unsigned index,
                              char* out, size_t cap)
{
    unsigned before = 0;
    for (unsigned i = 0; i < index; ++i)
        if (!strcmp(list[i].name, list[index].name)) ++before;
    if (before) snprintf(out, cap, "%s (%u)", list[index].name, before + 1);
    else snprintf(out, cap, "%s", list[index].name);
}

static int rsx_adapter_label_equal(const char* label, const char* wanted)
{
    while (*wanted == ' ' || *wanted == '\t') ++wanted;
    size_t n = strlen(wanted);
    while (n && (wanted[n - 1] == ' ' || wanted[n - 1] == '\t')) --n;
    if (strlen(label) != n) return 0;
    for (size_t i = 0; i < n; ++i) {
        char a = label[i], b = wanted[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

/* Index of the chosen adapter in list[0..count), or -1 when no hardware
 * adapter is eligible. *fallback reports why an explicit label was not used;
 * the automatic choice is returned in that case. */
static int rsx_adapter_choose(const rsx_adapter_entry* list, unsigned count,
                              const char* policy, int* fallback)
{
    int best = -1, power = -1;
    *fallback = RSX_ADAPTER_FALLBACK_NONE;
    if (count > RSX_ADAPTER_MAX) count = RSX_ADAPTER_MAX;
    for (unsigned i = 0; i < count; ++i) {
        if (list[i].software || !list[i].supported) continue;
        if (best < 0) best = (int)i;
        if (power < 0 || list[i].power_rank < list[power].power_rank) power = (int)i;
    }
    if (!policy || !*policy || rsx_adapter_label_equal("auto", policy)) return best;
    if (rsx_adapter_label_equal("power-saving", policy)) return power;
    for (unsigned i = 0; i < count; ++i) {
        char label[RSX_ADAPTER_NAME_MAX + 8];
        rsx_adapter_label(list, i, label, sizeof(label));
        if (!rsx_adapter_label_equal(label, policy)) continue;
        /* Naming a software adapter is allowed: it is a deliberate choice. */
        if (list[i].supported) return (int)i;
        *fallback = RSX_ADAPTER_FALLBACK_UNSUPPORTED;
        return best;
    }
    *fallback = RSX_ADAPTER_FALLBACK_NOT_FOUND;
    return best;
}
#endif
