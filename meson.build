project('ballpaper', ['c', 'cpp'], version: '0.1.0', meson_version: '>=1.1',
  default_options: ['cpp_std=c++23', 'warning_level=2'])
add_project_arguments('-Wno-missing-field-initializers', language: 'cpp')
add_project_arguments('-DBALLPAPER_INSTALL_ASSETS="' + (get_option('prefix') / get_option('datadir') / 'ballpaper/assets') + '"', language: 'cpp')
add_project_arguments('-DBALLPAPER_INSTALL_TRANSITIONS="' + (get_option('prefix') / get_option('datadir') / 'ballpaper/transitions') + '"', language: 'cpp')

noctalia_ui_stb_includes = []
if not meson.get_compiler('c').has_header('stb/stb_image_resize2.h')
  noctalia_ui_stb_includes = [include_directories('vendor/compat')]
endif
subdir('vendor/noctalia-ui')
scanner = find_program('wayland-scanner')
layer_xml = files('data/wlr-layer-shell-unstable-v1.xml')
layer_h = custom_target('layer-shell-header', input: layer_xml,
  output: 'wlr-layer-shell-client-protocol.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
layer_c = custom_target('layer-shell-code', input: layer_xml,
  output: 'wlr-layer-shell-protocol.c', depends: layer_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

protocols = dependency('wayland-protocols', version: '>=1.31')
blur_xml = protocols.get_variable(pkgconfig: 'pkgdatadir') / 'staging/ext-background-effect/ext-background-effect-v1.xml'
if not import('fs').is_file(blur_xml)
  blur_xml = files('data/ext-background-effect-v1.xml')
endif
blur_h = custom_target('background-effect-header', input: blur_xml, output: 'ext-background-effect-client.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
blur_c = custom_target('background-effect-code', input: blur_xml, output: 'ext-background-effect-code.c', depends: blur_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

common_deps = [dependency('nlohmann_json'), dependency('tomlplusplus'), dependency('threads'), dependency('libcurl')]
common = static_library('ballpaper-common', 'src/model.cpp', 'src/ipc.cpp', 'src/process.cpp', 'src/theme.cpp', 'src/theme_targets.cpp', 'src/noctalia_favorites.cpp', 'src/image_adjustments.cpp', 'src/app_palette.cpp', 'src/colour_picker.cpp', 'src/layer_config.cpp', 'src/appearance.cpp', 'src/buckets.cpp', 'src/workspaces.cpp', 'src/transition_config.cpp', 'src/effect_library.cpp', 'src/online.cpp',
  dependencies: common_deps, include_directories: include_directories('src'))
common_dep = declare_dependency(link_with: common, dependencies: common_deps,
  include_directories: include_directories('src'))
studio_sources = files('data/transitions/studio/common.glsl', 'data/transitions/studio/environment.glsl',
  'data/transitions/studio/world.glsl', 'data/transitions/studio/sunlit_arcade.glsl',
  'data/transitions/studio/slat_turn.glsl', 'data/transitions/studio/photo_cutout.glsl')
studio_header = custom_target('studio-shaders', input: studio_sources, output: 'studio_shaders.h',
  command: [find_program('python3'), files('scripts/embed_shaders.py'), '@OUTPUT@', '@INPUT@'])
community_sources = files(
  'data/transitions/community/arcane-anomaly.glsl',
  'data/transitions/community/blood-sweep.glsl',
  'data/transitions/community/fractal-iris.glsl',
  'data/transitions/community/ghostly-tear.glsl',
  'data/transitions/community/rangoli-iris.glsl',
  'data/transitions/community/vampire-blood-wash.glsl',
  'data/transitions/community/vine-plait.glsl',
  'data/transitions/community/witching-hour.glsl',
  'data/transitions/community/workspace-burn.glsl',
  'data/transitions/community/workspace-crt-scanline.glsl',
  'data/transitions/community/workspace-dust-cloud.glsl',
  'data/transitions/community/workspace-glitch-phase.glsl',
  'data/transitions/community/workspace-iris.glsl',
  'data/transitions/community/workspace-melt.glsl',
  'data/transitions/community/workspace-noctalia-wave.glsl',
  'data/transitions/community/workspace-sand-collapse.glsl',
  'data/transitions/community/workspace-shatter.glsl',
  'data/transitions/community/workspace-tile-gravity.glsl',
  'data/transitions/community/workspace-transation-vhs-ripple.glsl',
  'data/transitions/community/workspace-transporter.glsl',
  'data/transitions/community/workspace-venetian-blinds.glsl',
  'data/transitions/community/workspace-wipe.glsl')
community_header = custom_target('community-shaders', input: community_sources, output: 'community_shaders.h',
  command: [find_program('python3'), files('scripts/embed_shaders.py'), '@OUTPUT@', '@INPUT@'])
native = static_library('ballpaper-native', 'src/runtime.cpp', 'src/decoder.cpp', 'src/desktop_launcher.cpp', 'src/transition.cpp', 'src/custom_transition.cpp', 'src/studio_transition.cpp', studio_header, 'src/community_transition.cpp', community_header,
  dependencies: [noctalia_ui_dep, dependency('libwebp'), common_dep])
native_dep = declare_dependency(link_with: native,
  dependencies: [noctalia_ui_dep, dependency('libwebp'), common_dep])

executable('ballpaper', ['src/picker.cpp', 'src/file_chooser.cpp', 'src/layout_editor.cpp', 'src/gallery.cpp', 'src/gallery_layout.cpp', 'src/glass.cpp', 'src/compositor_blur.cpp', blur_h, blur_c, 'src/slices.cpp', 'src/slice_node.cpp', 'src/background.cpp', layer_h, layer_c], dependencies: native_dep, install: true)
executable('ballpaperd', ['src/daemon.cpp', 'src/background.cpp', 'src/video.cpp', layer_h, layer_c],
  dependencies: native_dep, install: true)
executable('ballpaperctl', 'src/control.cpp', dependencies: common_dep, install: true)
executable('ballpaper-helper', 'src/helper.cpp', install: true)
foreach alias : [['papers', 'ballpaper'], ['papersctl', 'ballpaperctl'], ['papersd', 'ballpaperd']]
  install_symlink(alias[0], pointing_to: alias[1], install_dir: get_option('bindir'))
endforeach
test('model-and-ipc', executable('model-test', 'tests/model_test.cpp', dependencies: common_dep))
test('raster-decoder', executable('decoder-test', 'tests/decoder_test.cpp', dependencies: native_dep))
test('helpers-palettes-providers', executable('core-test', 'tests/core_test.cpp', dependencies: common_dep))
test('theme-targets', executable('theme-targets-test', 'tests/theme_targets_test.cpp', dependencies: common_dep))
test('noctalia-favorites', executable('noctalia-favorites-test', 'tests/noctalia_favorites_test.cpp', dependencies: common_dep))
test('image-adjustments', executable('image-adjustments-test', 'tests/image_adjustments_test.cpp', dependencies: common_dep))
test('appearance', executable('appearance-test', 'tests/appearance_test.cpp', dependencies: native_dep))
test('app-palette', executable('app-palette-test', 'tests/app_palette_test.cpp', dependencies: common_dep))
test('transition-configuration', executable('transition-config-test', 'tests/transition_config_test.cpp', dependencies: common_dep))
test('gallery-layout', executable('gallery-layout-test', 'tests/gallery_layout_test.cpp', 'src/gallery_layout.cpp', include_directories: include_directories('src')))
test('carousel-motion', executable('carousel-test', 'tests/carousel_test.cpp', dependencies: common_dep))
test('layer-configuration', executable('layer-config-test', 'tests/layer_config_test.cpp', dependencies: common_dep))
pointer_xml = files('tests/wlr-virtual-pointer-unstable-v1.xml')
pointer_h = custom_target('virtual-pointer-header', input: pointer_xml, output: 'virtual-pointer-client.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
pointer_c = custom_target('virtual-pointer-code', input: pointer_xml, output: 'virtual-pointer-code.c', depends: pointer_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
executable('pointer-test-driver', ['tests/pointer_driver.cpp', pointer_h, pointer_c], dependencies: dependency('wayland-client'))
install_data('data/ballpaper.desktop', install_dir: get_option('datadir') / 'applications')
install_data('data/ballpaper.svg', install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps')
install_subdir('vendor/noctalia-ui/assets', install_dir: get_option('datadir') / 'ballpaper')
install_data('README.md', 'THIRD_PARTY.md', install_dir: get_option('datadir') / 'doc/ballpaper')
install_data('LICENSE', 'data/wlr-layer-shell-LICENSE', 'data/notaker-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/noctalia-ui/LICENSE', rename: 'noctalia-ui-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')
install_data('vendor/compat/stb-LICENSE', 'data/ext-background-effect-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')

install_subdir('data/umbriel', install_dir: get_option('datadir') / 'ballpaper')
install_subdir('data/transitions', install_dir: get_option('datadir') / 'ballpaper')
install_data('data/transitions/studio/SKWD-LICENSE', 'data/transitions/studio/THREE-LICENSE', install_dir: get_option('datadir') / 'licenses/ballpaper')

install_subdir('data/previews', install_dir: get_option('datadir') / 'ballpaper')
install_subdir('data/logos', install_dir: get_option('datadir') / 'ballpaper')

test('effect-library', executable('effect-library-test', 'tests/effect_library_test.cpp', dependencies: common_dep))
test('colour-picker', executable('colour-picker-test', 'tests/colour_picker_test.cpp', dependencies: common_dep))
test('layout-editor', executable('layout-editor-test', 'tests/layout_editor_test.cpp', 'src/layout_editor.cpp', 'src/gallery_layout.cpp', dependencies: native_dep))

test('buckets', executable('buckets-test', 'tests/buckets_test.cpp', dependencies: common_dep))
test('native-file-chooser', executable('file-chooser-test', 'tests/file_chooser_test.cpp', 'src/file_chooser.cpp',
  include_directories: include_directories('src'), dependencies: [dependency('gio-2.0'), dependency('threads')]))
