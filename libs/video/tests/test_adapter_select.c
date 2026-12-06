/* Render GPU policy (rsx_adapter_select.h) and the RSX_GPU setting check. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../rsx_adapter_select.h"
#include "../rsx_graphics_settings.h"
#ifdef NDEBUG
#error Assertions required.
#endif

static rsx_adapter_entry entry(const char* name, int software, int supported, unsigned power)
{
    rsx_adapter_entry e; memset(&e, 0, sizeof(e));
    snprintf(e.name, sizeof(e.name), "%s", name);
    e.software = software; e.supported = supported; e.power_rank = power;
    return e;
}

static int choose(const rsx_adapter_entry* list, unsigned n, const char* policy, int* fallback)
{
    return rsx_adapter_choose(list, n, policy, fallback);
}

static void test_hybrid(void)
{
    /* High-performance order: discrete, integrated, WARP. */
    rsx_adapter_entry list[3] = {
        entry("NVIDIA GeForce RTX 5080", 0, 1, 1),
        entry("AMD Radeon(TM) Graphics", 0, 1, 0),
        entry("Microsoft Basic Render Driver", 1, 1, 2)};
    int fb;
    assert(choose(list, 3, NULL, &fb) == 0 && !fb);
    assert(choose(list, 3, "", &fb) == 0 && !fb);
    assert(choose(list, 3, "auto", &fb) == 0 && !fb);
    assert(choose(list, 3, "AUTO", &fb) == 0 && !fb);
    assert(choose(list, 3, "power-saving", &fb) == 1 && !fb);
    assert(choose(list, 3, "amd radeon(tm) graphics", &fb) == 1 && !fb);
    assert(choose(list, 3, "  NVIDIA GeForce RTX 5080 ", &fb) == 0 && !fb);
    /* A software adapter is never automatic but may be named. */
    assert(choose(list, 3, "Microsoft Basic Render Driver", &fb) == 2 && !fb);
    /* A missing name falls back to the automatic choice and says why. */
    assert(choose(list, 3, "NVIDIA GeForce RTX 5090", &fb) == 0 &&
           fb == RSX_ADAPTER_FALLBACK_NOT_FOUND);
    /* Prefixes are not names. */
    assert(choose(list, 3, "NVIDIA", &fb) == 0 && fb == RSX_ADAPTER_FALLBACK_NOT_FOUND);
    puts("hybrid laptop/desktop: auto, power-saving, names, software and missing passed");
}

static void test_duplicates_and_order(void)
{
    rsx_adapter_entry list[3] = {
        entry("Radeon RX 7900 XTX", 0, 1, 0),
        entry("Radeon RX 7900 XTX", 0, 1, 1),
        entry("Old Card", 0, 0, 2)};
    char label[160]; int fb;
    rsx_adapter_label(list, 0, label, sizeof(label)); assert(!strcmp(label, "Radeon RX 7900 XTX"));
    rsx_adapter_label(list, 1, label, sizeof(label)); assert(!strcmp(label, "Radeon RX 7900 XTX (2)"));
    rsx_adapter_label(list, 2, label, sizeof(label)); assert(!strcmp(label, "Old Card"));
    assert(choose(list, 3, "Radeon RX 7900 XTX", &fb) == 0 && !fb);
    assert(choose(list, 3, "radeon rx 7900 xtx (2)", &fb) == 1 && !fb);
    assert(choose(list, 3, "Radeon RX 7900 XTX (3)", &fb) == 0 &&
           fb == RSX_ADAPTER_FALLBACK_NOT_FOUND);
    /* A named card that cannot run the renderer is refused, not used. */
    assert(choose(list, 3, "Old Card", &fb) == 0 && fb == RSX_ADAPTER_FALLBACK_UNSUPPORTED);
    puts("identical cards, numbered labels and unsupported names passed");
}

static void test_none_eligible(void)
{
    rsx_adapter_entry list[2] = {
        entry("Microsoft Basic Render Driver", 1, 1, 0),
        entry("Old Card", 0, 0, 1)};
    int fb;
    assert(choose(list, 2, "auto", &fb) == -1 && !fb);
    assert(choose(list, 2, "power-saving", &fb) == -1 && !fb);
    assert(choose(list, 0, "auto", &fb) == -1 && !fb);
    assert(choose(list, 2, "Missing", &fb) == -1 && fb == RSX_ADAPTER_FALLBACK_NOT_FOUND);
    puts("no eligible hardware GPU keeps the default adapter");
}

static void test_setting(void)
{
    const rsx_graphics_option* o = rsx_graphics_find_option("gpu");
    assert(o && !strcmp(o->environment, "RSX_GPU") && !strcmp(o->fallback, "auto"));
    assert(rsx_graphics_valid(o, "auto") && rsx_graphics_valid(o, "power-saving"));
    assert(rsx_graphics_valid(o, "NVIDIA GeForce RTX 5080"));
    assert(rsx_graphics_valid(o, "Radeon RX 7900 XTX (2)"));
    assert(rsx_graphics_valid(o, "Intel(R) Arc(TM) Graphics"));
    assert(!rsx_graphics_valid(o, "") && !rsx_graphics_valid(o, NULL));
    assert(!rsx_graphics_valid(o, " leading") && !rsx_graphics_valid(o, "trailing "));
    assert(!rsx_graphics_valid(o, "a;b") && !rsx_graphics_valid(o, "a#b"));
    assert(!rsx_graphics_valid(o, "tab\there"));
    char long_name[200]; memset(long_name, 'x', sizeof(long_name) - 1); long_name[199] = 0;
    assert(!rsx_graphics_valid(o, long_name));
    puts("RSX_GPU setting validation passed");
}

int main(void)
{
    test_hybrid(); test_duplicates_and_order(); test_none_eligible(); test_setting();
    puts("4 render GPU selection cases passed");
    return 0;
}
