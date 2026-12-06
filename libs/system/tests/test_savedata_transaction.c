/* Whole-save transactions: a save publishes all of its files or none, keeps
 * the previous save as DIR.bak, and an interrupted save is finished or rolled
 * back on the next access.
 *
 * Windows: clang-cl /I include libs/system/tests/test_savedata_transaction.c /link /OPT:REF
 * macOS:   clang -std=gnu17 -I include libs/system/tests/test_savedata_transaction.c -Wl,-dead_strip */
#include "../cellSaveData.c"
#include <assert.h>
uint8_t* vm_base;
uint32_t ppu_vm_size;
int g_resv_store_active;
uint32_t g_ww_lo, g_ww_hi;
void ppu_resv_break_store(uint64_t a) { (void)a; }
void ps3_ww_report_inline(uint32_t a, uint64_t v, int w) { (void)a; (void)v; (void)w; }
int spu_coh_is_reserved(uint32_t a) { (void)a; return 0; }
void spu_coh_notify_write(uint32_t a) { (void)a; }
void spu_lockline_lock(void) {}
void spu_lockline_unlock(void) {}
void ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*))
{ (void)nid; (void)name; (void)fn; abort(); }
ps3_guest_caller_fn g_ps3_guest_caller;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

/* Guest memory: dir name 0x300, file names 0x400/0x420, write buffers
 * 0x500/0x540, read buffer 0x600, set buffer 0x200. */
#define DIR_EA   0x300
#define DATA_EA  0x400
#define EXTRA_EA 0x420
#define WRITE_EA 0x500
#define EXTRA_W  0x540
#define READ_EA  0x600

static int loading;          /* session reads DATA.BIN instead of writing */
static int fail_after;       /* writes before the file callback fails (0: never) */
static int read_only_save;   /* a save that only reads: nothing to publish */
static int set_param = 1;    /* the stat callback supplies system parameters */
static unsigned step;

static void callback(u32 opd, u64 cb, u64 get, u64 set,
                     u64 a, u64 b, u64 c, u64 d, u64 e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    if (opd == 0x800) {   /* stat */
        if (!loading && set_param && !read_only_save) {
            strcpy((char*)vm_base + get + 64, "Transaction test");
            vm_write32(set, (u32)get + 64);
        }
        return;
    }
    CHECK(opd == 0x900);  /* file: DATA.BIN, then EXTRA.BIN, then done */
    if (fail_after && step == (unsigned)fail_after) {
        vm_write32(cb, (u32)CELL_SAVEDATA_CBRESULT_ERR_FAILURE);
        return;
    }
    if (step == 2 || (step == 1 && (loading || read_only_save))) {
        vm_write32(cb, CELL_SAVEDATA_CBRESULT_OK_LAST);
        return;
    }
    const int reading = loading || read_only_save;
    vm_write32(set, reading ? CELL_SAVEDATA_FILEOP_READ : CELL_SAVEDATA_FILEOP_WRITE);
    vm_write32(set + 8, CELL_SAVEDATA_FILETYPE_NORMALFILE);
    vm_write32(set + 28, step ? EXTRA_EA : DATA_EA);
    vm_write32(set + 36, 16);
    vm_write32(set + 40, 16);
    vm_write32(set + 44, reading ? READ_EA : (step ? EXTRA_W : WRITE_EA));
    step++;
}

static char root[1024];

static void path_of(char* out, size_t n, const char* dir, const char* file)
{
    if (file) snprintf(out, n, "%s/%s/%s", root, dir, file);
    else snprintf(out, n, "%s/%s", root, dir);
}

static int exists(const char* dir, const char* file)
{
    char p[1400]; path_of(p, sizeof(p), dir, file);
    HOST_STAT_T st;
    return HOST_STAT(p, &st) == 0;
}

/* First 16 bytes of DIR/FILE as a string, or "" when missing. */
static const char* contents(const char* dir, const char* file)
{
    static char buf[17];
    char p[1400]; path_of(p, sizeof(p), dir, file);
    memset(buf, 0, sizeof(buf));
    FILE* f = fopen(p, "rb");
    if (!f) return "";
    size_t got = fread(buf, 1, 16, f); (void)got;
    fclose(f);
    return buf;
}

