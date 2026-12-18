// Enables Steam Play in the UI/enables the Compatibility tab in game properties
#include "webpatch.h"
#include "../util/log.h"
#include "settings.h"
#include "settings_panel.h"
#include "compat_selection.h"

#include <stdlib.h>
#include <string.h>

#define NP_C1 "\001"
#define NP_C2 "\002"
#define NP_C3 "\003"
#define NP_C4 "\004"
#define NP_C5 "\005"
#define NP_C6 "\006"
#define NP_C7 "\007"
#define NP_C8 "\010"
#define NP_CAP_MAX 8

// Stands for the name set by np_webpatch_set_fallback_tool.
#define NP_FALLBACK_TOOL "\021"

static _Thread_local char g_fallback_tool[128];

typedef struct {
    const char *find;
    const char *replace;
    int         expect;   // exact occurrence count, else abort
} np_gate_t;

typedef struct { const char *at; size_t len; } np_cap_t;

static int is_ident_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$';
}

static int cap_index(unsigned char c) {
    return (c >= 1 && c <= NP_CAP_MAX) ? c - 1 : -1;
}

void np_webpatch_set_fallback_tool(const char *name) {
    g_fallback_tool[0] = '\0';
    if (!name) return;
    size_t n = strlen(name);
    if (n >= sizeof(g_fallback_tool)) return;
    for (size_t i = 0; i < n; i++)
        if (!is_ident_char((unsigned char)name[i]) && name[i] != '.' && name[i] != '-')
            return;
    memcpy(g_fallback_tool, name, n + 1);
}

static size_t match_at(const char *src, size_t len, size_t pos,
                       const char *find, np_cap_t *caps) {
    for (int i = 0; i < NP_CAP_MAX; i++) { caps[i].at = NULL; caps[i].len = 0; }

    size_t s = pos;
    for (const char *f = find; *f; f++) {
        if (*f == NP_FALLBACK_TOOL[0]) {
            size_t n = strlen(g_fallback_tool);
            if (s + n > len || memcmp(src + s, g_fallback_tool, n) != 0) return 0;
            s += n;
            continue;
        }
        int ci = cap_index((unsigned char)*f);
        if (ci < 0) {
            if (s >= len || src[s] != *f) return 0;
            s++;
            continue;
        }

        size_t run = 0;
        while (s + run < len && is_ident_char((unsigned char)src[s + run])) run++;
        if (run == 0) return 0;

        if (caps[ci].at) {
            if (run != caps[ci].len || memcmp(src + s, caps[ci].at, run) != 0)
                return 0;
        } else {
            caps[ci].at = src + s;
            caps[ci].len = run;
        }
        s += run;
    }
    return s - pos;
}

static size_t count_matches(const char *src, size_t len, const char *find) {
    np_cap_t caps[NP_CAP_MAX];
    size_t n = 0;
    for (size_t i = 0; i < len; ) {
        size_t used = match_at(src, len, i, find, caps);
        if (used) { n++; i += used; } else i++;
    }
    return n;
}

typedef struct { char *buf; size_t len, cap; } np_out_t;

static int out_reserve(np_out_t *o, size_t extra) {
    if (o->len + extra + 1 <= o->cap) return 1;
    size_t want = o->cap ? o->cap : 1024;
    while (want < o->len + extra + 1) want *= 2;
    char *grown = realloc(o->buf, want);
    if (!grown) return 0;
    o->buf = grown;
    o->cap = want;
    return 1;
}

static int out_put(np_out_t *o, const char *p, size_t n) {
    if (!out_reserve(o, n)) return 0;
    memcpy(o->buf + o->len, p, n);
    o->len += n;
    return 1;
}

