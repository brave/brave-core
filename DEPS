use_relative_paths = True

vars = {
  'download_prebuilt_sparkle': True,
  'checkout_dmg_tool': False,
}

deps = {
  "third_party/android_deps/libs/com_android_tools_common": {
    "packages": [
      {
        "package": "chromium/third_party/android_deps/libs/com_android_tools_common",
        "version": "version:2@32.5.0-alpha06.cr2",
      },
    ],
    "condition": "checkout_android",
    "dep_type": "cipd",
  },
  "third_party/android_deps/libs/com_android_tools_layoutlib_layoutlib_api": {
    "packages": [
      {
        "package": "chromium/third_party/android_deps/libs/com_android_tools_layoutlib_layoutlib_api",
        "version": "version:2@32.5.0-alpha06.cr2",
      },
    ],
    "condition": "checkout_android",
    "dep_type": "cipd",
  },
  "third_party/android_deps/libs/com_android_tools_sdk_common": {
    "packages": [
      {
        "package": "chromium/third_party/android_deps/libs/com_android_tools_sdk_common",
        "version": "version:2@32.5.0-alpha06.cr2",
      },
    ],
    "condition": "checkout_android",
    "dep_type": "cipd",
  },
  "third_party/pixz": {
    "packages": [
      {
        "package": "chromiumos/infra/tools/pixz",
        "version": "VE3Jcg6BVel2ylKC8T2H7aQhc7WhUO6_Sz2IkOzhStIC",
      },
    ],
    "condition": 'host_os == "linux" and host_cpu == "x64"',
    "dep_type": "cipd",
  },
  "vendor/omaha": {
    "url": "https://github.com/brave/omaha.git@3c78eb778ac53a2eef1ec3699ec4328f39f7c418",
    "condition": "checkout_win",
  },
  "vendor/sparkle": {
    "url": "https://github.com/brave/Sparkle.git@6e8b614d26f96cf5a146ba005d3429172500a1d7",
    "condition": "checkout_mac",
  },
  "vendor/bat-native-tweetnacl": "https://github.com/brave-intl/bat-native-tweetnacl.git@8b424ccf29957fe01c88c36076fd32006a357887",
  "vendor/gn-project-generators": "https://github.com/brave/gn-project-generators.git@b76e14b162aa0ce40f11920ec94bfc12da29e5d0",
  "vendor/web-discovery-project": "https://github.com/brave/web-discovery-project@a550ae78be8d535ce297d0764732d8e6956343b3",
  "third_party/bip39wally-core-native": "https://github.com/brave-intl/bat-native-bip39wally-core.git@547a7810333d821e29b8f55126aba031aa0d5fcd",
  "third_party/ethash/src": "https://github.com/chfast/ethash.git@e4a15c3d76dc09392c7efd3e30d84ee3b871e9ce",
  "third_party/bitcoin-core/src": "https://github.com/bitcoin/bitcoin.git@8105bce5b384c72cf08b25b7c5343622754e7337", # v25.0
  "third_party/argon2/src": "https://github.com/P-H-C/phc-winner-argon2.git@62358ba2123abd17fccf2a108a301d4b52c01a7c",
  "third_party/libdmg-hfsplus": {
    "url": "https://github.com/fanquake/libdmg-hfsplus.git@1cc791e4173da9cb0b0cc16c5a1aaa25d5eb5efa",
    "condition": 'checkout_mac and host_os != "mac" and checkout_dmg_tool',
  },
  "third_party/reclient_configs/src": "https://github.com/EngFlow/reclient-configs.git@21c8fe69ff771956c179847b8c1d9fd216181967",
  "third_party/playlist_component/src": "https://github.com/brave/playlist-component.git@673d40f017a1559bb685a15cf608ad1d4a94f8fb",
  "third_party/rust/futures_retry/v0_5/crate": "https://github.com/brave-intl/futures-retry.git@2aaaafbc3d394661534d4dbd14159d164243c20e",
  "components/brave_wallet/browser/zcash/rust/librustzcash/src": "https://github.com/brave/librustzcash.git@f01f50d64214278552edbe4a34b9049244ce03c1", # brave_ironwood_support
}

recursedeps = [
  'vendor/omaha'
]