static void put(const char* dir, const char* file, const char* text)
{
    char p[1400]; path_of(p, sizeof(p), dir, NULL);
    HOST_MKDIR(p);
    path_of(p, sizeof(p), dir, file);
    FILE* f = fopen(p, "wb"); CHECK(f);
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}

static void wipe(const char* dir)
{
    char p[1400]; path_of(p, sizeof(p), dir, NULL);
    remove_save_dir(p);
}

static s32 save(const char* data, const char* extra)
{
    memset(vm_base + WRITE_EA, 0, 16); strncpy((char*)vm_base + WRITE_EA, data, 16);
    memset(vm_base + EXTRA_W, 0, 16); strncpy((char*)vm_base + EXTRA_W, extra, 16);
    loading = 0; step = 0;
    return cellSaveDataAutoSave2(0, (void*)DIR_EA, 0, (void*)0x200, (void*)0x800, (void*)0x900, 0, NULL);
}

/* Loads DATA.BIN through the guest path; returns what it read. */
static const char* load(void)
{
    static char buf[17];
    memset(vm_base + READ_EA, 0, 16);
    loading = 1; step = 0;
    CHECK(cellSaveDataAutoLoad2(0, (void*)DIR_EA, 0, (void*)0x200, (void*)0x800, (void*)0x900, 0, NULL) == CELL_OK);
    loading = 0;
    memcpy(buf, vm_base + READ_EA, 16); buf[16] = 0;
    return buf;
}

static void reset(void)
{
    wipe("TEST00000"); wipe("TEST00000.new"); wipe("TEST00000.ready");
    wipe("TEST00000.bak"); wipe("TEST00000.damaged");
}

