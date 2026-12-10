project('acct', 'c',
  version: '0.1',
  default_options: [ 'b_staticpic=false', 'c_args=-fno-pic', 'optimization=2' ])

# amipicolibc brings picolibc, elf2hunk and the AmigaOS runtime. Its own
# subprojects are promoted by symlink (subprojects/picolibc, elf2hunk):
# meson looks for every subproject in the top-level directory.
apl = subproject('amipicolibc')
picolibc_dep = apl.get_variable('picolibc_dep')
elf2hunk = apl.get_variable('elf2hunk')
amigaos_crt0 = apl.get_variable('amigaos_crt0')
amigaos_inc = apl.get_variable('amigaos_inc')
amigaos_glue = apl.get_variable('amigaos_glue')
amigaos_c_args = apl.get_variable('amigaos_c_args')

python = find_program('python3')

# A 68000 has no 32-bit multiply or divide, so gcc calls libgcc's
# __mulsi3 and friends -- the assembler versions, 68000 instructions only.
libgcc = run_command(meson.get_compiler('c'), '-m68000', '-print-libgcc-file-name',
                     check: true).stdout().strip()

srcs = files(
  'src/main.c', 'src/take.c', 'src/report.c',
  'src/t_beam.c', 'src/t_copper.c', 'src/t_blitter.c', 'src/t_cia.c',
  'src/t_collide.c', 'src/visual.c', 'src/irq.c', 'src/t_irq.c', 'src/t_sprite.c', 'src/t_disk.c', 'src/t_ddf.c', 'src/t_diw.c', 'src/t_aga.c', 'src/trap.c', 'src/lib64.c')

# -m68000 so the one disk runs on every Amiga; -fomit-frame-pointer
# because the library calls need a6.
acct_elf = executable('acct.elf',
  [ amigaos_crt0, srcs ],
  c_args: amigaos_c_args + [ '-m68000', '-fomit-frame-pointer', '-Wall', '-Wextra',
                             '-Wno-unused-parameter' ],
  link_args: [ '-nostdlib', '-r', libgcc ],
  include_directories: amigaos_inc,
  link_with: amigaos_glue,
  dependencies: picolibc_dep)

acct = custom_target('acct',
  output: 'acct',
  input: acct_elf,
  command: [ elf2hunk, '@INPUT@', '@OUTPUT@' ],
  build_by_default: true)

custom_target('acct.adf',
  output: 'acct.adf',
  input: [ acct, 'disk/startup-sequence' ],
  command: [ python, files('tools/mkadf.py'), '@OUTPUT@', 'acct',
             '@INPUT0@=acct', '@INPUT1@=s/startup-sequence' ],
  build_by_default: true)

test('no 68060-unimplemented instructions', find_program('tools/check-060.sh'),
     args: [ acct_elf ])
