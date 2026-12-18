#!/usr/bin/env python3
"""Exercise the exact CMake option declarations in isolated projects, no SDK."""
import pathlib, subprocess, tempfile
root = pathlib.Path(__file__).resolve().parent.parent
src = (root / 'ports/s31/idf_probe/main/CMakeLists.txt').read_text()
opts = [next(line for line in src.splitlines() if line.startswith('option('+name+' ')) for name in ('MYY_NORMAL_PLAYER','MYY_WAV_ANALOG','MYY_SOURCE_ANALOG','MYY_SOURCE_ANALOG_HIGH')]
with tempfile.TemporaryDirectory() as d:
    p = pathlib.Path(d)
    (p/'CMakeLists.txt').write_text('cmake_minimum_required(VERSION 3.16)\nproject(analog_policy NONE)\n'+'\n'.join(opts)+'\n')
    def check(build, args, expected):
        b=p/build
        subprocess.run(['cmake','-S',str(p),'-B',str(b),*args],check=True,stdout=subprocess.DEVNULL)
        cache=dict(line.split('=',1) for line in (b/'CMakeCache.txt').read_text().splitlines() if line.startswith('MYY_') and ':BOOL=' in line)
        got=tuple(cache[name+':BOOL'] for name in ('MYY_NORMAL_PLAYER','MYY_SOURCE_ANALOG','MYY_SOURCE_ANALOG_HIGH','MYY_WAV_ANALOG'))
        assert got==expected, (args,got,expected)
    check('diag',[],('OFF','OFF','OFF','OFF'))
    check('normal',['-DMYY_NORMAL_PLAYER=ON'],('ON','ON','OFF','OFF'))
    check('off',['-DMYY_NORMAL_PLAYER=ON','-DMYY_SOURCE_ANALOG=OFF'],('ON','OFF','OFF','OFF'))
    check('high',['-DMYY_NORMAL_PLAYER=ON','-DMYY_SOURCE_ANALOG_HIGH=ON'],('ON','ON','ON','OFF'))
    check('diag',['-DMYY_NORMAL_PLAYER=ON'],('ON','OFF','OFF','OFF'))
    check('diag',['-DMYY_SOURCE_ANALOG=ON'],('ON','ON','OFF','OFF'))
print('PASS CMake analog defaults: fresh normal/diagnostic, explicit off, high opt-in, cached off preserved, explicit on')