int main(void)
{
#ifdef _WIN32
    char tmp[MAX_PATH];
    CHECK(GetTempPathA(sizeof(tmp), tmp));
    snprintf(root, sizeof(root), "%ssavedata-transaction-%lu", tmp, GetCurrentProcessId());
    CHECK(_mkdir(root) == 0);
#else
    strcpy(root, "/tmp/ps3recomp-savedata-tx-XXXXXX");
    CHECK(mkdtemp(root));
#endif
    CHECK(cellSaveData_set_root_path(root) == CELL_OK);
    vm_base = calloc(1, 0x200000); CHECK(vm_base);
    CHECK(cellSaveData_set_scratch_region(0x100000, 0x20000) == CELL_OK);
    strcpy((char*)vm_base + DIR_EA, "TEST00000");
    strcpy((char*)vm_base + DATA_EA, "DATA.BIN");
    strcpy((char*)vm_base + EXTRA_EA, "EXTRA.BIN");
    vm_write32(0x204, 4);
    g_ps3_guest_caller = callback;
    cellSaveData_set_strict_load_errors(1);

    /* 1. First save: published whole, no staging left, no backup yet. */
    CHECK(save("first-data", "first-extra") == CELL_OK);
    CHECK(!strcmp(contents("TEST00000", "DATA.BIN"), "first-data"));
    CHECK(!strcmp(contents("TEST00000", "EXTRA.BIN"), "first-extra"));
    CHECK(exists("TEST00000", "PARAM.SFO"));
    CHECK(!exists("TEST00000.new", NULL) && !exists("TEST00000.ready", NULL) && !exists("TEST00000.bak", NULL));

    /* 2. Second save: the previous one becomes the backup. */
    CHECK(save("second-data", "second-extra") == CELL_OK);
    CHECK(!strcmp(contents("TEST00000", "DATA.BIN"), "second-data"));
    CHECK(!strcmp(contents("TEST00000.bak", "DATA.BIN"), "first-data"));
    CHECK(!strcmp(contents("TEST00000.bak", "EXTRA.BIN"), "first-extra"));
    CHECK(!strcmp(load(), "second-data"));
    puts("saves publish every file together and keep the previous save as DIR.bak");

    /* 3. A save that fails after writing one of its two files changes nothing. */
    fail_after = 1;
    CHECK(save("torn-data", "torn-extra") == CELL_SAVEDATA_ERROR_CBRESULT);
    fail_after = 0;
    CHECK(!strcmp(contents("TEST00000", "DATA.BIN"), "second-data"));
    CHECK(!strcmp(contents("TEST00000", "EXTRA.BIN"), "second-extra"));
    CHECK(!strcmp(contents("TEST00000.bak", "DATA.BIN"), "first-data"));
    CHECK(!exists("TEST00000.new", NULL));
    puts("a save that fails part way leaves the previous save and backup untouched");

    /* 4. A save that writes nothing (a port that redirects its writes) does not rotate the backup. */
    read_only_save = 1;
    CHECK(save("unused", "unused") == CELL_OK);
    read_only_save = 0;
    CHECK(!strcmp(contents("TEST00000", "DATA.BIN"), "second-data"));
    CHECK(!strcmp(contents("TEST00000.bak", "DATA.BIN"), "first-data"));
    CHECK(!exists("TEST00000.new", NULL));
    puts("a save with no writes publishes nothing and keeps the backup");

    /* 5. Interrupted saves, as left by a crash at each commit step. */
    /* 5a. Crash while writing: stale DIR.new is discarded. */
    put("TEST00000.new", "DATA.BIN", "half-written");
    CHECK(!strcmp(load(), "second-data"));
    CHECK(!exists("TEST00000.new", NULL));
    /* 5b. Crash after DIR.new -> DIR.ready: the complete save is moved in. */
    put("TEST00000.ready", "DATA.BIN", "ready-data");
    put("TEST00000.ready", "PARAM.SFO", "TITLE=x\n");
    CHECK(!strcmp(load(), "ready-data"));
    CHECK(!strcmp(contents("TEST00000.bak", "DATA.BIN"), "second-data"));
    CHECK(!exists("TEST00000.ready", NULL));
    /* 5c. Crash after DIR -> DIR.bak, before DIR.ready -> DIR. */
    {
        char from[1400], to[1400];
        path_of(from, sizeof(from), "TEST00000", NULL);
        path_of(to, sizeof(to), "TEST00000.ready", NULL);
        wipe("TEST00000.bak");
        CHECK(rename(from, to) == 0);   /* DIR is now missing, its content is the ready save */
        put("TEST00000.bak", "DATA.BIN", "older-data");
        put("TEST00000.bak", "PARAM.SFO", "TITLE=x\n");
    }
    CHECK(!strcmp(load(), "ready-data"));
    CHECK(!strcmp(contents("TEST00000.bak", "DATA.BIN"), "older-data"));
    /* 5d. DIR missing, only the backup: restored. */
    wipe("TEST00000");
    CHECK(!strcmp(load(), "older-data"));
    CHECK(!exists("TEST00000.bak", NULL));
    /* 5e. DIR damaged (no PARAM.SFO) with a good backup: restored, damage set aside. */
    CHECK(save("good-data", "good-extra") == CELL_OK);   /* bak = older-data */
    {
        char p[1400]; path_of(p, sizeof(p), "TEST00000", "PARAM.SFO");
        CHECK(remove(p) == 0);
    }
    CHECK(!strcmp(load(), "older-data"));
    CHECK(!strcmp(contents("TEST00000.damaged", "DATA.BIN"), "good-data"));
    puts("interrupted saves are completed or rolled back on the next access");

    /* 6. Lists never show the transaction directories. */
    put("TEST00000.bak", "PARAM.SFO", "TITLE=x\n");
    put("TEST00000.new", "DATA.BIN", "x");
    {
        CellSaveDataDirList list[8];
        CHECK(enumerate_save_dirs("TEST", list, 8) == 1);
        CHECK(!strcmp(list[0].dirName, "TEST00000"));
    }
    puts("save lists hide DIR.new, DIR.ready, DIR.bak and DIR.damaged");

    /* 7. A save without new system parameters keeps the previous PARAM.SFO. */
    set_param = 0;
    CHECK(save("no-sfo", "no-sfo") == CELL_OK);
    set_param = 1;
    CHECK(exists("TEST00000", "PARAM.SFO"));
    CHECK(!strcmp(load(), "no-sfo"));
    CHECK(!strcmp(contents("TEST00000.bak", "DATA.BIN"), "older-data"));
    puts("a save without new system parameters keeps the previous PARAM.SFO");

    reset();
#ifdef _WIN32
    CHECK(_rmdir(root) == 0);
#else
    CHECK(rmdir(root) == 0);
#endif
    free(vm_base);
    puts("Whole-save transactions passed");
    return 0;
}
