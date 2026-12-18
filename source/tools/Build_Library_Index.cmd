@echo off
setlocal
where py >nul 2>nul
if not errorlevel 1 (
    py -3 "%~dp0build_library_index.py" %*
) else (
    python "%~dp0build_library_index.py" %*
)
pause
