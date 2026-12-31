app_id = 'io.github.malespiaut.mhwaveedit'
datadir = get_option('datadir')

install_data('icons/hicolor/scalable/apps' / app_id + '.svg',
  install_dir: datadir / 'icons/hicolor/scalable/apps')
install_data('icons/hicolor/symbolic/apps' / app_id + '-symbolic.svg',
  install_dir: datadir / 'icons/hicolor/symbolic/apps')

# Folder: suffix, type for msgfmt, validator and its options
foreach dir, info : {
  'applications': ['.desktop', 'desktop', 'desktop-file-validate', []],
  'metainfo': ['.metainfo.xml', 'xml', 'appstreamcli',
    ['validate', '--no-net', '--explain']],
}
  if get_option('nls')
    merged = import('i18n').merge_file(
      input: dir / app_id + info[0] + '.in',
      output: app_id + info[0],
      type: info[1],
      po_dir: '../po',
      install: true,
      install_dir: datadir / dir)
  else
    merged = configure_file(
      input: dir / app_id + info[0] + '.in',
      output: app_id + info[0],
      copy: true,
      install_dir: datadir / dir)
  endif

  validator = find_program(info[2], required: false)
  if validator.found()
    test(info[2], validator, args: info[3] + [merged])
  else
    # 77 means skipped
    test(info[2], find_program('sh'), args: ['-c', 'exit 77'])
  endif
endforeach

# Installing would fail without these programs
import('gnome').post_install(
  gtk_update_icon_cache:
    find_program('gtk4-update-icon-cache', required: false).found(),
  update_desktop_database:
    find_program('update-desktop-database', required: false).found())
