/* Compile the actual embedded panel and guard; no Valve library or process. */
#include "../src/dylib/feats/webpatch.c"
#include "../src/dylib/hooks/hook_webpatch.c"
#include <assert.h>

int np_log_level = -1;
FILE *np_log_file;
static int enabled_reads;
void np_log_init(void) {}
void np_log_attach(void) {}
int np_log_first_hit(const void *anchor, unsigned long tag) { (void)anchor; (void)tag; return 0; }
int wf_integration_enabled(void) { enabled_reads++; return 0; }
char *wf_settings_bridge_json(void) { return NULL; }
const char *np_compat_fallback_tool_name(void) { return "wineforge-proton"; }
int np_compatsvc_routes(void) { return NP_COMPATSVC_READY; }

/* Synthetic panel layouts. No application, downloaded script or runtime required. */
static void check_panel_layouts(void) {
    static const char picker[] =
        "function wide(p){return(0,R.jsxs)(Box,{label:tr(`#Settings_SteamPlay_SteamPlay`),"
        "children:[(0,R.jsx)(Default,{}),(0,R.jsx)(Switch,{setting:`compat_show_all_tools`,"
        "label:tr(`#Settings_SteamPlay_ShowAll`),feature:7})]})}";
    static const char game[] =
        "canUse()&&tabs.push({title:tr(`#AppProperties_CompatibilityPage`)});"
        "canUse()&&more.push({title:tr(`#AppProperties_CompatibilityPage`)});"
        "const pages={Compatibility:{visible:show&&enabled(),title:'menu'}};"
        "function selector(a){let i=a?.details?.unAppID;return i?(0,R.jsx)(Choose,"
        "{nAppId:i,label:tr(`#AppProperties_Compat_SelectTool`)}):null}"
        "function perGame(a){return(0,R.jsxs)(Box,{label:tr(`#Settings_SteamPlay_SteamPlay`),"
        "children:[(0,R.jsx)(selector,{details:a.details}),(0,R.jsx)(Switch,"
        "{setting:`compat_show_all_tools`,label:tr(`#Settings_SteamPlay_ShowAll`),feature:7})]})}"
        "function render(app){let [state,apply]=useTools(app);if(state.isLoading||!state.data?.tools?.length)return null;}"
        "const info={get is_invalid_os_type(){return this.most_available_per_client_data.is_invalid_os_type}};"
        "info.is_invalid_os_type&&(0,R.jsx)(Banner,{});tr(`#GameList_Entry_Invalid_OSType2`);";
    char source[4096];
    size_t len;
    const char *shape;
    np_webpatch_set_fallback_tool("wineforge-proton");
    int n = snprintf(source, sizeof source, "%s%s", game, picker);
    assert(n > 0 && (size_t)n < sizeof source);
    char *result = np_webpatch_transform((const uint8_t *)source, n, &len, &shape);
    assert(result && shape && !strcmp(shape, NP_SHAPE_SELECTTOOL) && strlen(result) == len);
    assert(count_matches(result, len, "var WFSteamOpts=") == 1);
    assert(count_matches(result, len, "(0,R.jsx)(WFSteamOpts,{details:WFSteamCompat.details(a.details)})") == 1);
    assert(strstr(result, picker) && strstr(result, "nAppId:i,label:tr("));
    assert(count_matches(result, len, WF_LOCAL_PLATFORM) == 1);
    assert(strstr(result, "WFSteamCompat.observe(useTools(app),app)"));
    assert(strstr(result, "WFSteamCompat.details(a.details)"));
    assert(!strstr(result, "get is_invalid_os_type(){return false}"));
    free(result);

    const char *reject[] = { "unAppID", "feature:7", "state.isLoading", "Invalid_OSType2", "details:a.details",
                             "Compatibility:{visible:", "AppProperties_CompatibilityPage", "get is_invalid_os_type" };
    for (size_t i = 0; i < sizeof reject / sizeof reject[0]; i++) {
        char *bad = strstr(source, reject[i]);
        assert(bad);
        char saved = *bad;
        *bad = '!';
        assert(!np_webpatch_transform((const uint8_t *)source, n, &len, &shape));
        *bad = saved;
    }
    const char *versions[] = { "\"#AppProperties_Compat_SelectTool\"", "#AppProperties_CompatilibityForceTool", picker };
    for (size_t i = 0; i < sizeof versions / sizeof versions[0]; i++) {
        int m = snprintf(source, sizeof source, "%s%s%s", game, picker, versions[i]);
        assert(m > n && (size_t)m < sizeof source);
        assert(!np_webpatch_transform((const uint8_t *)source, m, &len, &shape));
    }
    assert(!np_webpatch_transform((const uint8_t *)game, strlen(game), &len, &shape));
    puts("Per-game panel: PASS, global picker retained, ambiguous and incomplete layouts refused");
}


