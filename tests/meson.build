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

test_worker = executable('test-worker',
  'test-worker.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

test('worker', test_worker, args: '--tap', protocol: 'tap')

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
  dependencies: core_deps)

test('commands', test_commands, args: '--tap', protocol: 'tap')

test_session = executable('test-session',
  'test-session.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: core_deps,
  link_with: mhwcore)

# ThreadSanitizer makes it much slower
test('session', test_session, args: '--tap', protocol: 'tap', timeout: 300)

if jack_dep.found()
  test_jack = executable('test-jack',
    'test-jack.c',
    'stubs.c',
    include_directories: include_directories('..', '../src'),
    dependencies: [core_deps, jack_dep],
    link_with: mhwcore)

  test('jack', test_jack, args: '--tap', protocol: 'tap')
endif

test_drivers = executable('test-drivers',
  'test-drivers.c',
  'stubs.c',
  include_directories: include_directories('..', '../src'),
  dependencies: [core_deps, alsa_dep, pulse_dep],
  link_with: mhwcore)

test('drivers', test_drivers, args: '--tap', protocol: 'tap')