static int out_settings_panel(np_out_t *out, const char *json) {
    static const char prefix[] = "globalThis.__WineForgeSteamSettingsPanelV1=";
    /* CEF can reuse V8 bytecode for this unchanged URL when source length
     * matches, retaining an old descriptor literal after reinstall. Keep the
     * validated JSON in function source and parse its current text at runtime.
     * Descriptor strings cannot contain a block-comment terminator. */
    static const char data_prefix[] = "(JSON.parse((function(){/*";
    static const char data_suffix[] = "*/}).toString().split(\"/*\")[1].split(\"*/\")[0]));\n";
    return out_put(out, prefix, sizeof(prefix) - 1)
        && out_put(out, WF_SETTINGS_PANEL_JS, strlen(WF_SETTINGS_PANEL_JS))
        && out_put(out, data_prefix, sizeof(data_prefix) - 1)
        && out_put(out, json, strlen(json))
        && out_put(out, data_suffix, sizeof(data_suffix) - 1);
}

static int out_expand(np_out_t *o, const char *replace, const np_cap_t *caps) {
    for (const char *r = replace; *r; r++) {
        if (*r == NP_FALLBACK_TOOL[0]) {
            if (!out_put(o, g_fallback_tool, strlen(g_fallback_tool))) return 0;
            continue;
        }
        int ci = cap_index((unsigned char)*r);
        if (ci < 0) {
            if (!out_put(o, r, 1)) return 0;
        } else {
            if (!caps[ci].at) return 0;
            if (!out_put(o, caps[ci].at, caps[ci].len)) return 0;
        }
    }
    return 1;
}

/* WineForge-Internal: native-steam/shared-game-settings-panel-v1.
 * Steam UI controls send typed profile updates to the app-owned settings service.
 * Old launch options are read only until a confirmed per-game migration.
 */
#define NP_WF_OPTIONS_CSS \
    "\".WFSteamPanel{margin-top:10px;color:#dfe3e6}" \
    ".WFSteamPanel .WFSteamRow{display:flex;align-items:center;justify-content:space-between;" \
    "gap:12px;padding:9px;background:rgba(59,63,72,.5);margin:4px 0;border-radius:3px}" \
    ".WFSteamPanel select,.WFSteamPanel button{color:#dfe3e6;background:#30343b;padding:6px;border:1px solid #535966}" \
    ".WFSteamPanel button{margin-right:8px}.WFSteamPanel p{font-size:12px}" \
    ".WFSteamNoBottomGap{margin-bottom:0}\""

#define NP_WF_OPTIONS_BODY(ARG, RT) \
    ARG "=>{const t=" ARG ".details;let mounted=null;" \
    "if(t.strCompatToolName&&t.strCompatToolName!==\"wineforge-proton\")return null;" \
    "if(t.unAppID<2147483648&&(t.vecPlatforms||[]).includes(\"osx\")&&!t.strCompatToolName)return null;" \
    "return(0," RT ".jsxs)(\"div\",{className:\"WFSteamPanel\",children:[" \
    "(0," RT ".jsx)(\"style\",{children:" NP_WF_OPTIONS_CSS "})," \
    "(0," RT ".jsx)(\"div\",{ref:n=>{const a=globalThis.__WineForgeSteamSettingsPanelV1;" \
    "if(!n){if(mounted)a?.unmount(mounted);return}mounted=n;" \
    "if(!a){n.textContent=\"Hedera settings bridge is unavailable.\";return}" \
    "a.mount(n,{appID:t.unAppID,getLaunchOptions:()=>t.strLaunchOptions||\"\"," \
    "setLaunchOptions:v=>SteamClient.Apps.SetAppLaunchOptions(t.unAppID,v)})}})]})}"

#define NP_WF_OPTIONS_COMPONENT \
    "WFSteamOpts=" NP_WF_OPTIONS_BODY("e", "i") ","

#define NP_WF_OPTIONS_STATEMENT \
    "var WFSteamOpts=" NP_WF_OPTIONS_BODY("np", NP_C3) ";"

