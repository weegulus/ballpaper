# All package formats use the same offline source archive and decoder patch.
webp_project = subproject('libwebp')
webp_dep = webp_project.get_variable('webp_dep')
webp_demux_dep = webp_project.get_variable('webp_demux_dep')
meson.override_dependency('libwebp', webp_dep)
meson.override_dependency('libwebpdemux', webp_demux_dep)
