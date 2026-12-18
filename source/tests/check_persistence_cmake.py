#!/usr/bin/env python3
"""Exercise real component CMake via simulated early registration and host configure.
Not an ESP-IDF SDK configure, compile or link."""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
MAIN = ROOT / 'ports/s31/idf_probe/main'
EXPECTED = 'esp_rom;soc;esp_common;esp_psram;spi_flash;efuse;esp_hw_support'

with tempfile.TemporaryDirectory() as td:
    p = pathlib.Path(td)
    # IDF early dependency discovery evaluates the component file in script mode.
    # Return from include at idf_component_register, as in early expansion.
    early = p / 'early.cmake'
    early.write_text('''cmake_minimum_required(VERSION 3.16)
macro(idf_component_register)
  cmake_parse_arguments(R "WHOLE_ARCHIVE" "" "SRCS;INCLUDE_DIRS;PRIV_REQUIRES" ${ARGN})
  if(NOT "${R_PRIV_REQUIRES}" STREQUAL "''' + EXPECTED + '''")
    message(FATAL_ERROR "Early dependencies: ${R_PRIV_REQUIRES}")
  endif()
  return()
endmacro()
include("''' + MAIN.as_posix() + '''/CMakeLists.txt")
''')
    for args in ([], ['-DMYY_NORMAL_PLAYER=ON'], ['-DMYY_PERSIST_FLASH=ON'], ['-DMYY_PERSIST_FLASH=OFF']):
        subprocess.run(['cmake', *args, '-P', str(early)], check=True)
    print('PASS early dependency registration: absent, normal-on, persistence-on, persistence-off')
    # Host configure exercises all actual component conditionals. Stub only
    # SDK registration and target mutations; do not claim SDK header coverage.
    cmake = '''cmake_minimum_required(VERSION 3.16)
project(persist_policy NONE)
set(CONFIG_PARTITION_TABLE_CUSTOM ON)
set(CONFIG_PARTITION_TABLE_CUSTOM_FILENAME partitions.csv)
set(CONFIG_SPI_FLASH_ROM_IMPL OFF)
set(CONFIG_SPI_FLASH_AUTO_SUSPEND OFF)
set(CONFIG_SPI_FLASH_PLACE_FUNCTIONS_IN_IRAM ON)
macro(idf_component_register)
  cmake_parse_arguments(R "WHOLE_ARCHIVE" "" "SRCS;INCLUDE_DIRS;PRIV_REQUIRES" ${ARGN})
  if(NOT "${R_PRIV_REQUIRES}" STREQUAL "''' + EXPECTED + '''")
    message(FATAL_ERROR "Configure dependencies: ${R_PRIV_REQUIRES}")
  endif()
  set(COMPONENT_LIB mock)
endmacro()
function(target_compile_options)
endfunction()
function(target_include_directories)
endfunction()
function(target_sources)
  if("${ARGN}" MATCHES "player_flash[.]c")
    set_property(GLOBAL PROPERTY FLASH_SOURCE ON)
  endif()
endfunction()
function(target_compile_definitions)
  if("${ARGN}" MATCHES "MYY_PERSIST_FLASH=1")
    set_property(GLOBAL PROPERTY FLASH_DEFINE ON)
  endif()
endfunction()
add_subdirectory("''' + MAIN.as_posix() + '''" actual_component)
get_property(S GLOBAL PROPERTY FLASH_SOURCE)
get_property(D GLOBAL PROPERTY FLASH_DEFINE)
if(MYY_PERSIST_FLASH)
  if(NOT S OR NOT D)
    message(FATAL_ERROR "Persistence on without source/definition")
  endif()
else()
  if(S OR D)
    message(FATAL_ERROR "Persistence off but source/definition present")
  endif()
endif()
if(EXPECT_ON AND NOT MYY_PERSIST_FLASH OR NOT EXPECT_ON AND MYY_PERSIST_FLASH)
  message(FATAL_ERROR "Unexpected persistence option ${MYY_PERSIST_FLASH}")
endif()
'''
    (p/'CMakeLists.txt').write_text(cmake)
    cases = [('diagnostic', [], False, True),
             ('normal', ['-DMYY_NORMAL_PLAYER=ON'], True, True),
             ('explicit-on', ['-DMYY_NORMAL_PLAYER=ON','-DMYY_PERSIST_FLASH=ON'], True, True),
             ('explicit-off', ['-DMYY_NORMAL_PLAYER=ON','-DMYY_PERSIST_FLASH=OFF'], False, True),
             ('invalid', ['-DMYY_PERSIST_FLASH=ON'], True, False),
             ('diagnostic', ['-DMYY_NORMAL_PLAYER=ON'], False, True),
             ('diagnostic', ['-DMYY_PERSIST_FLASH=ON'], True, True)]
    for name, args, on, valid in cases:
        r = subprocess.run(['cmake','-S',str(p),'-B',str(p/name),f'-DEXPECT_ON={"ON" if on else "OFF"}',*args], capture_output=True, text=True)
        if valid:
            assert r.returncode == 0, r.stdout+r.stderr
        else:
            assert r.returncode != 0 and 'MYY_PERSIST_FLASH requires normal player' in r.stderr, r.stdout+r.stderr
        print('PASS host configure',name,args, 'ON' if on else 'OFF', 'accepted' if valid else 'rejected as required')
print('PASS persistence CMake regression (simulated discovery and host configure, no SDK)')