static const np_gate_t g_gates_forcetool[] = {
    // SteamPlay settings section
    { "function ue(e){return(0,T.CI)()?",
      "function ue(e){return true?", 1 },
    // AppProperties Compatibility tab (app and non-Steam-shortcut variants)
    { "(0,f.CI)()&&o.push({title:(0,A.we)(\"#AppProperties_CompatibilityPage\")",
      "true&&o.push({title:(0,A.we)(\"#AppProperties_CompatibilityPage\")", 2 },
    // Settings page Compatibility entry, keeping the SteamOS exclusion (!rf())
    { "Compatibility:{visible:t&&(0,f.CI)()&&!(0,f.rf)()",
      "Compatibility:{visible:t&&true&&!(0,f.rf)()", 1 },
    { "return(0,i.jsxs)(i.Fragment,{children:[0!=a.length&&(0,i.jsx)(_r,{label:(0,A.we)"
      "(\"#AppProperties_CompatilibityForceTool\"),checked:g,onChange:C,disabled:!r||0===a.length}),"
      "g&&a.length>0&&(0,i.jsx)(c.m,{strClassName:K().TopGap,rgOptions:d,"
      "selectedOption:t.strCompatToolName,onChange:e=>SteamClient.Apps.SpecifyCompatTool"
      "(t.unAppID,e.data)})]})",
      "return(0,i.jsxs)(i.Fragment,{children:[0!=a.length&&(0,i.jsx)(_r,{label:(0,A.we)"
      "(\"#AppProperties_CompatilibityForceTool\"),checked:g,onChange:C,disabled:!r||0===a.length}),"
      "g&&a.length>0&&(0,i.jsx)(c.m,{strClassName:K().TopGap+\" WFSteamNoBottomGap\",rgOptions:d,"
      "selectedOption:t.strCompatToolName,onChange:e=>SteamClient.Apps.SpecifyCompatTool"
      "(t.unAppID,e.data)})]})", 1 },
    // Compatibility page container
    { "Rt=(0,a.PA)(e=>(0,i.jsxs)(c.nB,{children:[(0,i.jsx)(\"div\",{className:K().HiddenIfNotLast,"
      "children:(0,A.we)(\"#AppProperties_CompatibilityNoOptions\")}),(0,i.jsx)(It,{...e}),"
      "(0,i.jsx)(xt,{...e})]}));",
      NP_WF_OPTIONS_COMPONENT
      "Rt=(0,a.PA)(e=>(0,i.jsxs)(c.nB,{children:[(0,i.jsx)(\"div\",{className:K().HiddenIfNotLast,"
      "children:(0,A.we)(\"#AppProperties_CompatibilityNoOptions\")}),(0,i.jsx)(It,{...e}),"
      "(0,i.jsx)(xt,{...e}),(0,i.jsx)(WFSteamOpts,{...e})]}));", 1 },
    { "get is_invalid_os_type(){return this.most_available_per_client_data.is_invalid_os_type}",
      "get is_invalid_os_type(){return false}", 1 },
    // Reminder banner for 32 bit Mac games
    { "s.is_invalid_os_type&&(0,n.jsx)(U,{})",
      "!s.local_per_client_data?.installed&&"
      "s.most_available_per_client_data?.is_invalid_os_type&&(0,n.jsx)(U,{})", 1 },
    { "(0,h.we)(\"#GameList_Entry_Invalid_OSType2\")",
      "\"Enable Hedera under Properties > Compatibility to install and run "
      "the Windows version.\"", 1 },
};

