gendocs = find_program('gendocs.sh')

readme_docs = files(
  'R00_intro.doc',
  'R01_install.doc',
  'R02_config.doc',
  'R03_start.doc',
)
common_docs = files(
  'D01_view.doc',
  'D02_playing.doc',
  'D03_recording.doc',
  'D04_editing.doc',
  'D05_effects.doc',
  'D06_quality.doc',
  'D07_formats.doc',
  'D08_files.doc',
  'D09_keyboard.doc',
  'D10_bugreport.doc',
  'D11_helpout.doc',
  'D12_contact.doc',
)
# Order matters: help.h refers to pages by index
help_docs = [files('O00_general.doc'), common_docs]

custom_target('README',
  input: [readme_docs, common_docs],
  output: 'README',
  command: [gendocs, 'readme', '@INPUT@'],
  capture: true,
  build_by_default: true)
