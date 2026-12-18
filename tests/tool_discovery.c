/* Offline ownership and discovery tests. Does not launch Steam. */
#include <assert.h>
#include "../src/dylib/feats/compat.c"

int np_log_level = -1;
FILE *np_log_file;
static unsigned confirmations;
int np_log_first_hit(const void *anchor, unsigned long tag) { return 0; }
const char *np_home_dir(void) { return NULL; }
void np_support_path(char *buf, size_t bufsz, const char *home, const char *rel) { abort(); }
void wf_note_tool_registered(void) { confirmations++; }

#include "../src/dylib/feats/compatsvc.c"

/* Tool record layout support adapted from NotProton cfad0baaabd8cc447cc6362009c29e7013015e72 (GPLv3). */
static const uint32_t yld_release[] = {
    0xd10243ff, 0xa9036ffc, 0xa90467fa, 0xa9055ff8, 0xa90657f6, 0xa9074ff4, 0xa9087bfd, 0x910203fd,
    0xaa0103f4, 0xaa0003f3, 0xf0007fe8, 0xf9401508, 0xb9400108, 0x340000e8, 0x900077c0, 0x91140c00,
    0x9100a3e2, 0x52800081, 0x9430d72a, 0x14000002, 0xd2800000, 0xaa1403f5, 0xf8440ea8, 0xf90017e0,
};
static const uint32_t yld_beta[] = {
    0xd10243ff, 0xa9036ffc, 0xa90467fa, 0xa9055ff8, 0xa90657f6, 0xa9074ff4, 0xa9087bfd, 0x910203fd,
    0xaa0103f4, 0xaa0003f3, 0xb0008208, 0xf9429d08, 0xb9400108, 0x340000e8, 0xd00079a0, 0x913b3400,
    0x9100a3e2, 0x52800081, 0x9431a16b, 0x14000002, 0xd2800000, 0xaa1403f5, 0xf8448ea8, 0xf90017e0,
};
static uint32_t yld_code[64];

static uintptr_t yld_from(const uint32_t *words, size_t n) {
    for (int i = 0; i < 64; i++) yld_code[i] = 0;
    memcpy(yld_code, words, n * sizeof(*words));
    return (uintptr_t)yld_code;
}

/* Model two complete records using fixture positions independent of the reader. */
static void record_cases(void) {
    _Alignas(16) uint8_t entries[2][COMPAT_TOOL_STRIDE + 16] = {0};
    _Alignas(16) uint8_t list[COMPAT_MANAGER_TOOL_COUNT_OFF + sizeof(uint32_t)] = {0};
    uint8_t *base = entries[0];
    const char *name = TOOL_DIR_NAME;
    const char *display = "Hedera";
    const char *foreign = "foreign";
    const uint32_t windows = COMPAT_PLATFORM_WINDOWS, hidden = COMPAT_TOOL_GATE_HIDDEN;
    uint32_t count = 2;
    memcpy(list + COMPAT_MANAGER_TOOL_ARRAY_OFF, &base, sizeof(base));
    memcpy(list + COMPAT_MANAGER_TOOL_COUNT_OFF, &count, sizeof(count));
    memcpy(entries[0] + 0x48, &foreign, sizeof(foreign));
    memcpy(entries[1] + 0x48, &name, sizeof(name));
    memcpy(entries[1] + 0x58, &display, sizeof(display));
    memcpy(entries[1] + 0x90, &windows, sizeof(windows));
    g_tool_shift = 8;
    assert(np_compat_probe_head_shift(yld_from(yld_release, 24)));
    assert(np_compat_tool_off(COMPAT_TOOL_NAME_OFF) == 0x40);
    assert(np_compat_tool_off(COMPAT_TOOL_INSTALL_OFF) == 0x60);
    assert(!np_compat_probe_head_shift(0));
    g_tool_shift = 0;
    assert(!np_compat_probe_head_shift(yld_from(yld_beta, 24)));
    g_tool_shift = 16;
    assert(!np_compat_probe_head_shift(yld_from(yld_beta, 21)));
    assert(np_compat_probe_head_shift(yld_from(yld_beta, 24)));
    assert(np_compat_tool_off(COMPAT_TOOL_NAME_OFF) == 0x48);
    assert(np_compat_tool_off(COMPAT_TOOL_PRIORITY_OFF) == 0x40);
    assert(np_compat_tool_off(COMPAT_TOOL_DISPLAY_OFF) == 0x58);
    assert(np_compat_tool_off(COMPAT_TOOL_INSTALL_OFF) == 0x68);
    assert(np_compat_tool_off(COMPAT_TOOL_PLATFORM_OFF) == 0x90);
    assert(np_compat_tool_off(0x20) == 0x20);
    assert(tool_name(NULL) == NULL);
    assert(tool_name(entries[1]) == name);
    assert(find_tool(list, TOOL_DIR_NAME) == entries[1]);
    assert(!find_tool(list, "unregistered-tool"));
    assert(offered(entries[1], windows, 0));
    assert(!offered(entries[1], COMPAT_PLATFORM_MACOS, 0));
    memcpy(entries[1] + 0x2c, &hidden, sizeof(hidden));
    assert(!offered(entries[1], windows, 0));
    assert(!np_compat_probe_head_shift(0) && !g_head_shift);
    g_tool_shift = 0;
    puts("PASS: public release and beta, missing and truncated inputs, tool selection and hidden flags");
}