// Support for new compatibility tab UI in the Steam beta
static const np_gate_t g_gates_selecttool[] = {
    // AppProperties Compatibility tab
    { "(0," NP_C1 ".CI)()&&" NP_C2 ".push({title:(0," NP_C3 ".we)"
      "(\"#AppProperties_CompatibilityPage\")",
      "true&&" NP_C2 ".push({title:(0," NP_C3 ".we)"
      "(\"#AppProperties_CompatibilityPage\")", 2 },
    // Settings page Compatibility entry.
    { "Compatibility:{visible:" NP_C1 "&&(0," NP_C2 ".CI)(),title:",
      "Compatibility:{visible:" NP_C1 "&&true,title:", 1 },
    // Only the per-game inherited row is renamed. The global default picker
    // and the explicit Hedera tool entry keep their Steam semantics.
    { "function g(A){const{label:b,nAppId:f}=A,",
      "function g(A){const{label:b,nAppId:f}=A,", 1 },
    { "const E=d(D.data.default_tool_identifier,D.data);return E?y.unshift({data:\"\",label:(0,i.we)"
      "(\"#Settings_SteamPlay_DefaultToolEntry\",E)})",
      "const E=d(D.data.default_tool_identifier,D.data);return E?y.unshift({data:\"\",label:"
      "f&&D.data.default_tool_identifier===\"" NP_FALLBACK_TOOL "\"?"
      "(0,i.we)(\"#Settings_RemotePlay_HDRMode_Auto\")+\" (Hedera)\":"
      "(0,i.we)(\"#Settings_SteamPlay_DefaultToolEntry\",E)})", 1 },
    { "function " NP_C1 "(" NP_C2 "){return(0," NP_C3 ".jsxs)(" NP_C4 ".XY,{label:(0," NP_C5 ".we)"
      "(\"#Settings_SteamPlay_SteamPlay\"),children:[(0," NP_C3 ".jsx)(" NP_C6 ",{details:" NP_C2 ".details}),"
      "(0," NP_C3 ".jsx)(" NP_C7 ".G,{setting:\"compat_show_all_tools\",label:(0," NP_C5 ".we)"
      "(\"#Settings_SteamPlay_ShowAll\"),feature:" NP_C8 ".OK})]})}",
      NP_WF_OPTIONS_STATEMENT
      "function " NP_C1 "(" NP_C2 "){return(0," NP_C3 ".jsxs)(" NP_C3 ".Fragment,{children:["
      "(0," NP_C3 ".jsxs)(" NP_C4 ".XY,{label:(0," NP_C5 ".we)"
      "(\"#Settings_SteamPlay_SteamPlay\"),children:[(0," NP_C3 ".jsx)(" NP_C6 ",{details:" NP_C2 ".details}),"
      "(0," NP_C3 ".jsx)(" NP_C7 ".G,{setting:\"compat_show_all_tools\",label:(0," NP_C5 ".we)"
      "(\"#Settings_SteamPlay_ShowAll\"),feature:" NP_C8 ".OK})]}),"
      "(0," NP_C3 ".jsx)(WFSteamOpts,{details:" NP_C2 ".details})]})}", 1 },
    { "get is_invalid_os_type(){return this.most_available_per_client_data.is_invalid_os_type}",
      "get is_invalid_os_type(){return false}", 1 },
    // Reminder banner for 32 bit Mac games
    { NP_C1 ".is_invalid_os_type&&(0," NP_C2 ".jsx)(" NP_C3 ",{})",
      "!" NP_C1 ".local_per_client_data?.installed&&"
      NP_C1 ".most_available_per_client_data?.is_invalid_os_type&&"
      "(0," NP_C2 ".jsx)(" NP_C3 ",{})", 1 },
    { "(0," NP_C1 ".we)(\"#GameList_Entry_Invalid_OSType2\")",
      "\"Enable Hedera under Properties > Compatibility to install and run "
      "the Windows version.\"", 1 },
};

/* Per-game tool query and UI layout adapted from NotProton v1.3.1.
 * Keep the picker, its change handler and the original per-client flags.
 * The local decision only applies to the matched per-game layout. */
#define WF_LOCAL_PLATFORM \
    "get is_invalid_os_type(){return WFSteamCompat.invalid(this,this.most_available_per_client_data.is_invalid_os_type)}"

