// Hedera Steam Play. Adapted from NotProton v1.3.1, NP_CX_TOOL_QUERY.
// Copyright NotProton contributors. GPL-3.0, see LICENSE and src/NOTICE.
// Observe the existing picker without writing a tool choice or launching an app.
var WFSteamCompat = (() => {
  const name = "wineforge-proton";
  const active = new Map(), platforms = new Map();
  const valid = id => Number.isInteger(id) && id > 0 && id < 2147483648;
  const windowsOnly = list => Array.isArray(list) && list.includes("windows")
    && !list.includes("osx") && !list.includes("macos");

  function details(value) {
    if (valid(value?.unAppID)) platforms.set(value.unAppID, windowsOnly(value.vecPlatforms));
    return value;
  }

  function observe(pair, id) {
    if (!valid(id)) return pair;
    const [state, select] = pair;
    const data = state?.data;
    active.set(id, false);
    if (!state?.isLoading && !state?.isError && !state?.isFetching && Array.isArray(data?.tools)) {
      const current = data.tools.filter(t => t?.is_active === true);
      const choice = data.selected_tool_identifier || data.default_tool_identifier;
      active.set(id, current.length === 1 && current[0].name === name
        && current[0].is_incompatible === false && choice === name);
    }
    // A changed selection is pending until Steam reports its active entry again.
    return [state, (...args) => {
      active.set(id, false);
      return select(...args);
    }];
  }

  function invalid(app, original) {
    if (original !== true) return original;
    try {
      const id = app.appid, local = app.local_per_client_data;
      if (!valid(id) || local?.installed !== true || local !== app.selected_per_client_data
          || local !== app.most_available_per_client_data) return original;
      const store = globalThis.appDetailsStore;
      const detail = store?.GetAppDetails?.(id) ?? store?.m_mapAppData?.get(id)?.details;
      if (detail != null && detail.unAppID !== id) return original;
      if (detail?.strCompatToolName && detail.strCompatToolName !== name) return original;
      const supported = detail?.vecPlatforms != null ? windowsOnly(detail.vecPlatforms) : platforms.get(id);
      const selected = active.has(id) ? active.get(id) : detail?.strCompatToolName === name;
      return supported && selected ? false : original;
    } catch { return original; }
  }
  return {details, observe, invalid};
})();
