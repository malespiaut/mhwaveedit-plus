test_core = executable('test-core',
  'test-core.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

# ThreadSanitizer makes it much slower
test('core', test_core, args: '--tap', protocol: 'tap', timeout: 300)

test_mainloop = executable('test-mainloop',
  'test-mainloop.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

test('mainloop', test_mainloop, args: '--tap', protocol: 'tap')

test_threads = executable('test-threads',
  'test-threads.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

test('threads', test_threads, args: '--tap', protocol: 'tap')

test_programs = executable('test-programs',
  'test-programs.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

test('programs', test_programs, args: '--tap', protocol: 'tap')

test_commands = executable('test-commands',
  'test-commands.c',
  '../src/commands.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps + gio_dep)

test('commands', test_commands, args: '--tap', protocol: 'tap')

test_session = executable('test-session',
  'test-session.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

# ThreadSanitizer makes it much slower
test('session', test_session, args: '--tap', protocol: 'tap', timeout: 300)
