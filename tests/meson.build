# The core headers use deprecated GLib types, which the library build reports
test_core = executable('test-core',
  'test-core.c',
  'stubs.c',
  c_args: '-Wno-deprecated-declarations',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

test('core', test_core, args: '--tap', protocol: 'tap')

test_mainloop = executable('test-mainloop',
  'test-mainloop.c',
  'stubs.c',
  c_args: '-Wno-deprecated-declarations',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

test('mainloop', test_mainloop, args: '--tap', protocol: 'tap')

test_commands = executable('test-commands',
  'test-commands.c',
  '../src/commands.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps + gio_dep)

test('commands', test_commands, args: '--tap', protocol: 'tap')