/* Offline manager fixtures adapted from NotProton v1.3.1, dylib/tests/compatcheck.c (GPL-3.0). */
static uintptr_t stub_text, stub_vptr;
static size_t    stub_text_size;

int np_get_section_containing(const struct mach_header_64 *mh, intptr_t slide,
                              uintptr_t addr, uintptr_t *out_base, size_t *out_size) {
    (void)mh; (void)slide; (void)addr;
    if (!stub_text) return -1;
    *out_base = stub_text;
    *out_size = stub_text_size;
    return 0;
}

uintptr_t np_rtti_vptr(const struct mach_header_64 *mh, intptr_t slide,
                       uintptr_t text_base, size_t text_size, const char *type_name) {
    (void)mh; (void)slide; (void)text_base; (void)text_size; (void)type_name;
    return stub_vptr;
}

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        failures++;
    }
}

#define NOP 0xD503201Fu
static uint32_t ldrb(uint32_t base, uint32_t off, uint32_t rt) {
    return 0x39400000u | (off << 10) | (base << 5) | rt;
}
static uint32_t mov_x0(uint32_t rd) { return 0xAA0003E0u | rd; }
#define CODE_WORDS 64
_Alignas(16) static uint32_t code[CODE_WORDS];

static void enabled_cases(void) {
    g_enabled_off = COMPAT_MANAGER_ENABLED_OFF;

    for (int i = 0; i < CODE_WORDS; i++) code[i] = NOP;
    code[0] = mov_x0(21);
    code[1] = ldrb(21, 0x7C0, 8);
    check(np_compat_probe_enabled_off((uintptr_t)code) == 1, "the enabled flag probes clean");
    check(np_compat_enabled_off() == 0x7C0, "the probed flag offset is what gets reported");

    g_enabled_off = COMPAT_MANAGER_ENABLED_OFF;
    for (int i = 0; i < CODE_WORDS; i++) code[i] = NOP;
    code[0] = mov_x0(21);
    code[1] = ldrb(21, 0x20, 8);
    check(np_compat_probe_enabled_off((uintptr_t)code) == 0,
          "a byte read too early in the object is not taken for the flag");
    check(np_compat_enabled_off() == COMPAT_MANAGER_ENABLED_OFF,
          "a refused flag probe leaves the baseline in place");

    for (int i = 0; i < CODE_WORDS; i++) code[i] = NOP;
    code[0] = ldrb(21, 0x7C0, 8);
    check(np_compat_probe_enabled_off((uintptr_t)code) == 0,
          "a body that never parks this in a register is refused");

    check(np_compat_probe_enabled_off(0) == 0, "no function is refused");
}

static uintptr_t redirected_site;
static void *redirected_to;

int np_redirect_code(uintptr_t site, void *target, const char *what) {
    (void)what;
    redirected_site = site;
    redirected_to = target;
    return 1;
}