int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--emit-local-platform")) {
        puts(WF_COMPAT_SELECTION_JS);
        puts("({" WF_LOCAL_PLATFORM "})");
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--emit-component")) {
        const char *descriptor = "{\"protocolVersion\":1,\"installationID\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",\"token\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\",\"baseURL\":\"http://127.0.0.1:31415/v1\"}";
        np_out_t out = {0};
        assert(out_settings_panel(&out, descriptor));
        printf("%svar Component=%s;\n", out.buf, NP_WF_OPTIONS_BODY("e", "i"));
        free(out.buf);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--check-ui")) {
        FILE *file = fopen(argv[2], "rb");
        if (!file) { perror("Steam UI read"); return 2; }
        if (fseek(file, 0, SEEK_END)) { perror("Steam UI seek"); fclose(file); return 2; }
        long end = ftell(file);
        if (end < 1 || end > 33554432 || fseek(file, 0, SEEK_SET)) {
            fprintf(stderr, "Steam UI size/read failed\n"); fclose(file); return 2;
        }
        size_t length = (size_t)end;
        char *source = malloc(length + 1);
        if (!source || fread(source, 1, length, file) != length || ferror(file)) {
            fprintf(stderr, "Steam UI content read failed\n"); free(source); fclose(file); return 2;
        }
        fclose(file);
        source[length] = 0;
        np_webpatch_set_fallback_tool("wineforge-proton");
        size_t transformed_length = 0;
        const char *shape = NULL;
        char *transformed = np_webpatch_transform((const uint8_t *)source, length, &transformed_length, &shape);
        if (!transformed || !shape || strcmp(shape, NP_SHAPE_SELECTTOOL)) {
            free(transformed);
            free(source);
            fputs("Unrecognized compatibility layout.\n", stderr);
            return 1;
        }
        if (strstr(source, "`#AppProperties_Compat_SelectTool`")) {
            int ok = count_matches(transformed, transformed_length, "var WFSteamOpts=") == 1
                && count_matches(transformed, transformed_length, ".jsx)(WFSteamOpts,{details:") == 1
                && count_matches(transformed, transformed_length, WF_LOCAL_PLATFORM) == 1
                && count_matches(transformed, transformed_length, "WFSteamCompat.observe(") == 1
                && count_matches(transformed, transformed_length, "WFSteamCompat.details(") == 1
                && !strstr(transformed, "get is_invalid_os_type(){return false}");
            free(transformed);
            free(source);
            if (!ok) return 1;
            puts("selecttool per-game panel: PASS");
            return 0;
        }
        assert(strstr(transformed, "f&&D.data.default_tool_identifier===\"wineforge-proton\"?"));
        assert(strstr(transformed, "y.push({data:T.name,label:T.display_name})"));
        assert(strstr(transformed, "selectedOption:D.data.selected_tool_identifier,onChange:T=>I(T.data)"));
        free(transformed);
        char *context = strstr(source, "function g(A){const{label:b,nAppId:f}=A,");
        assert(context);
        context[9] = 'X';
        transformed = np_webpatch_transform((const uint8_t *)source, length, &transformed_length, &shape);
        assert(!transformed && shape && !strcmp(shape, NP_SHAPE_SELECTTOOL));
        free(source);
        puts("selecttool inherited-label patch: PASS; context drift refused");
        return 0;
    }
    check_panel_layouts();
    assert(try_serve("/private/tmp/Integration/enabled", O_RDONLY) == -1);
    assert(try_serve("/private/tmp/Integration/settings-bridge.json", O_RDONLY) == -1);
    assert(try_serve("/mock/steamui/chunk.js", O_WRONLY) == -1);
    assert(try_serve("/mock/steamui/chunk.js", O_RDONLY | O_CREAT) == -1);
    assert(enabled_reads == 0);
    assert(try_serve("/mock/steamui/chunk.js", O_RDONLY) == -1);
    assert(enabled_reads == 1);
    assert(!np_webpatch_should_patch("/mock/steamui/localization/foo.js"));
    assert(!np_webpatch_should_patch("/mock/other/chunk.js"));
    puts("webpatch guard: PASS; own metadata does not reenter enabled guard; writes untouched");
    return 0;
}
