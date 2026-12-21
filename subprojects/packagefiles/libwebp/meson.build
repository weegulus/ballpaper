project('ballpaper-webp', 'c', version: '1.6.0')
python = find_program('python3')
cmake = find_program('cmake')
cc = meson.get_compiler('c')
# CMake must build the codec itself: Meson's CMake target importer combines
# per-source SIMD flags and can accidentally compile generic code for AVX2.
source_names = run_command(python, '-c',
  'import pathlib,sys; root=pathlib.Path(sys.argv[1]); print("\\n".join(str(p.relative_to(root)) for p in sorted(root.rglob("*")) if p.is_file() and (p.suffix in (".c", ".h", ".cmake", ".in", ".am") or p.name == "CMakeLists.txt")))',
  meson.current_source_dir(), check: true).stdout().strip().split('\n')
build_args = []
foreach arg : get_option('c_args')
  build_args += ['--c-arg=' + arg]
endforeach
webp_libraries = custom_target('private-webp',
  input: files(source_names) + files('build.py'),
  output: ['libwebp.a', 'libwebpdemux.a', 'libsharpyuv.a'],
  command: [python, files('build.py'), '--cmake', cmake,
    '--source', meson.current_source_dir(), '--output', '@OUTDIR@',
    '--compiler', ';'.join(cc.cmd_array())] + build_args,
  build_by_default: false)
private_args = ['-Wl,--exclude-libs,libwebp.a:libwebpdemux.a:libsharpyuv.a']
webp_dep = declare_dependency(link_with: [webp_libraries[0], webp_libraries[2]],
  include_directories: include_directories('src'),
  dependencies: [dependency('threads'), cc.find_library('m', required: false)],
  link_args: private_args, version: meson.project_version())
webp_demux_dep = declare_dependency(link_with: webp_libraries[1],
  dependencies: webp_dep, version: meson.project_version())
webp_compile_commands = meson.current_build_dir() / 'cmake-build/compile_commands.json'
