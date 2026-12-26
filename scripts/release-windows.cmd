@echo off
rem SPDX-License-Identifier: GPL-3.0-only
setlocal
py -3 -X utf8 "%~dp0release-windows.py" --publish %*
exit /b %ERRORLEVEL%