static const np_gate_t g_gates_selecttool_ui[] = {
    { NP_C1 "()&&" NP_C2 ".push({title:" NP_C3 "(`#AppProperties_CompatibilityPage`)",
      "true&&" NP_C2 ".push({title:" NP_C3 "(`#AppProperties_CompatibilityPage`)", 2 },
    { "Compatibility:{visible:" NP_C1 "&&" NP_C2 "(),title:",
      "Compatibility:{visible:" NP_C1 "&&true,title:", 1 },
    { "function " NP_C1 "(" NP_C2 "){let " NP_C3 "=" NP_C2 "?.details?.unAppID;return " NP_C3
      "?(0," NP_C4 ".jsx)(" NP_C5 ",{nAppId:" NP_C3 ",label:" NP_C6
      "(`#AppProperties_Compat_SelectTool`)}):null}", NULL, 1 },
    { "function " NP_C1 "(" NP_C2 "){return(0," NP_C3 ".jsxs)(" NP_C4 ",{label:" NP_C5
      "(`#Settings_SteamPlay_SteamPlay`),children:[(0," NP_C3 ".jsx)(" NP_C6 ",{details:" NP_C2 ".details}),"
      "(0," NP_C3 ".jsx)(" NP_C7 ",{setting:`compat_show_all_tools`,label:" NP_C5
      "(`#Settings_SteamPlay_ShowAll`),feature:7})]})}",
      NP_WF_OPTIONS_STATEMENT
      "function " NP_C1 "(" NP_C2 "){return(0," NP_C3 ".jsxs)(" NP_C3 ".Fragment,{children:["
      "(0," NP_C3 ".jsxs)(" NP_C4 ",{label:" NP_C5
      "(`#Settings_SteamPlay_SteamPlay`),children:[(0," NP_C3 ".jsx)(" NP_C6 ",{details:" NP_C2 ".details}),"
      "(0," NP_C3 ".jsx)(" NP_C7 ",{setting:`compat_show_all_tools`,label:" NP_C5
      "(`#Settings_SteamPlay_ShowAll`),feature:7})]}),"
      "(0," NP_C3 ".jsx)(WFSteamOpts,{details:WFSteamCompat.details(" NP_C2 ".details)})]})}", 1 },
    { "function " NP_C1 "(" NP_C2 "){return(0," NP_C3 ".jsxs)(" NP_C4 ",{label:" NP_C5
      "(`#Settings_SteamPlay_SteamPlay`),children:[(0," NP_C3 ".jsx)(" NP_C6 ",{}),"
      "(0," NP_C3 ".jsx)(" NP_C7 ",{setting:`compat_show_all_tools`,label:" NP_C5
      "(`#Settings_SteamPlay_ShowAll`),feature:7})]})}",
      NULL, 1 },
    { "[" NP_C1 "," NP_C2 "]=" NP_C3 "(" NP_C4 ");if(" NP_C1 ".isLoading||!" NP_C1
      ".data?.tools?.length)return null;",
      "[" NP_C1 "," NP_C2 "]=WFSteamCompat.observe(" NP_C3 "(" NP_C4 ")," NP_C4 ");if(" NP_C1
      ".isLoading||!" NP_C1 ".data?.tools?.length)return null;", 1 },
    { "get is_invalid_os_type(){return this.most_available_per_client_data.is_invalid_os_type}",
      WF_LOCAL_PLATFORM, 1 },
    { NP_C1 ".is_invalid_os_type&&(0," NP_C2 ".jsx)(" NP_C3 ",{})",
      NULL, 1 },
    { NP_C1 "(`#GameList_Entry_Invalid_OSType2`)", NULL, 1 },
};