static void getter_cases(void) {
    static uintptr_t vtable[2];
    _Alignas(16) static uint8_t manager[0x1000];
    struct mach_header_64 mh = {0};
    g_enabled_off = 0x7C0;
    stub_text = (uintptr_t)code;
    stub_text_size = sizeof code;
    stub_vptr = (uintptr_t)vtable;

    for (int i = 0; i < CODE_WORDS; i++) code[i] = NOP;
    code[0] = ldrb(0, 0x7C8, 0);
    code[1] = 0xD65F03C0u;
    vtable[0] = (uintptr_t)code;
    redirected_site = 0;
    check(np_compat_bind_manager(&mh, 0, (uintptr_t)code) == 0 && !redirected_site,
          "a first virtual reading some other byte is left alone");

    vtable[0] = (uintptr_t)code + sizeof code;
    check(np_compat_bind_manager(&mh, 0, (uintptr_t)code) == 0,
          "a first virtual outside the code is left alone");

    code[0] = ldrb(0, 0x7C0, 0);
    vtable[0] = (uintptr_t)code;
    check(np_compat_bind_manager(&mh, 0, (uintptr_t)code) == 1 && redirected_site == (uintptr_t)code
          && vtable[0] == (uintptr_t)code,
          "the bare flag read is redirected and the vtable is left as it is");
    memcpy(manager, &stub_vptr, sizeof stub_vptr);
    check(np_compat_is_manager(manager) && !np_compat_is_manager(code),
          "only an object with the manager's vtable counts as the manager");
    check(((uint64_t (*)(void *))redirected_to)(manager) == 1 && manager[0x7C0] == 1,
          "the replacement says yes and sets the flag");
    _Alignas(16) static uint8_t other[0x1000];
    other[0x7C0] = 0;
    check(((uint64_t (*)(void *))redirected_to)(other) == 0 && other[0x7C0] == 0,
          "another object reaching the same code reads its own byte and is not written");

    stub_text = stub_vptr = 0;
    g_enabled_off = COMPAT_MANAGER_ENABLED_OFF;
}

static void unavailable_cases(void) {
    struct mach_header_64 mh = {0};
    uintptr_t addr = (uintptr_t)code;
    check(!np_compat_is_manager(NULL), "a missing manager is refused");
    check(!np_compat_bind_manager(NULL, 0, addr), "no image");
    check(!np_compat_bind_manager(&mh, 0, 0), "no function");
    check(!np_compat_bind_manager(&mh, 0, addr), "failed section read");
    stub_text = addr;
    stub_text_size = sizeof code;
    check(!np_compat_bind_manager(&mh, 0, addr), "missing manager type");
    uintptr_t table[] = {addr};
    stub_vptr = (uintptr_t)table;
    stub_text_size = 0;
    check(!np_compat_bind_manager(&mh, 0, addr), "empty section");
    check(!redirected_site && !redirected_to, "no action on unreadable input");
    stub_text = stub_vptr = g_manager_vptr = 0;
}

int main(void) {
    unavailable_cases();
    enabled_cases();
    getter_cases();
    if (failures) return 1;
    puts("PASS: early compatibility query, manager identity, missing inputs and read failures");
    record_cases();
    _Alignas(16) unsigned char manager[COMPAT_MANAGER_TOOL_COUNT_OFF + sizeof(uint32_t)] = {0};
    _Alignas(16) unsigned char entry[COMPAT_TOOL_STRIDE] = {0};
    unsigned char *items = entry;
    uint32_t count = 1;
    tool_entry_t own = { .name = "wineforge-proton" };
    const char *name = TOOL_DIR_NAME;
    memcpy(manager + COMPAT_MANAGER_TOOL_ARRAY_OFF, &items, sizeof(items));
    memcpy(entry + COMPAT_TOOL_NAME_OFF, &name, sizeof(name));
    np_compat_observe_wineforge(NULL);
    assert(!confirmations && !np_compat_manager());
    g_tools = &own;
    g_tool_count = 1;
    np_compat_observe_wineforge(manager);
    assert(!confirmations && np_compat_manager() == manager);
    memcpy(manager + COMPAT_MANAGER_TOOL_COUNT_OFF, &count, sizeof(count));
    g_tool_count = 0;
    np_compat_observe_wineforge(manager);
    assert(!confirmations);
    g_tool_count = 1;
    strcpy(own.name, "wineforge-proton-other");
    np_compat_observe_wineforge(manager);
    assert(!confirmations);
    strcpy(own.name, TOOL_DIR_NAME);
    name = "another-tool";
    memcpy(entry + COMPAT_TOOL_NAME_OFF, &name, sizeof(name));
    np_compat_observe_wineforge(manager);
    assert(!confirmations);
    name = "";
    memcpy(entry + COMPAT_TOOL_NAME_OFF, &name, sizeof(name));
    np_compat_observe_wineforge(manager);
    assert(!confirmations);
    name = TOOL_DIR_NAME;
    memcpy(entry + COMPAT_TOOL_NAME_OFF, &name, sizeof(name));
    unsigned char before[sizeof(manager)], item_before[sizeof(entry)];
    memcpy(before, manager, sizeof(manager));
    memcpy(item_before, entry, sizeof(entry));
    np_compat_observe_wineforge(manager);
    np_compat_observe_wineforge(manager);
    assert(confirmations == 1);
    assert(!memcmp(before, manager, sizeof(manager)));
    assert(!memcmp(item_before, entry, sizeof(entry)));
    puts("PASS: missing manager, empty list, no owner, wrong owner, foreign/empty entries, delayed discovery, duplicate queries, unchanged list");
    return 0;
}
