#!/usr/bin/env python3
"""Generate CMake compile commands with a minimal IDF registration stub.
Checks flag order/isolation, not actual Espressif assembly support.
"""
import json
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
scalar = '-march=rv32imafc_zicsr_zifencei_zaamo_zalrsc'
pie = scalar + '_xesploop_xespv'
with tempfile.TemporaryDirectory() as temp:
    src = Path(temp) / 'src'
    shutil.copytree(root / 'ports', src / 'ports')
    shutil.copytree(root / 'kernel', src / 'kernel')
    shutil.copytree(root / 'graphics', src / 'graphics')
    (src / 'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.16)
project(pie_flags C ASM)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Simulate IDF's default ISA, before the component-specific overrides.
add_compile_options(-march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv)
macro(idf_component_register)
  cmake_parse_arguments(IDF "WHOLE_ARCHIVE" "" "SRCS;INCLUDE_DIRS;PRIV_REQUIRES" ${ARGN})
  set(COMPONENT_LIB test_component)
  add_library(${COMPONENT_LIB} STATIC ${IDF_SRCS})
  target_include_directories(${COMPONENT_LIB} PRIVATE ${IDF_INCLUDE_DIRS})
endmacro()
add_subdirectory(ports/s31/idf_probe/main)
''')
    for enabled, threads in [('ON','ON'), ('OFF','ON'), ('ON','OFF')]:
        build = Path(temp) / f'{enabled}-{threads}'
        subprocess.run(['cmake','-S',str(src),'-B',str(build),f'-DMYY_PIE_PROBE={enabled}',f'-DMYY_THREAD_PROBE={threads}'],check=True,stdout=subprocess.DEVNULL)
        commands = json.loads((build / 'compile_commands.json').read_text())
        seen_pie = False
        for c in commands:
            args = shlex.split(c['command'])
            arch = [a for a in args if a.startswith('-march=')]
            assert '-march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesppie' not in arch, c
            name = Path(c['file']).name
            if name == 'pie_context.S':
                seen_pie = True
                assert arch[-1] == pie, c
            else:
                assert arch[-1] == scalar, c
            assert '-mabi=ilp32f' in args, c
        assert seen_pie == (enabled == threads == 'ON')
        assert any(Path(c['file']).name == 'pie_runtime.c' for c in commands) == seen_pie
        print(f'PASS CMake flags PIE={enabled} THREAD={threads}: {len(commands)} source commands; scalar isolation and last -march verified')
print('NOTE: CMake generation only, no S31 compiler invoked.')
