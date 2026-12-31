# help.c is generated, so compile everything before running the pot target
import('i18n').gettext('mhwaveedit', args: [
  '--from-code=UTF-8',
  '--directory=' + meson.project_build_root(),
  '--keyword=N_',
  '--keyword=C_:1c,2',
  '--copyright-holder=Magnus Hjorth',
  '--msgid-bugs-address=https://github.com/malespiaut/mhwaveedit-plus/issues',
])

foreach lang : import('fs').read('LINGUAS').split()
  test('po-' + lang, find_program('msgfmt'),
    args: ['--check', '-o', '/dev/null', files(lang + '.po')])
endforeach
