# Third-party sources

The first native integration and the retained overlay shim derive from [NotProton](https://github.com/NotProtonNot/NotProton) v1.1.0 at commit [05a27874798ffbffb8e64a37595bde6f16d5320a](https://github.com/NotProtonNot/NotProton/commit/05a27874798ffbffb8e64a37595bde6f16d5320a). The project retains its GPLv3 license in [LICENSE](LICENSE), original source notices and [upstream licensing notice](licenses/NotProton-NOTICE).

The native client uses [NotProton v1.3.1](https://github.com/NotProtonNot/NotProton/tree/bbcf0fd9a6cc5474f9fb9659e8045f3d209eef27) for WebUI routes, client recognition, shared utilities and compatibility manager initialization. The settings panel adapts the active tool query for Hedera. The offline platform check uses the appinfo reader from the same revision. The external connection, the settings service and the Wine bridge keep their existing contracts.

The overlay shim also includes the upstream pipeline ownership fix from commit
[f5a871a329bba165cf41b3f5e7b105b3c0cab7ba](https://github.com/NotProtonNot/NotProton/commit/f5a871a329bba165cf41b3f5e7b105b3c0cab7ba).
Its ownership regression tests come from `overlay-shim/tests` at upstream
commit `279167917dc6d0a84fb0305b0c88b11603c4bf92`. They retain the project's
original GPLv3 license. WineForge's process/backend and late-install gates remain.

Dobby is a separate pinned build dependency at commit `5dfc8546954ce3b3198132ab13fddb89ee92cdd7`. Its Apache 2.0 license is retained in [licenses/Dobby-LICENSE](licenses/Dobby-LICENSE). The dependency script fetches that exact revision.

The vendored cJSON source retains its MIT copyright notice. Its license is also copied to [licenses/cJSON-LICENSE](licenses/cJSON-LICENSE).

The Wine loader bridge, Valve lsteamclient and Windows Steam helper belong to the separate WineForge source project. Their original per-component licenses remain there. They are not relicensed by this repository.

The upstream NotProton notice describes components of the original application that are not included here. This project does not include its app bundle, Sparkle updater or Valve Steam client binaries.
