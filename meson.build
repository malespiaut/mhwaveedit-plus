project('mhwaveedit', 'c',
  version: '1.4.25pre',
  license: 'GPL-2.0-or-later',
  meson_version: '>= 0.62',
  default_options: ['c_std=gnu17', 'buildtype=debugoptimized', 'warning_level=0'])

cc = meson.get_compiler('c')
conf = configuration_data()

conf.set_quoted('PACKAGE', 'mhWaveEdit')
conf.set_quoted('VERSION', meson.project_version())
conf.set_quoted('LOCALEDIR', get_option('prefix') / get_option('localedir'))
conf.set_quoted('DEFAULT_DRIVER', get_option('default_driver'))
conf.set_quoted('DEFAULT_LADSPA_PATH', get_option('default_ladspa_path'))
conf.set_quoted('DEFAULT_MIXERAPP', get_option('default_mixerapp'))
conf.set('USE_DOUBLE_SAMPLES', get_option('double_samples'))
if get_option('build_date') != ''
  conf.set_quoted('FIXED_DATE', get_option('build_date'))
endif
if get_option('build_time') != ''
  conf.set_quoted('FIXED_TIME', get_option('build_time'))
endif

# Libraries

m_dep = cc.find_library('m', required: false)
sndfile_dep = dependency('sndfile', required: get_option('libsndfile'))
samplerate_dep = dependency('samplerate', required: get_option('libsamplerate'))
dl_dep = dependency('dl', required: get_option('ladspa'))
deps = [
  dependency('gtk+-2.0', version: '>= 2.24'),
  # Not needed by the app itself, but needed for some aRts versions.
  dependency('gthread-2.0'),
  m_dep, sndfile_dep, samplerate_dep, dl_dep,
]
if get_option('nls')
  deps += dependency('intl')
  conf.set('ENABLE_NLS', 1)
endif
conf.set('HAVE_GTHREAD', true)
conf.set('HAVE_LIBSNDFILE', sndfile_dep.found())
conf.set('HAVE_LIBSAMPLERATE', samplerate_dep.found())
conf.set('HAVE_LADSPA', dl_dep.found())
conf.set('HAVE_SYS_LADSPA_H', cc.has_header('ladspa.h'))

# Sound drivers

alsa_dep = dependency('alsa', required: get_option('alsa'))
jack_dep = dependency('jack', version: '>= 0.98.0', required: get_option('jack'))
pulse_dep = dependency('libpulse', version: '>= 0.9.10', required: get_option('pulse'))
sdl_dep = dependency('sdl', version: '>= 1.2.3', required: get_option('sdl'))
esound_dep = dependency('esound', version: '>= 0.2.0', required: get_option('esound'))
deps += [alsa_dep, jack_dep, pulse_dep, sdl_dep, esound_dep]

portaudio_dep = cc.find_library('portaudio', has_headers: 'portaudio.h',
  required: get_option('portaudio'))
# The driver uses the old v18 API
have_portaudio = portaudio_dep.found() and cc.has_type('PaTimestamp',
  prefix: '#include <portaudio.h>')
if have_portaudio
  deps += [portaudio_dep, dependency('threads')]
elif get_option('portaudio').enabled()
  error('The PortAudio driver needs PortAudio v18')
endif

artsc_config = find_program('artsc-config', required: get_option('arts'))
if artsc_config.found()
  deps += declare_dependency(
    compile_args: run_command(artsc_config, '--cflags', check: true).stdout().split(),
    link_args: run_command(artsc_config, '--libs', check: true).stdout().split())
endif

have_sys_soundcard = cc.has_header('sys/soundcard.h')
have_soundcard = cc.has_header('soundcard.h')
have_oss = not get_option('oss').disabled() and (have_sys_soundcard or have_soundcard)
if have_oss
  # Needed for OSS on OpenBSD
  deps += cc.find_library('ossaudio', required: false)
elif get_option('oss').enabled()
  error('The OSS driver needs sys/soundcard.h or soundcard.h')
endif

have_sun = cc.has_header('sys/audio.h', required: get_option('sun'))

conf.set('HAVE_SYS_SOUNDCARD_H', have_sys_soundcard)
conf.set('HAVE_SOUNDCARD_H', have_soundcard)
conf.set('HAVE_OSS', have_oss)
conf.set('HAVE_ALSALIB', alsa_dep.found())
conf.set('HAVE_JACK', jack_dep.found())
conf.set('HAVE_SUN', have_sun)
conf.set('HAVE_PORTAUDIO', have_portaudio)
conf.set('HAVE_SDL', sdl_dep.found())
conf.set('HAVE_ESOUND', esound_dep.found())
conf.set('HAVE_ARTSC', artsc_config.found())
conf.set('HAVE_PULSEAUDIO', pulse_dep.found())

# System features. Defined to 1 like SDL's headers do, to avoid redefinition warnings.

# Meson itself passes -D_FILE_OFFSET_BITS=64
conf.set('_LARGEFILE_SOURCE', true)
conf.set('SIZEOF_OFF_T', cc.sizeof('off_t', prefix: '#include <sys/types.h>'))

foreach header : ['sched.h', 'sys/time.h', 'sys/types.h', 'time.h']
  if cc.has_header(header)
    conf.set('HAVE_' + header.to_upper().underscorify(), 1)
  endif
endforeach

foreach function : ['ceill', 'fseeko', 'ftello', 'lrint', 'lrintf', 'sched_yield']
  if cc.has_function(function, dependencies: m_dep)
    conf.set('HAVE_' + function.to_upper(), 1)
  endif
endforeach

conf.set('UNSETENV_RETVAL', cc.compiles('''#include <stdlib.h>
  int main(void) { int i; i = unsetenv("dummy"); return i; }''',
  name: 'unsetenv returns a value'))

configure_file(output: 'config.h', configuration: conf)

subdir('docgen')
subdir('src')
if get_option('nls')
  subdir('po')
endif
subdir('share')
install_man('mhwaveedit.1')

summary({
  'libsndfile': sndfile_dep.found(),
  'libsamplerate': samplerate_dep.found(),
  'LADSPA': dl_dep.found(),
  'Translations': get_option('nls'),
  'Double precision samples': get_option('double_samples'),
}, section: 'Features', bool_yn: true)
summary({
  'OSS': have_oss,
  'ALSA': alsa_dep.found(),
  'JACK': jack_dep.found(),
  'Sun': have_sun,
  'PortAudio': have_portaudio,
  'SDL': sdl_dep.found(),
  'EsounD': esound_dep.found(),
  'aRts': artsc_config.found(),
  'PulseAudio': pulse_dep.found(),
  'Default': get_option('default_driver'),
}, section: 'Sound drivers', bool_yn: true)
