# All package formats use the same offline source archive and decoder patch.
webp_options = import('cmake').subproject_options()
webp_options.add_cmake_defines({
  'BUILD_SHARED_LIBS': false,
  'WEBP_BUILD_ANIM_UTILS': false,
  'WEBP_BUILD_CWEBP': false,
  'WEBP_BUILD_DWEBP': false,
  'WEBP_BUILD_GIF2WEBP': false,
  'WEBP_BUILD_IMG2WEBP': false,
  'WEBP_BUILD_VWEBP': false,
  'WEBP_BUILD_WEBPINFO': false,
  'WEBP_BUILD_LIBWEBPMUX': false,
  'WEBP_BUILD_WEBPMUX': false,
  'WEBP_BUILD_EXTRAS': false,
})
webp_options.set_install(false)
webp_project = import('cmake').subproject('libwebp', options: webp_options)
# Do not interpose on a system libwebp loaded indirectly by e.g. FFmpeg.
# The archive names below are the CMake target names retained by Meson.
webp_private_args = ['-Wl,--exclude-libs,libwebp.a:libwebpdemux.a:libsharpyuv.a']
webp_dep = declare_dependency(dependencies: webp_project.dependency('webp'),
  link_args: webp_private_args, version: '1.6.0')
webp_demux_dep = declare_dependency(dependencies: [webp_project.dependency('webpdemux'), webp_dep],
  link_args: webp_private_args, version: '1.6.0')
meson.override_dependency('libwebp', webp_dep)
meson.override_dependency('libwebpdemux', webp_demux_dep)
