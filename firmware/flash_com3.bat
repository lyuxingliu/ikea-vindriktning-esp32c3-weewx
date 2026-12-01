@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion
set PORT=COM3
set BIN=build\vindriktning_weewx.ino.merged.bin

echo ============================================================
echo  IKEA VINDRIKTNING SuperMini ESP32-C3 Firmware Flasher
echo  Target Port: %PORT%
echo ============================================================
echo.

if not exist "%BIN%" (
  echo [ERROR] 找不到合併燒錄檔: %BIN%
  echo 請確認您在 firmware\ 目錄下執行此腳本。
  pause
  exit /b 1
)

set ESPTOOL=
where esptool >nul 2>&1
if %ERRORLEVEL%==0 (
  set ESPTOOL=esptool
  goto :do_flash
)

set PYCMD=
where python >nul 2>&1 && set PYCMD=python
if "%PYCMD%"=="" (
  where py >nul 2>&1 && set PYCMD=py -3
)

if not "%PYCMD%"=="" (
  %PYCMD% -m esptool version >nul 2>&1
  if %ERRORLEVEL%==0 (
    set ESPTOOL=%PYCMD% -m esptool
    goto :do_flash
  )
  echo [INFO] 偵測到 Python，但尚未安裝 esptool。
  set /p INST_ESP="是否立即自動安裝 esptool？(Y/N): "
  if /i "!INST_ESP!"=="Y" (
    %PYCMD% -m pip install --user esptool
    if !ERRORLEVEL!==0 (
      set ESPTOOL=%PYCMD% -m esptool
      goto :do_flash
    )
  )
  goto :offer_web_flasher
)

echo [WARN] 系統尚未安裝 Python 與 pip，無法執行 esptool。
echo.
echo 您有以下兩種安裝／燒錄方式：
echo   方式 1：使用 winget 自動安裝 Python 3.12（指令：winget install -e --id Python.Python.3.12）
echo   方式 2：免安裝 Python，直接使用 Chrome / Edge 開啟 Espressif 官方網頁燒錄工具：
echo           https://espressif.github.io/esptool-js/
echo           (連接 %PORT%，位址填 0x0，選擇 %BIN%)
echo.
set /p AUTO_PY="是否嘗試透過 winget 自動安裝 Python 3.12？(Y/N): "
if /i "!AUTO_PY!"=="Y" (
  where winget >nul 2>&1
  if !ERRORLEVEL!==0 (
    echo [INFO] 正在透過 winget 安裝 Python 3.12...
    winget install -e --id Python.Python.3.12 --accept-source-agreements --accept-package-agreements
    if !ERRORLEVEL!==0 (
      echo.
      echo [OK] Python 3.12 安裝完成！
      echo 請「關閉此視窗並重新雙擊 flash_com3.bat」以載入新的環境變數並完成燒錄。
      pause
      exit /b 0
    ) else (
      echo [ERROR] winget 自動安裝失敗，請改由 Microsoft Store 或 https://www.python.org/downloads/ 安裝。
    )
  ) else (
    echo [ERROR] 此電腦未安裝 winget，請前往 https://www.python.org/downloads/ 安裝 Python（安裝時請勾選 Add Python to PATH）。
  )
)

:offer_web_flasher
echo.
set /p OPEN_WEB="是否立即用瀏覽器開啟免安裝網頁燒錄工具 (esptool-js)？(Y/N): "
if /i "!OPEN_WEB!"=="Y" (
  start "" "https://espressif.github.io/esptool-js/"
  echo [INFO] 已開啟網頁工具：請連接 %PORT%，位址填 0x0，選擇 %CD%\%BIN% 後點 Program。
)
pause
exit /b 1

:do_flash
echo [INFO] 正在燒錄 %BIN% 至 %PORT% (位址 0x0)...
echo [TIP]  若連線失敗：請按住板子上的 BOOT 鍵 -> 按一下 RST 鍵 -> 放開 BOOT 鍵後重試。
%ESPTOOL% --chip esp32c3 --port %PORT% --baud 460800 --before default_reset --after hard_reset write_flash -z --flash_mode dio --flash_freq 80m --flash_size 4MB 0x0 "%BIN%"

if %ERRORLEVEL%==0 (
  echo.
  echo [OK] 燒錄成功！請按一下 ESP32-C3 上的 RST 鍵（或重新插拔 USB）啟動裝置。
) else (
  echo.
  echo [ERROR] 燒錄失敗，請確認 %PORT% 連接埠與 USB 資料線是否正常。
)
pause