static const np_gate_t g_fixes[] = {
    { "(\"#AddNonSteam_Filter_Exe_MacOS\"),rFilePatterns:[\"*.app\"]",
      "(\"#AddNonSteam_Filter_Exe_MacOS\"),rFilePatterns:[\"*.app\",\"*.exe\"]", 1 },
    { "{strFileTypeName:\"Image Files (*.tga,*.png)\",rFilePatterns:[\"*.tga\",\"*.png\"]}",
      "{strFileTypeName:\"Image Files (*.tga,*.png,*.exe)\","
      "rFilePatterns:[\"*.tga\",\"*.png\",\"*.exe\"]}", 1 },
    // Makes Steam's default compatibility tool setting work
    { "r=(0,s.q3)(()=>u.rV.settings.bCompatEnabled),a=function(e,t){const[r,i]=n.useState([]);"
      "return n.useEffect(()=>{SteamClient.Apps.GetAvailableCompatTools(e).then(i)},[e,t]),r}"
      "(t.unAppID,r),o=r&&!!t.strCompatToolName&&t.nCompatToolPriority==h.JN,"
      "l=a.length?a[0].strToolName:\"\"",
      "r=(0,s.q3)(()=>u.rV.settings.bCompatEnabled),a=function(e,t){const[r,i]=n.useState([]);"
      "return n.useEffect(()=>{SteamClient.Apps.GetAvailableCompatTools(e).then(i)},[e,t]),r}"
      "(t.unAppID,r),o=r&&!!t.strCompatToolName&&t.nCompatToolPriority==h.JN,"
      "l=a.length?(a.find(e=>e.strToolName===u.rV.settings.strCompatTool)||a[0]).strToolName:\"\"",
      1 },
    // Shows the default tool picker before a default has been saved
    { "return " NP_C1 "?(0," NP_C2 ".jsx)(" NP_C3 ".B,{feature:" NP_C4 ".OK,label:(0," NP_C5 ".we)"
      "(\"#Settings_SteamPlay_DefaultTool\"),rgOptions:" NP_C6 ",disabled:0==" NP_C6 ".length,"
      "selectedOption:" NP_C1 ",",
      "return(" NP_C1 "||" NP_C6 ".some(e=>e.data===\"" NP_FALLBACK_TOOL "\"))?(0," NP_C2 ".jsx)("
      NP_C3 ".B,{feature:" NP_C4 ".OK,label:(0," NP_C5 ".we)"
      "(\"#Settings_SteamPlay_DefaultTool\"),rgOptions:" NP_C6 ",disabled:0==" NP_C6 ".length,"
      "selectedOption:" NP_C1 "||\"" NP_FALLBACK_TOOL "\",",
      1 },
};
#define NP_FIX_COUNT (sizeof(g_fixes) / sizeof(g_fixes[0]))

typedef struct {
    const char     *name;
    const char     *probe;
    const np_gate_t *gates;
    size_t          count;
} np_ui_shape_t;

static const np_ui_shape_t g_shapes[] = {
    { NP_SHAPE_FORCETOOL,  "#AppProperties_CompatilibityForceTool",
      g_gates_forcetool,  sizeof(g_gates_forcetool) / sizeof(g_gates_forcetool[0]) },
    { NP_SHAPE_SELECTTOOL, "\"#AppProperties_Compat_SelectTool\"",
      g_gates_selecttool, sizeof(g_gates_selecttool) / sizeof(g_gates_selecttool[0]) },
    { NP_SHAPE_SELECTTOOL, "`#AppProperties_Compat_SelectTool`",
      g_gates_selecttool_ui, sizeof(g_gates_selecttool_ui) / sizeof(g_gates_selecttool_ui[0]) },
};
#define NP_SHAPE_COUNT (sizeof(g_shapes) / sizeof(g_shapes[0]))

static int has_suffix(const char *s, const char *suf) {
    size_t ls = strlen(s), lf = strlen(suf);
    return ls >= lf && memcmp(s + ls - lf, suf, lf) == 0;
}

static const char *inside_steamui(const char *path) {
    const char *at = strstr(path, "/steamui/");
    if (at)
        return at + sizeof("/steamui/") - 1;
    if (strncmp(path, "steamui/", sizeof("steamui/") - 1) == 0)
        return path + sizeof("steamui/") - 1;
    return NULL;
}

// The compatibility UI has shipped in both chunk~*.js and sp.js.
// np_webpatch_transform rejects scripts without matching anchors.
int np_webpatch_should_patch(const char *path) {
    if (!path || !has_suffix(path, ".js"))
        return 0;

    const char *rest = inside_steamui(path);
    if (!rest)
        return 0;

    return strncmp(rest, "localization/", sizeof("localization/") - 1) != 0
        && strncmp(rest, "libraries/", sizeof("libraries/") - 1) != 0;
}