hooks = [
  {
    # Link Brave's checked-in agent skills (agents/skills/) into the Claude Code
    # discovery dir (.claude/skills/) and .agents/skills/ (for agent tools that
    # discover skills there, e.g. Codex) so every developer discovers them with
    # no manual step. Idempotent; the generated links are gitignored. See
    # agents/skills/setup.py.
    'name': 'link_agent_skills',
    'pattern': '.',
    'action': ['python3', 'agents/skills/setup.py', 'link', '-q'],
  },
  {
    'name': 'bootstrap_ios',
    'pattern': '.',
    'condition': 'checkout_ios and host_os == "mac"',
    'action': ['vpython3', 'script/ios_bootstrap.py']
  },
  {
    # Download hermetic xcode for goma
    'name': 'download_hermetic_xcode',
    'pattern': '.',
    'condition': 'checkout_mac or checkout_ios',
    'action': ['vpython3', 'build/mac/download_hermetic_xcode.py'],
  },
  {
    'name': 'configure_reclient',
    'pattern': '.',
    'action': ['python3', 'third_party/reclient_configs/src/configure_reclient.py',
               '--src_dir=..',
               '--custom_py=third_party/reclient_configs/brave_custom/brave_custom.py'],
  },
  {
    'name': 'hardlink_brave_siso_config',
    'pattern': '.',
    'action': [
      'python3', 'build/hardlink_file.py',
      'build/config/siso/brave_siso_config.star',
      '../build/config/siso/brave_siso_config.star'
    ],
  },
  {
    'name': 'download_sparkle',
    'pattern': '.',
    'condition': 'checkout_mac and download_prebuilt_sparkle',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/build/mac_files/sparkle_binaries']
  },
  {
    'name': 'download_omaha4',
    'pattern': '.',
    'condition': 'checkout_mac',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/brave/third_party/updater/mac',
               'src/third_party/updater/chromium_mac_amd64/cipd/BraveUpdater_test.app',
               'src/third_party/updater/chromium_mac_arm64/cipd/BraveUpdater_test.app']
  },
  {
    'name': 'download_omaha3',
    'pattern': '.',
    'condition': 'checkout_win',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/brave/third_party/updater/omaha3']
  },
  {
    # Remove files and directories no longer needed, whose leftover copies
    # would otherwise break things (e.g. the license check).
    'name': 'remove_stale_files',
    'pattern': '.',
    'action': [
        'python3',
        'tools/remove_stale_files.py',
        # cryptography used to be pip-installed and macholib was a DEPS entry.
        # TODO(https://github.com/brave/brave-browser/issues/59301): Remove
        # after M157.
        'third_party/cryptography',
        'third_party/macholib',
    ],
  },
  {
    'name': 'wireguard_nt',
    'pattern': '.',
    'condition': 'checkout_win',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/brave/third_party/brave-vpn-wireguard-nt-dlls']
  },
  {
    'name': 'wireguard_tunnel',
    'pattern': '.',
    'condition': 'checkout_win',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/brave/third_party/brave-vpn-wireguard-tunnel-dlls']
  },
  {
    'name': 'download_wintun',
    'pattern': '.',
    'condition': 'checkout_win',
    'action': ['vpython3', 'build/win/download_wintun.py',
               'wintun/wintun-0.14.1.zip', '//brave/third_party/wintun',
               '07c256185d6ee3652e09fa55c0b673e2624b565e02c4b9091c79ca7d2f24ef51'],
  },
  {
    # Install Web Discovery Project dependencies for Windows, Linux, and macOS
    'name': 'web_discovery_project_npm_deps',
    'pattern': '.',
    'condition': 'checkout_linux or checkout_mac or checkout_win',
    'action': ['vpython3', 'script/web_discovery_project.py', '--install'],
  },
  {
    'name': 'download_opengrep',
    'pattern': '.',
    'action': ['vpython3', 'third_party/opengrep/download_opengrep.py'],
  },
  {
    'name': 'generate_licenses',
    'pattern': '.',
    'action': ['vpython3', 'script/generate_licenses.py'],
  },
  {
    # Overwrite Chromium's LASTCHANGE using the latest Brave version commit.
    'name': 'brave_lastchange',
    'pattern': '.',
    'action': ['python3', '../build/util/lastchange.py',
               '--output', '../build/util/LASTCHANGE',
               '--source-dir', '.',
               '--filter', r'^[0-9]\{{1,\}}\.[0-9]\{{1,\}}\.[0-9]\{{1,\}}$'],
  },
  {
    # Generate //brave/build/version.gni from chrome/VERSION.
    'name': 'brave_version_gni',
    'pattern': '.',
    'action': ['python3', 'build/util/version.py', 'gen', '../chrome/VERSION'],
  },
  {
    # Downloads & overwrites Chromium's swift-format dep on macOS only
    'name': 'download_swift_format',
    'pattern': '.',
    'condition': 'host_os == "mac"',
    'action': ['python3', 'build/apple/download_swift_format.py', '604.0.0', '6a66ac5354f598b8914e613fbb1435dc04c9d34e7d399dcfecc2b3ef17ddc0ba']
  },
  {
    # Chromium_src files require custom formatting to correctly sort includes
    # that reference original files.
    'name': 'generate_chromium_src_clang_format',
    'pattern': '.',
    'action': ['vpython3', 'tools/chromium_src/generate_clang_format.py',
               '../.clang-format', 'chromium_src/.clang-format'],
  },
  {
    # We only need a custom .clang-format in chromium_src. It was previously
    # generated in the root of brave/, so we remove it now. This hook can be
    # removed after 08/2025.
    'name': 'remove_stale_clang_format',
    'pattern': '.',
    'action': ['python3', '../tools/remove_stale_files.py', '.clang-format']
  },
  {
    'name': 'update_midl_files',
    'pattern': '.',
    'condition': 'checkout_win',
    'action': ['python3', 'build/util/update_midl_files.py']
  },
  {
    'name': 'build_libdmg_hfsplus',
    'pattern': '.',
    "condition": 'checkout_mac and host_os != "mac" and checkout_dmg_tool',
    'action': ['build/mac/cross-compile/build-libdmg-hfsplus.py', 'third_party/libdmg-hfsplus']
  },
  {
    'name': 'download_rust_wasm_toolchain',
    'pattern': '.',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/third_party/rust-toolchain']
  },
  {
    'name': 'download_ast_grep',
    'pattern': '.',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/brave/third_party/ast-grep/ast-grep-linux',
               'src/brave/third_party/ast-grep/ast-grep-mac',
               'src/brave/third_party/ast-grep/ast-grep-mac_arm64',
               'src/brave/third_party/ast-grep/ast-grep-win']
  },
  {
    'name': 'download_node',
    'pattern': '.',
    'action': ['vpython3',
               'tools/cr/install_extra_deps.py',
               'sync',
               'src/brave/third_party/node/node-linux-x64',
               'src/brave/third_party/node/node-mac-x64',
               'src/brave/third_party/node/node-mac-arm64',
               'src/brave/third_party/node/node-win-x64']
  },
]

include_rules = [
  "-chrome",
  "-brave",
  "-third_party/rust",

  # Everybody can use some things.
  "+brave/base",
  "+brave/components/brave_domains",
]
