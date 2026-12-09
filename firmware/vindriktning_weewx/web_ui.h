#pragma once

#include <Arduino.h>

// ============================================================================
// Embedded Single-Page Web UI (100% Offline, Bilingual zh-Hant / English)
// All dynamic values are rendered using textContent (no innerHTML XSS risk).
// ============================================================================
static const char WEB_UI_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>VINDRIKTNING Air Quality</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--border:#334155;--text:#f1f5f9;--muted:#94a3b8;--accent:#38bdf8;--good:#22c55e;--mod:#eab308;--bad:#ef4444}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--text);line-height:1.5}
.wrap{max-width:760px;margin:0 auto;padding:16px}
.hdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:16px;flex-wrap:wrap;gap:8px}
.hdr h1{font-size:1.25rem;margin:0}
.hdr-right{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.lang-sw{font-size:.85rem;color:var(--muted)}
.lang-sw a{color:var(--accent);text-decoration:none;cursor:pointer;font-weight:600}
.lang-sw a.active{color:var(--text);text-decoration:underline}
.card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:18px;margin-bottom:16px}
.card h2{font-size:1rem;margin:0 0 12px 0;color:var(--accent)}
.hidden{display:none!important}
.pm-box{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:12px}
.pm-val{font-size:3rem;font-weight:700;letter-spacing:-1px}
.pm-unit{font-size:1rem;color:var(--muted);margin-left:4px}
.badge{display:inline-block;padding:4px 12px;border-radius:999px;font-weight:600;font-size:.875rem}
.b-good{background:rgba(34,197,94,.2);color:var(--good)}
.b-mod{background:rgba(234,179,8,.2);color:var(--mod)}
.b-bad{background:rgba(239,68,68,.2);color:var(--bad)}
.b-na{background:rgba(148,163,184,.2);color:var(--muted)}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin-top:12px}
.kv{background:rgba(15,23,42,.6);border:1px solid var(--border);border-radius:8px;padding:10px}
.kv .k{font-size:.75rem;color:var(--muted)}
.kv .v{font-size:.95rem;font-weight:600;word-break:break-all}
label{display:block;font-size:.85rem;color:var(--muted);margin:10px 0 4px}
input,select{width:100%;padding:9px 11px;border-radius:8px;border:1px solid var(--border);background:#0f172a;color:var(--text);font-size:.95rem}
.chk{display:flex;align-items:center;gap:8px;margin:4px 0 8px;color:var(--text);font-size:.92rem;cursor:pointer}
.chk input{width:auto;margin:0;accent-color:var(--accent)}
.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin-top:12px}
button{padding:9px 14px;border-radius:8px;border:0;background:var(--accent);color:#0f172a;font-weight:600;cursor:pointer;font-size:.9rem}
button.sec{background:#334155;color:var(--text)}
button:disabled{opacity:.5;cursor:not-allowed}
.msg{margin-top:10px;padding:10px 12px;border-radius:8px;font-size:.875rem}
.msg-ok{background:rgba(34,197,94,.18);color:#86efac;border:1px solid rgba(34,197,94,.4)}
.msg-err{background:rgba(239,68,68,.18);color:#fca5a5;border:1px solid rgba(239,68,68,.4)}
.msg-warn{background:rgba(234,179,8,.18);color:#fde047;border:1px solid rgba(234,179,8,.4)}
.hint{font-size:.8rem;color:var(--muted);margin-top:8px}
.prog{width:100%;height:10px;background:#0f172a;border:1px solid var(--border);border-radius:999px;overflow:hidden;margin-top:10px}
.prog-bar{height:100%;width:0%;background:var(--accent);transition:width .2s}
</style>
</head>
<body>
<div class="wrap">
  <div class="hdr">
    <h1>IKEA VINDRIKTNING → WeeWX</h1>
    <div class="hdr-right">
      <span class="lang-sw"><a id="langZh" href="#">繁體中文</a> | <a id="langEn" href="#">English</a></span>
      <div id="topActions" class="hidden">
        <button class="sec" id="btnReboot" type="button" data-i18n="reboot">重新啟動</button>
        <button class="sec" id="btnLogout" type="button" data-i18n="logout">登出</button>
      </div>
    </div>
  </div>

  <!-- Login View -->
  <div id="loginView" class="card">
    <h2 data-i18n="loginTitle">系統登入</h2>
    <form id="loginForm">
      <label for="loginUser" data-i18n="username">帳號</label>
      <input id="loginUser" name="username" autocomplete="username" value="admin" required>
      <label for="loginPass" data-i18n="password">密碼</label>
      <input id="loginPass" name="password" type="password" autocomplete="current-password" required>
      <div class="row">
        <button type="submit" data-i18n="loginBtn">登入</button>
      </div>
    </form>
    <div id="loginMsg" class="msg hidden"></div>
    <p class="hint" data-i18n="forgotHint">忘記密碼？按住 ESP32-C3 開發板上的 BOOT 按鈕 5 秒即可重置為預設密碼（按住 10 秒將還原出廠設定）。</p>
  </div>

  <!-- Authenticated App View -->
  <div id="appView" class="hidden">
    <div id="defPassWarn" class="msg msg-warn hidden" data-i18n="defPassWarn">
      目前仍在使用預設密碼，為確保資訊安全，請儘速於下方「修改登入密碼」區塊變更密碼。
    </div>
    <div id="otaWarn" class="msg msg-warn hidden"></div>

    <div class="card">
      <h2 data-i18n="aqTitle">即時空氣品質 (PM2.5)</h2>
      <div class="pm-box">
        <div>
          <span id="pmAvg" class="pm-val">--</span><span class="pm-unit">µg/m³</span>
        </div>
        <span id="pmBadge" class="badge b-na" data-i18n="waitingSensor">等待感測器資料</span>
      </div>
      <div class="grid">
        <div class="kv"><div class="k" data-i18n="kRaw">最新原始值</div><div class="v" id="pmRaw">--</div></div>
        <div class="kv"><div class="k" data-i18n="kSensor">感測器狀態</div><div class="v" id="sensorState">--</div></div>
        <div class="kv"><div class="k" data-i18n="kFrames">有效封包 / 校驗錯誤</div><div class="v" id="frameStats">--</div></div>
        <div class="kv"><div class="k" data-i18n="kWifi">主機 / Wi-Fi / IP</div><div class="v" id="wifiInfo">--</div></div>
        <div class="kv"><div class="k" data-i18n="kWeewx">WeeWX 推送狀態</div><div class="v" id="weewxState">--</div></div>
        <div class="kv"><div class="k" data-i18n="kTuya">Tuya 塗鴉狀態</div><div class="v" id="tuyaState">--</div></div>
        <div class="kv"><div class="k" data-i18n="kSys">韌體版本 / 運行時間</div><div class="v" id="sysInfo">--</div></div>
      </div>
    </div>

    <div class="card">
      <h2 data-i18n="wifiTitle">Wi-Fi 網路設定</h2>
      <div class="row" style="margin-top:0">
        <button class="sec" id="btnScan" type="button" data-i18n="scanWifi">掃描附近 Wi-Fi</button>
      </div>
      <div id="scanWrap" class="hidden">
        <label for="ssidSelect" data-i18n="selectWifi">選擇掃描到的網路</label>
        <select id="ssidSelect"></select>
      </div>
      <form id="wifiForm">
        <label for="wifiSsid">Wi-Fi SSID</label>
        <input id="wifiSsid" name="ssid" maxlength="32" required>
        <label for="wifiPass" data-i18n="wifiPassLbl">Wi-Fi 密碼（留空表示不變更現有密碼）</label>
        <input id="wifiPass" name="password" type="password" maxlength="63" autocomplete="new-password">
        <div class="row">
          <button type="submit" data-i18n="saveWifi">儲存並連線 Wi-Fi</button>
        </div>
      </form>
      <div id="wifiMsg" class="msg hidden"></div>
    </div>

    <div class="card">
      <h2 data-i18n="weewxTitle">WeeWX 伺服器設定</h2>
      <form id="weewxForm">
        <label for="wxHost" data-i18n="wxHostLbl">WeeWX 主機 IP / Hostname</label>
        <input id="wxHost" name="host" maxlength="128" required>
        <label for="wxPort" data-i18n="wxPortLbl">連接埠 (Port)</label>
        <input id="wxPort" name="port" type="number" min="1" max="65535" required>
        <label for="wxPath" data-i18n="wxPathLbl">API 路徑</label>
        <input id="wxPath" name="path" maxlength="128" required>
        <label for="wxToken" data-i18n="wxTokenLbl">API Token (Bearer，留空表示不變更)</label>
        <input id="wxToken" name="token" type="password" maxlength="128" autocomplete="off">
        <label for="wxInterval" data-i18n="wxIntLbl">推送間隔 (秒，10–3600)</label>
        <input id="wxInterval" name="interval" type="number" min="10" max="3600" required>
        <div class="row">
          <button type="submit" data-i18n="saveWeewx">儲存 WeeWX 設定</button>
          <button class="sec" id="btnPushNow" type="button" data-i18n="pushNow">立即推送測試</button>
        </div>
      </form>
      <div id="wxMsg" class="msg hidden"></div>
    </div>

    <div class="card">
      <h2 data-i18n="tuyaTitle">塗鴉雲端設定 (TuyaLink)</h2>
      <form id="tuyaForm">
        <label class="chk">
          <input id="tuyaEnabled" name="enabled" type="checkbox">
          <span data-i18n="tuyaEnableLbl">啟用塗鴉 PM2.5 上報（MQTT over TLS 8883）</span>
        </label>
        <label for="tuyaBroker" data-i18n="tuyaBrokerLbl">塗鴉資料中心 (MQTT Broker)</label>
        <select id="tuyaBroker" name="broker">
          <option value="m1.tuyaus.com">Western America — m1.tuyaus.com</option>
          <option value="m1-ueaz.tuyaus.com">Eastern America — m1-ueaz.tuyaus.com</option>
          <option value="m1.tuyaeu.com">Central Europe — m1.tuyaeu.com</option>
          <option value="m1-weaz.tuyaeu.com">Western Europe — m1-weaz.tuyaeu.com</option>
          <option value="m1.tuyacn.com">China — m1.tuyacn.com</option>
          <option value="m1.tuyain.com">India — m1.tuyain.com</option>
        </select>
        <label for="tuyaDevId" data-i18n="tuyaIdLbl">Device ID（塗鴉裝置 ID）</label>
        <input id="tuyaDevId" name="device_id" maxlength="64" autocomplete="off">
        <label for="tuyaSecret" data-i18n="tuyaSecretLbl">Device Secret（留空表示不變更現有金鑰）</label>
        <input id="tuyaSecret" name="device_secret" type="password" maxlength="64" autocomplete="off">
        <label for="tuyaProp" data-i18n="tuyaPropLbl">PM2.5 屬性識別碼 (Property Code)</label>
        <input id="tuyaProp" name="prop_code" maxlength="64" value="pm25_value" required>
        <label for="tuyaInterval" data-i18n="tuyaIntLbl">上報間隔 (秒，10–3600)</label>
        <input id="tuyaInterval" name="interval" type="number" min="10" max="3600" value="60" required>
        <div class="row">
          <button type="submit" data-i18n="saveTuya">儲存 Tuya 設定</button>
          <button class="sec" id="btnTuyaPush" type="button" data-i18n="tuyaPushNow">立即上報測試</button>
        </div>
      </form>
      <div id="tuyaMsg" class="msg hidden"></div>
      <p class="hint" data-i18n="tuyaHint">請於塗鴉開發者平台（platform.tuya.com）建立 TuyaLink 產品取得 Device ID 與 Device Secret，並在塗鴉智能 / Smart Life App 掃碼綁定。</p>
    </div>

    <div class="card">
      <h2 data-i18n="otaTitle">線上韌體更新 (Web OTA)</h2>
      <div class="grid" style="margin-top:0;margin-bottom:10px">
        <div class="kv"><div class="k" data-i18n="kCurFw">目前韌體版本</div><div class="v" id="otaFwNow">--</div></div>
        <div class="kv"><div class="k" data-i18n="kLatestFw">最新版本狀態</div><div class="v" id="otaCheckState">--</div></div>
      </div>
      <div class="row" style="margin-top:0">
        <button class="sec" id="btnCheckUpdate" type="button" data-i18n="checkUpdate">立即檢查新版韌體</button>
        <button id="btnOneClickOta" class="hidden" type="button">一鍵線上更新 (GitHub)</button>
      </div>
      <p class="hint">
        <span data-i18n="manualOtaPre">手動更新說明：前往 GitHub Releases（</span><a href="https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx/releases/latest" target="_blank" rel="noopener" style="color:var(--accent)">https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx/releases/latest</a><span data-i18n="manualOtaPost">）下載最新版 vindriktning_weewx.ino.bin（請勿下載 merged.bin），再於下方選取檔案上傳。</span>
      </p>
      <form id="otaForm">
        <label for="otaFile" data-i18n="otaFileLbl">選擇韌體檔案（vindriktning_weewx.ino.bin，非 merged.bin）</label>
        <input id="otaFile" type="file" accept=".bin" required>
        <div class="row">
          <button type="submit" id="btnOtaUpload" data-i18n="uploadOta">上傳並更新韌體</button>
        </div>
      </form>
      <div id="otaProgWrap" class="prog hidden"><div id="otaProgBar" class="prog-bar"></div></div>
      <div id="otaMsg" class="msg hidden"></div>
      <p class="hint" data-i18n="otaAutoHint">系統每 6 小時會自動檢查 GitHub Releases 是否有新版韌體。</p>
    </div>

    <div class="card">
      <h2 data-i18n="passTitle">修改登入密碼</h2>
      <form id="passForm">
        <label for="curPass" data-i18n="curPassLbl">目前密碼</label>
        <input id="curPass" name="current_password" type="password" required>
        <label for="newPass" data-i18n="newPassLbl">新密碼（至少 8 碼）</label>
        <input id="newPass" name="new_password" type="password" minlength="8" maxlength="64" required>
        <label for="cfmPass" data-i18n="cfmPassLbl">確認新密碼</label>
        <input id="cfmPass" type="password" minlength="8" maxlength="64" required>
        <div class="row">
          <button type="submit" data-i18n="updatePass">更新密碼</button>
        </div>
      </form>
      <div id="passMsg" class="msg hidden"></div>
    </div>
  </div>
</div>

<script>
(function(){
  const I18N = {
    zh: {
      reboot:'重新啟動', logout:'登出', loginTitle:'系統登入', username:'帳號', password:'密碼', loginBtn:'登入',
      forgotHint:'忘記密碼？按住 ESP32-C3 開發板上的 BOOT 按鈕 5 秒即可重置為預設密碼（按住 10 秒將還原出廠設定）。',
      defPassWarn:'目前仍在使用預設密碼，為確保資訊安全，請儘速於下方「修改登入密碼」區塊變更密碼。',
      aqTitle:'即時空氣品質 (PM2.5)', waitingSensor:'等待感測器資料',
      kRaw:'最新原始值', kSensor:'感測器狀態', kFrames:'有效封包 / 校驗錯誤', kWifi:'主機 / Wi-Fi / IP', kWeewx:'WeeWX 推送狀態', kTuya:'Tuya 塗鴉狀態', kSys:'韌體版本 / 運行時間',
      wifiTitle:'Wi-Fi 網路設定', scanWifi:'掃描附近 Wi-Fi', selectWifi:'選擇掃描到的網路',
      wifiPassLbl:'Wi-Fi 密碼（留空表示不變更現有密碼）', saveWifi:'儲存並連線 Wi-Fi',
      weewxTitle:'WeeWX 伺服器設定', wxHostLbl:'WeeWX 主機 IP / Hostname', wxPortLbl:'連接埠 (Port)',
      wxPathLbl:'API 路徑', wxTokenLbl:'API Token (Bearer，留空表示不變更)', wxIntLbl:'推送間隔 (秒，10–3600)',
      saveWeewx:'儲存 WeeWX 設定', pushNow:'立即推送測試',
      tuyaTitle:'塗鴉雲端設定 (TuyaLink)', tuyaEnableLbl:'啟用塗鴉 PM2.5 上報（MQTT over TLS 8883）',
      tuyaBrokerLbl:'塗鴉資料中心 (MQTT Broker)', tuyaIdLbl:'Device ID（塗鴉裝置 ID）',
      tuyaSecretLbl:'Device Secret（留空表示不變更現有金鑰）', tuyaPropLbl:'PM2.5 屬性識別碼 (Property Code)',
      tuyaIntLbl:'上報間隔 (秒，10–3600)', saveTuya:'儲存 Tuya 設定', tuyaPushNow:'立即上報測試',
      tuyaHint:'請於塗鴉開發者平台（platform.tuya.com）建立 TuyaLink 產品取得 Device ID 與 Device Secret，並在塗鴉智能 / Smart Life App 掃碼綁定。',
      tuyaSecretSaved:'已儲存金鑰（留空保持不變）', tuyaSecretEmpty:'請輸入 Device Secret',
      tuyaDisabled:'未啟用', tuyaNotCfg:'尚未填寫憑證', tuyaNoWifi:'Wi-Fi 未連線', tuyaNtp:'等待 NTP 校時',
      tuyaConnecting:'連線中...', tuyaConnected:'已連線（等待上報）',
      tuyaOk:v=>'已連線 (PM2.5=' + v + ')', tuyaAuthErr:c=>'認證失敗 (rc=' + c + ')',
      tuyaTlsErr:'連線失敗（重試中）', tuyaPubErr:c=>'上報失敗 (code=' + c + ')',
      otaTitle:'線上韌體更新 (Web OTA)', kCurFw:'目前韌體版本', kLatestFw:'最新版本狀態',
      checkUpdate:'立即檢查新版韌體',
      manualOtaPre:'手動更新說明：前往 GitHub Releases（',
      manualOtaPost:'）下載最新版 vindriktning_weewx.ino.bin（請勿下載 merged.bin），再於下方選取檔案上傳。',
      otaFileLbl:'選擇韌體檔案（vindriktning_weewx.ino.bin，非 merged.bin）', uploadOta:'上傳並更新韌體',
      otaAutoHint:'系統每 6 小時會自動檢查 GitHub Releases 是否有新版韌體。',
      passTitle:'修改登入密碼', curPassLbl:'目前密碼', newPassLbl:'新密碼（至少 8 碼）', cfmPassLbl:'確認新密碼', updatePass:'更新密碼',
      sensorOk:'正常', sensorNoSig:'無訊號（請檢查 REST 接線）', secAgo:' 秒前',
      apMode:'AP 模式: ', chooseWifi:'-- 請選擇 Wi-Fi --', enc:'加密', open:'開放',
      newVerAvailable:'有新版 v', upToDate:'已是最新 (v',
      otaBanner:(n,c)=>'偵測到新版韌體 v'+n+'（目前版本 v'+c+'），請於下方「線上韌體更新」點擊一鍵更新或手動上傳 .bin 檔。',
      oneClickBtn:v=>'一鍵線上更新至 v'+v+' (GitHub)',
      confirmOneClick:'確定要從 GitHub 自動下載最新正式版韌體並進行更新嗎？更新期間（約 15–30 秒）請勿斷電！',
      confirmUpload:'確定要上傳並更新韌體？更新期間請勿斷電！',
      confirmReboot:'確定要重新啟動 ESP32-C3 嗎？',
      passMismatch:'兩次輸入的新密碼不一致', loggedOut:'已登出', rebooting:'裝置正在重新啟動，請稍候再重新連線...',
      checkingGh:'正在連線 GitHub 檢查最新版本...', startingOta:'正在啟動線上更新，切勿斷電...',
      otaDone:'更新成功！裝置正在重新啟動，請於 10 秒後重新整理頁面。',
      otaRebooting:'裝置正在重新啟動以套用新版韌體，請於 10 秒後重新整理頁面。',
      uploading:'正在上傳韌體，請勿關閉電源...', pickBin:'僅接受 .bin 韌體檔案',
      wxNone:'尚未推送', wxOk:c=>'成功 (HTTP '+c+')', wxFail:c=>'失敗 (HTTP '+c+')',
      wxNoWifi:'Wi-Fi 尚未連線', wxNoSensor:'尚無有效感測器數值', wxBadCfg:'WeeWX 位址設定無效',
      notChecked:'尚未檢查',
      uDay:'日', uHour:'時', uMin:'分', uSec:'秒'
    },
    en: {
      reboot:'Reboot', logout:'Logout', loginTitle:'Sign In', username:'Username', password:'Password', loginBtn:'Login',
      forgotHint:'Forgot password? Hold the onboard BOOT button on ESP32-C3 for 5s to reset to default password (10s for full factory reset).',
      defPassWarn:'You are still using the default password. Please change it below in "Change Password" for security.',
      aqTitle:'Live Air Quality (PM2.5)', waitingSensor:'Waiting for sensor data',
      kRaw:'Latest Raw', kSensor:'Sensor Status', kFrames:'Valid Frames / CRC Err', kWifi:'Host / Wi-Fi / IP', kWeewx:'WeeWX Push Status', kTuya:'Tuya Cloud Status', kSys:'Firmware / Uptime',
      wifiTitle:'Wi-Fi Settings', scanWifi:'Scan Nearby Wi-Fi', selectWifi:'Select a scanned network',
      wifiPassLbl:'Wi-Fi Password (leave blank to keep current)', saveWifi:'Save & Connect Wi-Fi',
      weewxTitle:'WeeWX Server Settings', wxHostLbl:'WeeWX Host IP / Hostname', wxPortLbl:'Port',
      wxPathLbl:'API Path', wxTokenLbl:'API Token (Bearer, leave blank to keep current)', wxIntLbl:'Push Interval (seconds, 10–3600)',
      saveWeewx:'Save WeeWX Settings', pushNow:'Test Push Now',
      tuyaTitle:'Tuya Cloud Settings (TuyaLink)', tuyaEnableLbl:'Enable Tuya PM2.5 Reporting (MQTT over TLS 8883)',
      tuyaBrokerLbl:'Tuya Data Center (MQTT Broker)', tuyaIdLbl:'Device ID',
      tuyaSecretLbl:'Device Secret (leave blank to keep current)', tuyaPropLbl:'PM2.5 Property Code',
      tuyaIntLbl:'Report Interval (seconds, 10–3600)', saveTuya:'Save Tuya Settings', tuyaPushNow:'Test Report Now',
      tuyaHint:'Create a TuyaLink product on Tuya Developer Platform (platform.tuya.com) to obtain Device ID & Secret, then pair via Tuya Smart / Smart Life App QR code.',
      tuyaSecretSaved:'Saved (leave blank to keep)', tuyaSecretEmpty:'Enter Device Secret',
      tuyaDisabled:'Disabled', tuyaNotCfg:'Missing credentials', tuyaNoWifi:'Wi-Fi offline', tuyaNtp:'Waiting NTP sync',
      tuyaConnecting:'Connecting...', tuyaConnected:'Online (idle)',
      tuyaOk:v=>'Online (PM2.5=' + v + ')', tuyaAuthErr:c=>'Auth failed (rc=' + c + ')',
      tuyaTlsErr:'Disconnected (retrying)', tuyaPubErr:c=>'Report error (code=' + c + ')',
      otaTitle:'Firmware Update (Web OTA)', kCurFw:'Current Version', kLatestFw:'Latest Release',
      checkUpdate:'Check for Updates',
      manualOtaPre:'Manual update: download the latest vindriktning_weewx.ino.bin (NOT merged.bin) from GitHub Releases (',
      manualOtaPost:') and upload it below.',
      otaFileLbl:'Select firmware file (vindriktning_weewx.ino.bin, NOT merged.bin)', uploadOta:'Upload & Flash Firmware',
      otaAutoHint:'Automatically checks GitHub Releases every 6 hours.',
      passTitle:'Change Password', curPassLbl:'Current Password', newPassLbl:'New Password (min 8 chars)', cfmPassLbl:'Confirm New Password', updatePass:'Update Password',
      sensorOk:'OK', sensorNoSig:'No signal (check REST wire)', secAgo:'s ago',
      apMode:'AP Mode: ', chooseWifi:'-- Select Wi-Fi --', enc:'Secured', open:'Open',
      newVerAvailable:'Update v', upToDate:'Up to date (v',
      otaBanner:(n,c)=>'New firmware v'+n+' available (current v'+c+'). Use One-Click Update or upload the .bin file below.',
      oneClickBtn:v=>'One-Click Update to v'+v+' (GitHub)',
      confirmOneClick:'Download and flash the latest firmware from GitHub? Do NOT power off during update (15–30s)!',
      confirmUpload:'Upload and flash this firmware? Do NOT power off during update!',
      confirmReboot:'Reboot ESP32-C3 now?',
      passMismatch:'New passwords do not match', loggedOut:'Logged out', rebooting:'Device is rebooting, please reconnect shortly...',
      checkingGh:'Checking GitHub for latest release...', startingOta:'Starting online update, do not power off...',
      otaDone:'Update succeeded! Rebooting — please refresh in 10 seconds.',
      otaRebooting:'Device is rebooting to apply new firmware. Please refresh in 10 seconds.',
      uploading:'Uploading firmware, do not power off...', pickBin:'Only .bin firmware files are accepted',
      wxNone:'Not pushed yet', wxOk:c=>'OK (HTTP '+c+')', wxFail:c=>'Failed (HTTP '+c+')',
      wxNoWifi:'Wi-Fi not connected', wxNoSensor:'No valid sensor reading', wxBadCfg:'Invalid WeeWX host/path',
      notChecked:'Not checked yet',
      uDay:'d', uHour:'h', uMin:'m', uSec:'s'
    }
  };

  let lang = (localStorage.getItem('vindrikt_lang') === 'en') ? 'en' : 'zh';
  let lastStatusData = null;
  let csrfToken = '';
  let pollTimer = null;
  let formLoaded = false;

  const $ = id => document.getElementById(id);
  const t = k => (I18N[lang] && I18N[lang][k]) || I18N.zh[k] || k;

  function applyLang() {
    document.documentElement.lang = (lang === 'en') ? 'en' : 'zh-Hant';
    $('langZh').classList.toggle('active', lang === 'zh');
    $('langEn').classList.toggle('active', lang === 'en');
    document.querySelectorAll('[data-i18n]').forEach(el => {
      const key = el.getAttribute('data-i18n');
      if (typeof t(key) === 'string') el.textContent = t(key);
    });
    if (lastStatusData) renderStatus(lastStatusData);
  }

  $('langZh').addEventListener('click', e => { e.preventDefault(); lang = 'zh'; localStorage.setItem('vindrikt_lang', 'zh'); applyLang(); });
  $('langEn').addEventListener('click', e => { e.preventDefault(); lang = 'en'; localStorage.setItem('vindrikt_lang', 'en'); applyLang(); });

  function showMsg(el, text, ok) {
    el.textContent = text;
    el.className = 'msg ' + (ok ? 'msg-ok' : 'msg-err');
  }

  function formatUptime(totalSec) {
    let s = Math.max(0, Math.floor(Number(totalSec) || 0));
    const d = Math.floor(s / 86400); s %= 86400;
    const h = Math.floor(s / 3600);  s %= 3600;
    const m = Math.floor(s / 60);    s %= 60;
    const pad = n => String(n).padStart(2, '0');
    const parts = [];
    if (d > 0) parts.push(d + t('uDay'));
    if (d > 0 || h > 0) parts.push(h + t('uHour'));
    if (d > 0 || h > 0 || m > 0) parts.push((parts.length ? pad(m) : m) + t('uMin'));
    parts.push((parts.length ? pad(s) : s) + t('uSec'));
    return parts.join(' ');
  }

  function showLogin(errText) {
    if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
    $('appView').classList.add('hidden');
    $('topActions').classList.add('hidden');
    $('loginView').classList.remove('hidden');
    if (errText) showMsg($('loginMsg'), errText, false);
  }

  function showApp() {
    $('loginView').classList.add('hidden');
    $('appView').classList.remove('hidden');
    $('topActions').classList.remove('hidden');
  }

  async function apiPost(url, params) {
    const body = new URLSearchParams(params);
    const headers = {'Content-Type': 'application/x-www-form-urlencoded'};
    if (csrfToken) headers['X-CSRF-Token'] = csrfToken;
    const res = await fetch(url, {method:'POST', credentials:'same-origin', headers, body});
    let data = {};
    try { data = await res.json(); } catch(e) {}
    return {ok: res.ok, status: res.status, data};
  }

  function renderStatus(d) {
    $('defPassWarn').classList.toggle('hidden', !d.default_password);
    if (d.sensor_valid) {
      $('pmAvg').textContent = Number(d.pm25_avg).toFixed(1);
      $('pmRaw').textContent = d.pm25_raw + ' µg/m³';
      $('sensorState').textContent = t('sensorOk') + ' (' + d.last_frame_age + t('secAgo') + ')';
      const badge = $('pmBadge');
      badge.textContent = d.quality;
      badge.className = 'badge ' + (d.pm25_avg <= 12 ? 'b-good' : (d.pm25_avg <= 35.4 ? 'b-mod' : 'b-bad'));
    } else {
      $('pmAvg').textContent = '--';
      $('pmRaw').textContent = '--';
      $('sensorState').textContent = t('sensorNoSig');
      const badge = $('pmBadge');
      badge.textContent = t('waitingSensor');
      badge.className = 'badge b-na';
    }

    $('frameStats').textContent = d.frames + ' / ' + d.crc_errors;
    $('wifiInfo').textContent = d.wifi_connected
      ? (d.hostname + ' / ' + d.wifi_ssid + ' (' + d.ip + ', ' + d.rssi + ' dBm)')
      : (t('apMode') + d.ap_ssid + ' (' + d.ap_ip + ')');
    const wxMap = {
      none: t('wxNone'),
      ok: I18N[lang].wxOk(d.weewx_http),
      fail: I18N[lang].wxFail(d.weewx_http),
      no_wifi: t('wxNoWifi'),
      no_sensor: t('wxNoSensor'),
      bad_cfg: t('wxBadCfg')
    };
    $('weewxState').textContent = wxMap[d.weewx_code] || t('wxNone');
    const tuyaMap = {
      disabled: t('tuyaDisabled'),
      not_cfg: t('tuyaNotCfg'),
      no_wifi: t('tuyaNoWifi'),
      ntp_wait: t('tuyaNtp'),
      connecting: t('tuyaConnecting'),
      connected: t('tuyaConnected'),
      ok: I18N[lang].tuyaOk(d.tuya_detail),
      auth_err: I18N[lang].tuyaAuthErr(d.tuya_detail),
      tls_err: t('tuyaTlsErr'),
      pub_err: I18N[lang].tuyaPubErr(d.tuya_detail)
    };
    $('tuyaState').textContent = tuyaMap[d.tuya_status] || t('tuyaDisabled');
    $('tuyaSecret').placeholder = d.tuya_has_secret ? t('tuyaSecretSaved') : t('tuyaSecretEmpty');
    $('sysInfo').textContent = 'v' + d.fw + ' / ' + formatUptime(d.uptime_sec);
    $('otaFwNow').textContent = 'v' + d.fw;
    $('otaCheckState').textContent = d.update_available
      ? (t('newVerAvailable') + d.latest_fw)
      : (d.latest_fw ? (t('upToDate') + d.latest_fw + ')') : t('notChecked'));

    $('otaWarn').classList.toggle('hidden', !d.update_available);
    $('btnOneClickOta').classList.toggle('hidden', !d.update_available);
    if (d.update_available) {
      $('otaWarn').textContent = I18N[lang].otaBanner(d.latest_fw, d.fw);
      $('btnOneClickOta').textContent = I18N[lang].oneClickBtn(d.latest_fw);
    }
  }

  async function refreshStatus() {
    try {
      const res = await fetch('/api/status', {credentials:'same-origin'});
      if (res.status === 401) { showLogin(); return; }
      const d = await res.json();
      csrfToken = d.csrf || '';
      lastStatusData = d;
      showApp();
      renderStatus(d);

      if (!formLoaded) {
        $('wifiSsid').value = d.cfg_wifi_ssid || '';
        $('wxHost').value = d.wx_host || '';
        $('wxPort').value = d.wx_port || 8088;
        $('wxPath').value = d.wx_path || '/api/v1/airquality';
        $('wxInterval').value = d.wx_interval || 60;
        $('tuyaEnabled').checked = !!d.tuya_enabled;
        $('tuyaBroker').value = d.tuya_broker || 'm1.tuyaus.com';
        $('tuyaDevId').value = d.tuya_dev_id || '';
        $('tuyaProp').value = d.tuya_prop || 'pm25_value';
        $('tuyaInterval').value = d.tuya_interval || 60;
        formLoaded = true;
      }
    } catch(e) {}
  }

  $('loginForm').addEventListener('submit', async e => {
    e.preventDefault();
    const r = await apiPost('/api/login', {
      username: $('loginUser').value,
      password: $('loginPass').value
    });
    if (r.ok && r.data.ok) {
      $('loginPass').value = '';
      $('loginMsg').classList.add('hidden');
      formLoaded = false;
      await refreshStatus();
      pollTimer = setInterval(refreshStatus, 3000);
    } else {
      showMsg($('loginMsg'), r.data.error || 'Login failed', false);
    }
  });

  $('btnScan').addEventListener('click', async () => {
    $('btnScan').disabled = true;
    try {
      const res = await fetch('/api/scan', {credentials:'same-origin'});
      if (res.status === 401) { showLogin(); return; }
      const d = await res.json();
      const sel = $('ssidSelect');
      sel.textContent = '';
      const defOpt = document.createElement('option');
      defOpt.value = '';
      defOpt.textContent = t('chooseWifi');
      sel.appendChild(defOpt);
      (d.networks || []).forEach(n => {
        const opt = document.createElement('option');
        opt.value = n.ssid;
        opt.textContent = n.ssid + ' (' + n.rssi + ' dBm, ' + (n.enc ? t('enc') : t('open')) + ')';
        sel.appendChild(opt);
      });
      $('scanWrap').classList.remove('hidden');
    } finally {
      $('btnScan').disabled = false;
    }
  });

  $('ssidSelect').addEventListener('change', () => {
    if ($('ssidSelect').value) $('wifiSsid').value = $('ssidSelect').value;
  });

  $('wifiForm').addEventListener('submit', async e => {
    e.preventDefault();
    const r = await apiPost('/api/wifi', { ssid: $('wifiSsid').value, password: $('wifiPass').value });
    showMsg($('wifiMsg'), r.data.message || r.data.error || 'OK', r.ok);
    if (r.ok) $('wifiPass').value = '';
  });

  $('weewxForm').addEventListener('submit', async e => {
    e.preventDefault();
    const r = await apiPost('/api/weewx', {
      host: $('wxHost').value, port: $('wxPort').value, path: $('wxPath').value,
      token: $('wxToken').value, interval: $('wxInterval').value
    });
    showMsg($('wxMsg'), r.data.message || r.data.error || 'OK', r.ok);
    if (r.ok) $('wxToken').value = '';
  });

  $('btnPushNow').addEventListener('click', async () => {
    const r = await apiPost('/api/push', {});
    showMsg($('wxMsg'), r.data.message || r.data.error || 'OK', r.ok);
    refreshStatus();
  });

  $('tuyaForm').addEventListener('submit', async e => {
    e.preventDefault();
    const r = await apiPost('/api/tuya', {
      enabled: $('tuyaEnabled').checked ? '1' : '0',
      broker: $('tuyaBroker').value,
      device_id: $('tuyaDevId').value,
      device_secret: $('tuyaSecret').value,
      prop_code: $('tuyaProp').value,
      interval: $('tuyaInterval').value
    });
    showMsg($('tuyaMsg'), r.data.message || r.data.error || 'OK', r.ok);
    if (r.ok) {
      $('tuyaSecret').value = '';
      refreshStatus();
    }
  });

  $('btnTuyaPush').addEventListener('click', async () => {
    const r = await apiPost('/api/tuya_push', {});
    showMsg($('tuyaMsg'), r.data.message || r.data.error || 'OK', r.ok);
    refreshStatus();
  });

  $('btnCheckUpdate').addEventListener('click', async () => {
    $('btnCheckUpdate').disabled = true;
    showMsg($('otaMsg'), t('checkingGh'), true);
    try {
      const r = await apiPost('/api/check_update', {});
      showMsg($('otaMsg'), r.data.message || r.data.error || 'OK', r.ok);
      refreshStatus();
    } finally {
      $('btnCheckUpdate').disabled = false;
    }
  });

  $('btnOneClickOta').addEventListener('click', async () => {
    if (!confirm(t('confirmOneClick'))) return;
    $('btnOneClickOta').disabled = true;
    $('btnCheckUpdate').disabled = true;
    $('btnOtaUpload').disabled = true;
    $('otaProgWrap').classList.remove('hidden');
    $('otaProgBar').style.width = '0%';
    showMsg($('otaMsg'), t('startingOta'), true);

    const r = await apiPost('/api/ota_github', {});
    if (!r.ok || !r.data.ok) {
      showMsg($('otaMsg'), r.data.error || 'Error', false);
      $('btnOneClickOta').disabled = false;
      $('btnCheckUpdate').disabled = false;
      $('btnOtaUpload').disabled = false;
      return;
    }

    if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
    const otaPoll = setInterval(async () => {
      try {
        const res = await fetch('/api/ota_progress', {credentials:'same-origin'});
        if (!res.ok) throw new Error('disconnected');
        const p = await res.json();
        const pct = Math.max(0, Math.min(100, Number(p.progress || 0)));
        $('otaProgBar').style.width = pct + '%';
        if (p.state === 'done') {
          clearInterval(otaPoll);
          $('otaProgBar').style.width = '100%';
          showMsg($('otaMsg'), t('otaDone'), true);
        } else if (p.state === 'error') {
          clearInterval(otaPoll);
          showMsg($('otaMsg'), p.message || 'Error', false);
          $('btnOneClickOta').disabled = false;
          $('btnCheckUpdate').disabled = false;
          $('btnOtaUpload').disabled = false;
          pollTimer = setInterval(refreshStatus, 3000);
        } else {
          const kbInfo = p.total > 0
            ? (' (' + Math.round(p.downloaded / 1024) + ' / ' + Math.round(p.total / 1024) + ' KB)')
            : '';
          showMsg($('otaMsg'), (p.message || '') + ' ' + pct + '%' + kbInfo, true);
        }
      } catch (e) {
        clearInterval(otaPoll);
        $('otaProgBar').style.width = '100%';
        showMsg($('otaMsg'), t('otaRebooting'), true);
      }
    }, 500);
  });

  $('otaForm').addEventListener('submit', e => {
    e.preventDefault();
    const fileInput = $('otaFile');
    if (!fileInput.files || !fileInput.files.length) return;
    const file = fileInput.files[0];
    if (!file.name.toLowerCase().endsWith('.bin')) {
      showMsg($('otaMsg'), t('pickBin'), false);
      return;
    }
    if (!confirm(t('confirmUpload'))) return;

    const fd = new FormData();
    fd.append('firmware', file, file.name);
    $('btnOtaUpload').disabled = true;
    $('otaProgWrap').classList.remove('hidden');
    $('otaProgBar').style.width = '0%';
    showMsg($('otaMsg'), t('uploading'), true);

    const xhr = new XMLHttpRequest();
    xhr.open('POST', '/api/ota', true);
    xhr.withCredentials = true;
    if (csrfToken) xhr.setRequestHeader('X-CSRF-Token', csrfToken);
    xhr.upload.onprogress = ev => {
      if (ev.lengthComputable) $('otaProgBar').style.width = Math.round((ev.loaded / ev.total) * 100) + '%';
    };
    xhr.onload = () => {
      $('btnOtaUpload').disabled = false;
      let resp = {};
      try { resp = JSON.parse(xhr.responseText); } catch(err) {}
      if (xhr.status === 200 && resp.ok) {
        $('otaProgBar').style.width = '100%';
        showMsg($('otaMsg'), t('otaDone'), true);
      } else {
        showMsg($('otaMsg'), resp.error || ('HTTP ' + xhr.status), false);
      }
    };
    xhr.onerror = () => {
      $('btnOtaUpload').disabled = false;
      showMsg($('otaMsg'), 'Upload connection lost', false);
    };
    xhr.send(fd);
  });

  $('passForm').addEventListener('submit', async e => {
    e.preventDefault();
    if ($('newPass').value !== $('cfmPass').value) {
      showMsg($('passMsg'), t('passMismatch'), false);
      return;
    }
    const r = await apiPost('/api/password', {
      current_password: $('curPass').value,
      new_password: $('newPass').value
    });
    showMsg($('passMsg'), r.data.message || r.data.error || 'OK', r.ok);
    if (r.ok) {
      $('curPass').value = '';
      $('newPass').value = '';
      $('cfmPass').value = '';
      refreshStatus();
    }
  });

  $('btnLogout').addEventListener('click', async () => {
    await apiPost('/api/logout', {});
    csrfToken = '';
    showLogin(t('loggedOut'));
  });

  $('btnReboot').addEventListener('click', async () => {
    if (!confirm(t('confirmReboot'))) return;
    await apiPost('/api/reboot', {});
    showLogin(t('rebooting'));
  });

  applyLang();
  refreshStatus().then(() => {
    if (!$('appView').classList.contains('hidden')) {
      pollTimer = setInterval(refreshStatus, 3000);
    }
  });
})();
</script>
</body>
</html>
)rawliteral";
