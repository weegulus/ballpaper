project('ballpaper', ['c', 'cpp'], version: '0.1.0', meson_version: '>=1.1',
  default_options: ['cpp_std=c++23', 'warning_level=2'])
add_project_arguments('-Wno-missing-field-initializers', language: 'cpp')
add_project_arguments('-DBALLPAPER_INSTALL_ASSETS="' + (get_option('prefix') / get_option('datadir') / 'ballpaper/assets') + '"', language: 'cpp')
add_project_arguments('-DBALLPAPER_INSTALL_TRANSITIONS="' + (get_option('prefix') / get_option('datadir') / 'ballpaper/transitions') + '"', language: 'cpp')

asset_paths_config = configuration_data()
asset_paths_config.set_quoted('BALLPAPER_BUILD_SOURCE', meson.project_source_root())
asset_paths_config.set_quoted('BALLPAPER_BUILD_DIRECTORY', meson.project_build_root())
configure_file(output: 'asset_build_paths.h', configuration: asset_paths_config)

subdir('vendor/webp')

noctalia_ui_stb_includes = []
if not meson.get_compiler('c').has_header('stb/stb_image_resize2.h')
  noctalia_ui_stb_includes = [include_directories('vendor/compat')]
endif
subdir('vendor/noctalia-ui')
subdir('vendor/noctalia-theme')
scanner = find_program('wayland-scanner')
layer_xml = files('data/wlr-layer-shell-unstable-v1.xml')
layer_h = custom_target('layer-shell-header', input: layer_xml,
  output: 'wlr-layer-shell-client-protocol.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
layer_c = custom_target('layer-shell-code', input: layer_xml,
  output: 'wlr-layer-shell-protocol.c', depends: layer_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
screencopy_xml = files('data/wlr-screencopy-unstable-v1.xml')
screencopy_h = custom_target('screencopy-header', input: screencopy_xml,
  output: 'screencopy-client.h', command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
screencopy_c = custom_target('screencopy-code', input: screencopy_xml,
  output: 'screencopy-code.c', depends: screencopy_h, command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
screencopy_server_h = custom_target('screencopy-server-header', input: screencopy_xml,
  output: 'screencopy-server.h', command: [scanner, 'server-header', '@INPUT@', '@OUTPUT@'])

protocols = dependency('wayland-protocols', version: '>=1.31')
blur_xml = protocols.get_variable(pkgconfig: 'pkgdatadir') / 'staging/ext-background-effect/ext-background-effect-v1.xml'
if not import('fs').is_file(blur_xml)
  blur_xml = files('data/ext-background-effect-v1.xml')
endif
blur_h = custom_target('background-effect-header', input: blur_xml, output: 'ext-background-effect-client.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
blur_c = custom_target('background-effect-code', input: blur_xml, output: 'ext-background-effect-code.c', depends: blur_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

common_deps = [noctalia_theme_dep, dependency('nlohmann_json'), dependency('tomlplusplus'), dependency('threads'), dependency('libcurl'), dependency('libsecret-1'), dependency('gio-unix-2.0')]
common = static_library('ballpaper-common', 'src/model.cpp', 'src/asset_paths.cpp', 'src/library.cpp', 'src/history.cpp', 'src/event_hooks.cpp', 'src/schedule.cpp', 'src/providers.cpp', 'src/online_sources.cpp', 'src/palette_library.cpp', 'src/playback_policy.cpp', 'src/bucket_loader.cpp', 'src/look_pack.cpp', 'src/ipc.cpp', 'src/process.cpp', 'src/theme.cpp', 'src/theme_model.cpp', 'src/native_theme.cpp', 'src/noctalia_transfer.cpp', 'src/theme_targets.cpp', 'src/noctalia_favorites.cpp', 'src/image_adjustments.cpp', 'src/app_palette.cpp', 'src/colour_picker.cpp', 'src/layer_config.cpp', 'src/appearance.cpp', 'src/buckets.cpp', 'src/workspaces.cpp', 'src/transition_config.cpp', 'src/effect_library.cpp', 'src/online.cpp', 'src/settings.cpp', 'src/wallhaven_api.cpp', 'src/wallhaven_sync.cpp', 'src/wallhaven_storage.cpp', 'src/wallpaper_actions.cpp', 'src/wallhaven_keyring.cpp',
  'src/wallpaper_portal.cpp', 'src/wallpaper_service.cpp', 'src/facets.cpp', 'src/xmp_keywords.cpp',
  dependencies: common_deps, include_directories: include_directories('src', 'vendor/noctalia-theme'))
common_dep = declare_dependency(link_with: common, dependencies: common_deps,
  include_directories: include_directories('src'))
studio_sources = files('data/transitions/studio/common.glsl', 'data/transitions/studio/environment.glsl',
  'data/transitions/studio/world.glsl', 'data/transitions/studio/sunlit_arcade.glsl',
  'data/transitions/studio/slat_turn.glsl', 'data/transitions/studio/photo_cutout.glsl',
  'data/transitions/studio/particle_swarm.glsl', 'data/transitions/studio/particle_vertex.glsl',
  'data/transitions/studio/particle_fragment.glsl')
studio_header = custom_target('studio-shaders', input: studio_sources, output: 'studio_shaders.h',
  command: [find_program('python3'), files('scripts/embed_shaders.py'), '@OUTPUT@', '@INPUT@'])
community_sources = files(
  'data/transitions/community/arcane-anomaly.glsl',
  'data/transitions/community/fractal-iris.glsl',
  'data/transitions/community/ghostly-tear.glsl',
  'data/transitions/community/rangoli-iris.glsl',
  'data/transitions/community/witching-hour.glsl',
  'data/transitions/community/workspace-burn.glsl',
  'data/transitions/community/workspace-crt-scanline.glsl',
  'data/transitions/community/workspace-dust-cloud.glsl',
  'data/transitions/community/workspace-glitch-phase.glsl',
  'data/transitions/community/workspace-iris.glsl',
  'data/transitions/community/workspace-melt.glsl',
  'data/transitions/community/workspace-sand-collapse.glsl',
  'data/transitions/community/workspace-shatter.glsl',
  'data/transitions/community/workspace-tile-gravity.glsl',
  'data/transitions/community/workspace-transation-vhs-ripple.glsl',
  'data/transitions/community/workspace-transporter.glsl',
  'data/transitions/community/workspace-venetian-blinds.glsl')
community_header = custom_target('community-shaders', input: community_sources, output: 'community_shaders.h',
  command: [find_program('python3'), files('scripts/embed_shaders.py'), '@OUTPUT@', '@INPUT@'])
native = static_library('ballpaper-native', 'src/runtime.cpp', 'src/decoder.cpp', 'src/png_codec.cpp', 'src/desktop_thumbnails.cpp', 'src/thumbnail_warmer.cpp', 'src/background_targets.cpp', 'src/background_schedule.cpp', 'src/greeter_publish.cpp', 'src/desktop_launcher.cpp', 'src/transition.cpp', 'src/custom_transition.cpp', 'src/selection_effect.cpp', 'src/studio_transition.cpp', 'src/particle_swarm.cpp', studio_header, 'src/community_transition.cpp', community_header,
  dependencies: [noctalia_ui_dep, dependency('libwebp'), dependency('libturbojpeg', version: '>=2.0'), dependency('libpng'), dependency('zlib'), common_dep])
native_dep = declare_dependency(link_with: native,
  dependencies: [noctalia_ui_dep, dependency('libwebp'), dependency('libturbojpeg', version: '>=2.0'), dependency('libpng'), common_dep])

executable('ballpaper', ['src/picker.cpp', 'src/file_chooser.cpp', 'src/layout_editor.cpp', 'src/gallery.cpp', 'src/gallery_layout.cpp', 'src/glass.cpp', 'src/compositor_blur.cpp', blur_h, blur_c, 'src/slices.cpp', 'src/desktop_capture.cpp', 'src/desktop_frost.cpp', screencopy_h, screencopy_c, 'src/slice_node.cpp', 'src/background.cpp', layer_h, layer_c], dependencies: native_dep, install: true)
media_deps = [dependency('libavformat'), dependency('libavcodec'), dependency('libavutil'), dependency('libswscale'), dependency('libswresample'), dependency('libpulse')]
executable('ballpaperd', ['src/daemon.cpp', 'src/background.cpp', 'src/video.cpp', 'src/media_stream.cpp', 'src/audio_output.cpp', layer_h, layer_c],
  dependencies: [native_dep, media_deps], install: true)
ballpaper_ctl = executable('ballpaperctl', 'src/control.cpp', dependencies: native_dep, install: true)
ballpaper_helper = executable('ballpaper-helper', 'src/helper.cpp', install: true)
test('noctalia-application', find_program('python3'), args: files('tests/noctalia_apply.py'),
  env: ['BALLPAPER_TEST_BIN=' + meson.current_build_dir()], depends: [ballpaper_ctl, ballpaper_helper], timeout: 60)
executable('ballpaper-portal', ['src/portal_main.cpp', 'src/portal_backend.cpp', 'src/portal_preview.cpp'], dependencies: native_dep, install: true)
portal_config = configuration_data()
portal_config.set('BINDIR', get_option('prefix') / get_option('bindir'))
executable('ballpaper-greeter-publish', ['src/greeter_publish_main.cpp', 'src/greeter_publish.cpp'], install: true)
configure_file(input: 'data/dev.ballpaper.greeter.publish.policy.in',
  output: 'dev.ballpaper.greeter.publish.policy', configuration: portal_config,
  install_dir: get_option('datadir') / 'polkit-1/actions')
configure_file(input: 'data/org.freedesktop.impl.portal.desktop.ballpaper.service.in',
  output: 'org.freedesktop.impl.portal.desktop.ballpaper.service', configuration: portal_config,
  install_dir: get_option('datadir') / 'dbus-1/services')
install_data('data/ballpaper.portal', install_dir: get_option('datadir') / 'xdg-desktop-portal/portals')
test('model-and-ipc', executable('model-test', 'tests/model_test.cpp', dependencies: common_dep))
test('settings-migration', executable('settings-test', 'tests/settings_test.cpp', dependencies: common_dep))
test('wallhaven', executable('wallhaven-test', 'tests/wallhaven_test.cpp', dependencies: common_dep))
test('current-wallpaper-actions', executable('wallpaper-actions-test', 'tests/wallpaper_actions_test.cpp', dependencies: common_dep))
test('raster-decoder', executable('decoder-test', 'tests/decoder_test.cpp', dependencies: native_dep))
executable('thumbnail-cache-benchmark', 'tests/thumbnail_benchmark.cpp', dependencies: native_dep, build_by_default: false)
executable('webp-decode-benchmark', 'tests/webp_decode_benchmark.cpp', dependencies: [dependency('libwebp'), dependency('nlohmann_json'), dependency('threads')], build_by_default: false)
# The reference deliberately bypasses the dependency override and links the
# distribution's shared library. Keep the two decoders in separate processes.
webp_pixels = executable('webp-pixels', 'tests/webp_pixels.cpp', dependencies: webp_dep)
webp_reference_libdir = run_command(find_program('pkg-config'), '--variable=libdir', 'libwebp', check: true).stdout().strip()
webp_reference = executable('webp-pixels-reference', 'tests/webp_pixels.cpp',
  dependencies: [meson.get_compiler('cpp').find_library('webp', dirs: webp_reference_libdir, static: false),
    webp_dep.partial_dependency(includes: true, compile_args: true)])
test('webp-pixel-equivalence', find_program('python3'),
  args: files('tests/webp_equivalence.py') + [webp_pixels, webp_reference], timeout: 120)
test('webp-private-linkage', find_program('python3'),
  args: files('scripts/ci/check-webp.py') + [webp_pixels])
test('webp-isa-flags', find_program('python3'),
  args: files('tests/webp_isa_flags.py') + [webp_project.get_variable('webp_compile_commands')],
  depends: webp_pixels)
test('desktop-thumbnails', executable('desktop-thumbnails-test', 'tests/desktop_thumbnails_test.cpp', dependencies: native_dep))
test('thumbnail-warmer', executable('thumbnail-warmer-test', 'tests/thumbnail_warmer_test.cpp', dependencies: native_dep))
test('background-exports', find_program('python3'), args: [files('tests/background_exports.py'), ballpaper_ctl],
  depends: ballpaper_helper, timeout: 120)
test('background-targets', executable('background-targets-test', 'tests/background_targets_test.cpp', dependencies: native_dep), depends: ballpaper_helper)
executable('greeter-accounts-fixture', 'tests/greeter_accounts_fixture.cpp', dependencies: [dependency('gio-2.0'), dependency('threads')])
test('helpers-palettes-providers', executable('core-test', 'tests/core_test.cpp', dependencies: common_dep))
test('theme-targets', executable('theme-targets-test', 'tests/theme_targets_test.cpp', dependencies: common_dep))
test('noctalia-favorites', executable('noctalia-favorites-test', 'tests/noctalia_favorites_test.cpp', dependencies: common_dep))
test('image-adjustments', executable('image-adjustments-test', 'tests/image_adjustments_test.cpp', dependencies: common_dep))
test('appearance', executable('appearance-test', 'tests/appearance_test.cpp', dependencies: native_dep))
test('app-palette', executable('app-palette-test', 'tests/app_palette_test.cpp', dependencies: common_dep))
test('transition-configuration', executable('transition-config-test', 'tests/transition_config_test.cpp', dependencies: common_dep))
test('gallery-layout', executable('gallery-layout-test', 'tests/gallery_layout_test.cpp', 'src/gallery_layout.cpp', include_directories: include_directories('src')))
benchmark('globe-geometry', executable('globe-benchmark', 'tests/globe_benchmark.cpp', 'src/gallery_layout.cpp', include_directories: include_directories('src')))
test('facets', executable('facets-test', 'tests/facets_test.cpp', dependencies: common_dep))
test('carousel-motion', executable('carousel-test', 'tests/carousel_test.cpp', dependencies: common_dep))
test('layer-configuration', executable('layer-config-test', 'tests/layer_config_test.cpp', dependencies: common_dep))
test('desktop-capture', executable('desktop-capture-test', ['tests/desktop_capture_test.cpp', 'src/desktop_capture.cpp', screencopy_h, screencopy_server_h, screencopy_c],
  dependencies: [native_dep, dependency('wayland-server')]))
pointer_xml = files('tests/wlr-virtual-pointer-unstable-v1.xml')
pointer_h = custom_target('virtual-pointer-header', input: pointer_xml, output: 'virtual-pointer-client.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
pointer_c = custom_target('virtual-pointer-code', input: pointer_xml, output: 'virtual-pointer-code.c', depends: pointer_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
executable('pointer-test-driver', ['tests/pointer_driver.cpp', pointer_h, pointer_c], dependencies: dependency('wayland-client'))
install_data('data/ballpaper.desktop', install_dir: get_option('datadir') / 'applications')
install_data('data/ballpaper.svg', install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps')
install_subdir('vendor/noctalia-ui/assets', install_dir: get_option('datadir') / 'ballpaper')
install_data('README.md', 'THIRD_PARTY.md', 'PORTABLE_THEMES.md', install_dir: get_option('datadir') / 'doc/ballpaper')
install_data('docs/backgrounds.md', install_dir: get_option('datadir') / 'doc/ballpaper/docs')
install_data('LICENSE', 'data/wlr-layer-shell-LICENSE', 'data/notaker-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('data/wlr-screencopy-unstable-v1.xml', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/noctalia-ui/LICENSE', rename: 'noctalia-ui-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/compat/stb-LICENSE', 'data/ext-background-effect-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/webp/COPYING', rename: 'libwebp-COPYING', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/webp/PATENTS', rename: 'libwebp-PATENTS', install_dir: get_option('datadir') / 'licenses/ballpaper')

install_subdir('data/umbriel', install_dir: get_option('datadir') / 'ballpaper')
install_subdir('data/transitions', install_dir: get_option('datadir') / 'ballpaper')
install_data('data/transitions/studio/SKWD-LICENSE', 'data/transitions/studio/THREE-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')

install_subdir('data/previews', install_dir: get_option('datadir') / 'ballpaper')
install_subdir('data/logos', install_dir: get_option('datadir') / 'ballpaper')

test('effect-library', executable('effect-library-test', 'tests/effect_library_test.cpp', dependencies: common_dep))
executable('studio-frames', 'tests/studio_frames.cpp', dependencies: native_dep)
test('colour-picker', executable('colour-picker-test', 'tests/colour_picker_test.cpp', dependencies: common_dep))
test('layout-editor', executable('layout-editor-test', 'tests/layout_editor_test.cpp', 'src/layout_editor.cpp', 'src/gallery_layout.cpp', dependencies: native_dep))

test('buckets', executable('buckets-test', 'tests/buckets_test.cpp', dependencies: common_dep))
test('native-file-chooser', executable('file-chooser-test', 'tests/file_chooser_test.cpp', 'src/file_chooser.cpp',
  include_directories: include_directories('src'), dependencies: [dependency('gio-2.0'), dependency('threads')]))
test('wallpaper-portal', executable('wallpaper-portal-test', 'tests/wallpaper_portal_test.cpp', 'src/wallpaper_portal.cpp', 'src/portal_backend.cpp',
  include_directories: include_directories('src'), dependencies: [dependency('gio-unix-2.0'), dependency('threads')]))

test('library-history', executable('library-history-test', 'tests/library_history_test.cpp', dependencies: common_dep))
test('conditional-schedules', executable('schedule-test', 'tests/schedule_test.cpp', dependencies: common_dep))
test('parity-media', executable('parity-media-test', 'tests/parity_media_test.cpp', dependencies: common_dep))
test('workspace-providers', executable('workspace-providers-test', 'tests/workspace_providers_test.cpp', dependencies: common_dep))

test('portable-themes', executable('portable-theme-test', 'tests/portable_theme_test.cpp', dependencies: common_dep), args: [meson.current_source_dir() / 'tests/fixtures/themes'], timeout: 60)

install_data('vendor/noctalia-theme/LICENSE', rename: 'noctalia-theme-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/noctalia-theme/material-color-utilities/LICENSE', rename: 'material-color-utilities-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/noctalia-theme/wuffs/LICENSE-MIT', rename: 'theme-wuffs-LICENSE-MIT', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/noctalia-theme/wuffs/LICENSE-APACHE', rename: 'theme-wuffs-LICENSE-APACHE', install_dir: get_option('datadir') / 'licenses/ballpaper')

test('asset-paths', executable('asset-paths-test', 'tests/asset_paths_test.cpp', dependencies: common_dep))