char *np_webpatch_transform(const uint8_t *src, size_t src_len, size_t *out_len,
                            const char **out_shape) {
    const char *s = (const char *)src;

    if (out_shape)
        *out_shape = NULL;

    const np_ui_shape_t *shape = NULL;
    for (size_t i = 0; i < NP_SHAPE_COUNT; i++) {
        if (count_matches(s, src_len, g_shapes[i].probe) == 0)
            continue;
        if (shape) {
            NP_WARN("webpatch: chunk carries both the '%s' and '%s' compat UI, "
                    "refusing to guess which one renders", shape->name, g_shapes[i].name);
            return NULL;
        }
        shape = &g_shapes[i];
    }
    /* Unrecognized quoting must not fall through to the unrelated fixes. */
    if (!shape && count_matches(s, src_len, "#AppProperties_Compat_SelectTool"))
        return NULL;
    int    fix_on[NP_FIX_COUNT];
    size_t fix_live = 0;
    for (size_t f = 0; f < NP_FIX_COUNT; f++) {
        size_t n = count_matches(s, src_len, g_fixes[f].find);
        fix_on[f] = n == (size_t)g_fixes[f].expect;
        if (fix_on[f]) { fix_live++; continue; }
        if (n)
            NP_WARN("webpatch: fix %zu expected %d occurrence(s), found %zu; "
                    "leaving it alone", f, g_fixes[f].expect, n);
    }

    if (!shape && !fix_live)
        return NULL;   // Not the part carrying the compat UI.

    if (shape) {
        if (out_shape)
            *out_shape = shape->name;

        int drifted = 0;
        for (size_t g = 0; g < shape->count; g++) {
            size_t n = count_matches(s, src_len, shape->gates[g].find);
            if (n != (size_t)shape->gates[g].expect) {
                NP_WARN("webpatch: [%s] gate %zu expected %d occurrence(s), found %zu",
                        shape->name, g, shape->gates[g].expect, n);
                drifted = 1;
            }
        }
        if (drifted) {
            NP_ERR("webpatch: [%s] compat UI left unpatched, a Steam update moved the "
                   "anchors", shape->name);
            return NULL;
        }
    }

    np_out_t out = {0};
    if (shape && shape->gates == g_gates_selecttool_ui &&
        !out_put(&out, WF_COMPAT_SELECTION_JS, strlen(WF_COMPAT_SELECTION_JS))) {
        free(out.buf);
        return NULL;
    }
    /* App descriptor is read only; absence does not produce settings writes. */
    if (shape) {
        char *bridge = wf_settings_bridge_json();
        const char *json = bridge ? bridge : "null";
        int ok = out_settings_panel(&out, json);
        free(bridge);
        if (!ok) { free(out.buf); return NULL; }
    }
    np_cap_t caps[NP_CAP_MAX];
    for (size_t i = 0; i < src_len; ) {
        const np_gate_t *hit = NULL;
        size_t used = 0;
        for (size_t g = 0; shape && g < shape->count; g++) {
            /* Validation-only entries participate in the exact-count checks above. */
            if (!shape->gates[g].replace) continue;
            used = match_at(s, src_len, i, shape->gates[g].find, caps);
            if (used) { hit = &shape->gates[g]; break; }
        }
        for (size_t f = 0; !hit && f < NP_FIX_COUNT; f++) {
            if (!fix_on[f]) continue;
            used = match_at(s, src_len, i, g_fixes[f].find, caps);
            if (used) { hit = &g_fixes[f]; break; }
        }
        int ok = hit ? out_expand(&out, hit->replace, caps)
                     : out_put(&out, s + i, 1);
        if (!ok) { free(out.buf); return NULL; }
        i += hit ? used : 1;
    }

    if (!out_reserve(&out, 0)) { free(out.buf); return NULL; }
    out.buf[out.len] = '\0';
    *out_len = out.len;
    NP_LOG("webpatch: [%s] %zu gates, %zu fixes applied",
           shape ? shape->name : "no compat UI", shape ? shape->count : 0, fix_live);
    return out.buf;
}
