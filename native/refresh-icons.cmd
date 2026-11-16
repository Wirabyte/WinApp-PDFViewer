@echo off
rem Clears the Windows icon and thumbnail caches so Explorer shows the current W-PDFViewer icon.
rem Explorer (taskbar and desktop) closes for a few seconds and then comes back. Open File Explorer windows are closed.
echo This will restart Windows Explorer to rebuild the icon cache.
pause
taskkill /f /im explorer.exe >nul 2>&1
del /a /f /q "%LocalAppData%\IconCache.db" >nul 2>&1
del /a /f /q "%LocalAppData%\Microsoft\Windows\Explorer\iconcache*.db" >nul 2>&1
del /a /f /q "%LocalAppData%\Microsoft\Windows\Explorer\thumbcache*.db" >nul 2>&1
start explorer.exe
echo Done. Icons will be redrawn as you browse.
pause
