# Ammonite: full-color app icon is Imogene's ammonite PNG set (no scalable SVG,
# so nothing shadows the PNGs). The Devel profile keeps the upstream SVG.
foreach size : ['16x16', '24x24', '32x32', '48x48', '64x64', '128x128', '256x256', '512x512']
  icondir = join_paths('icons', 'hicolor', size, 'apps')
  install_data(
    join_paths(icondir, 'com.webaugur.Ammonite.png'),
    install_dir: join_paths(datadir, icondir),
    rename: '@0@.png'.format(application_id)
  )
endforeach

if profile == 'Devel'
  icondir = join_paths('icons', 'hicolor', 'scalable', 'apps')
  install_data(
    join_paths(icondir, 'org.gnome.NautilusDevel.svg'),
    install_dir: join_paths(datadir, icondir),
    rename: '@0@.svg'.format(application_id)
  )
endif

icondir = join_paths('icons', 'hicolor', 'symbolic', 'apps')

install_data(
  join_paths(icondir, 'org.gnome.Nautilus-symbolic.svg'),
  install_dir: join_paths(datadir, icondir),
  rename: '@0@-symbolic.svg'.format(application_id)
)

po_dir = join_paths(meson.project_source_root(), 'po')

desktop_conf = configuration_data()

desktop_conf.set('icon', application_id)

desktop = i18n.merge_file(
  input: configure_file(
    input: files('com.webaugur.Ammonite.desktop.in.in'),
    output: 'com.webaugur.Ammonite.desktop.in',
    configuration: desktop_conf
  ),
  output: '@0@.desktop'.format(application_id),
  install: true,
  install_dir: desktopdir,
  po_dir: po_dir,
  type: 'desktop'
)

desktop_autorun_software = i18n.merge_file(
  input: 'nautilus-autorun-software.desktop.in',
  output: 'nautilus-autorun-software.desktop',
  install: true,
  install_dir: desktopdir,
  po_dir: po_dir,
  type: 'desktop'
)

appdata_conf = configuration_data()

appdata_conf.set('appid', application_id)

release_version = meson.project_version()
python = find_program('python3', required: false)
if python.found()
  args = '''exec("import re\nprint(re.sub(r'^(.+)(\\.)([a-z]+.*)$', r'\\1~\\3', '@0@'))")'''
  args = args.format(meson.project_version())
  release_version = run_command(python, '-c', args, check: true).stdout().strip()
endif
appdata_conf.set('release-version', release_version)

appdata = i18n.merge_file(
  input: configure_file(
    input: files('com.webaugur.Ammonite.metainfo.xml.in.in'),
    output: 'com.webaugur.Ammonite.metainfo.xml.in',
    configuration: appdata_conf
  ),
  output: '@0@.metainfo.xml'.format(application_id),
  install: true,
  install_dir: join_paths(datadir, 'metainfo'),
  po_dir: po_dir
)

service_conf = configuration_data()
service_conf.set('appid', application_id)
service_conf.set('bindir', join_paths(prefix, bindir))

configure_file(
  input: 'com.webaugur.Ammonite.service.in',
  output: '@0@.service'.format(application_id),
  configuration: service_conf,
  install_dir: servicedir
)

# Ammonite: do NOT install org.freedesktop.FileManager1.service. Stock Nautilus
# owns that name; Ammonite only claims it when AMMONITE_CLAIM_FILEMANAGER1 is set.
configure_file(
  input: 'org.freedesktop.FileManager1.service.in',
  output: 'org.freedesktop.FileManager1.service',
  configuration: service_conf
)

search_provider_conf = configuration_data()

search_provider_conf.set('appid', application_id)
search_provider_conf.set('profile', profile)

configure_file(
  configuration: search_provider_conf,
  input: files('com.webaugur.Ammonite.search-provider.ini.in'),
  # Ammonite: not installed, so GNOME Shell search keeps using stock Nautilus.
  output: '@0@.search-provider.ini'.format(application_id)
)

gnome.compile_schemas(
  build_by_default: true,
  depend_files: 'com.webaugur.ammonite.gschema.xml'
)

install_data(
  'com.webaugur.ammonite.gschema.xml',
  install_dir: join_paths(datadir, 'glib-2.0', 'schemas')
)

# Ammonite defaults for org.gnome.mutter (attach-modal-dialogs=false).
install_data(
  '90_ammonite-mutter.gschema.override',
  install_dir: join_paths(datadir, 'glib-2.0', 'schemas')
)

desktop_file_validate = find_program('desktop-file-validate', required: false)
if desktop_file_validate.found()
  test(
    'validate-desktop',
    desktop_file_validate,
    args: [
      desktop.full_path()
    ],
    depends: [
      desktop,
    ]
  )
  test(
    'validate-desktop-autorun-software',
    desktop_file_validate,
    args: [
      desktop_autorun_software.full_path()
    ],
    depends: [
      desktop_autorun_software,
    ]
  )
endif

appstreamcli = find_program('appstreamcli', required: false)
if appstreamcli.found()
  test(
    'validate-appdata', appstreamcli,
    args: [
      'validate', '--no-net', appdata.full_path()
    ],
    depends: [
      appdata,
    ]
  )
endif

subdir('ontology')

# Ammonite: optional classic GNOME 2 Nautilus folder background pattern pack
# (see data/patterns/README.md). The dialog hides its Patterns section when
# the installed folder is missing or empty.
if get_option('pattern-pack')
  install_data(
    'patterns/README.md',
    'patterns/blue_gray_rough.png',
    'patterns/blue_ridge.png',
    'patterns/blue_type.png',
    'patterns/brushed_metal.png',
    'patterns/burlap.jpg',
    'patterns/camouflage.png',
    'patterns/chalk.jpg',
    'patterns/cork.png',
    'patterns/countertop.png',
    'patterns/dots.png',
    'patterns/fibers.png',
    'patterns/fleur_de_lis.png',
    'patterns/floral.png',
    'patterns/fossil.png',
    'patterns/green_weave.png',
    'patterns/ice.png',
    'patterns/manila_paper.png',
    'patterns/moss_ridge.png',
    'patterns/numbers.png',
    'patterns/ocean_stripes.png',
    'patterns/purple_marble.png',
    'patterns/ridged_paper.png',
    'patterns/rough_paper.png',
    'patterns/sky_ridge.png',
    'patterns/snow_ridge.png',
    'patterns/stucco.jpg',
    'patterns/terracotta.png',
    'patterns/wavy_white.png',
    install_dir: join_paths(datadir, 'ammonite', 'patterns'),
  )
endif

# Ammonite: transporter beam-in sound for the desktop icons (synthesized by
# sounds/synth-transporter-beam.py; see desktop-beam-in-sound).
install_data(
  'sounds/ammonite-transporter-beam.oga',
  install_dir: join_paths(datadir, 'ammonite', 'sounds'),
)
