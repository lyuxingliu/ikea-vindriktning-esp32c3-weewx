#pragma once

#include <Arduino.h>

// ============================================================================
// Embedded Single-Page Web UI (100% Offline, CSP-Compliant, Zero External CDN)
// All dynamic values are rendered using textContent (no innerHTML XSS risk).
// ============================================================================
static const char WEB_UI_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>VINDRIKTNING 空氣品質監測</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--border:#334155;--text:#f1f5f9;--muted:#94a3b8;--accent:#38bdf8;--good:#22c55e;--mod:#eab308;--bad:#ef4444}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--text);line-height:1.5}
.wrap{max-width:760px;margin:0 auto;padding:16px}
.hdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:16px;flex-wrap:wrap;gap:8px}
.hdr h1{font-size:1.25rem;margin:0}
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
.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin-top:12px}
button{padding:9px 14px;border-radius:8px;border:0;background:var(--accent);color:#0f172a;font-weight:600;cursor:pointer;font-size:.9rem}
button.sec{background:#334155;color:var(--text)}
button.danger{background:var(--bad);color:#fff}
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
    <div id="topActions" class="hidden">
      <button class="sec" id="btnReboot" type="button">重新啟動</button>
      <button class="sec" id="btnLogout" type="button">登出</button>
    </div>
  </div>

  <!-- Login View -->
  <div id="loginView" class="card">
    <h2>系統登入</h2>
    <form id="loginForm">
      <label for="loginUser">帳號</label>
      <input id="loginUser" name="username" autocomplete="username" value="admin" required>
      <label for="loginPass">密碼</label>
      <input id="loginPass" name="password" type="password" autocomplete="current-password" required>
      <div class="row">
        <button type="submit">登入</button>
      </div>
    </form>
    <div id="loginMsg" class="msg hidden"></div>
    <p class="hint">忘記密碼？按住 ESP32-C3 開發板上的 <strong>BOOT</strong> 按鈕 5 秒即可重置為預設密碼（按住 10 秒將還原出廠設定）。</p>
  </div>

  <!-- Authenticated App View -->
  <div id="appView" class="hidden">
    <div id="defPassWarn" class="msg msg-warn hidden">
      目前仍在使用預設密碼，為確保資訊安全，請儘速於下方「修改登入密碼」區塊變更密碼。
    </div>
    <div id="otaWarn" class="msg msg-warn hidden">
      偵測到新版韌體 <strong id="otaNewVer"></strong>（目前版本 v<span id="otaCurVer"></span>），請於下方「線上韌體更新」點擊「一鍵線上更新」或手動上傳新版 .bin 檔。
    </div>

    <div class="card">
      <h2>即時空氣品質 (PM2.5)</h2>
      <div class="pm-box">
        <div>
          <span id="pmAvg" class="pm-val">--</span><span class="pm-unit">µg/m³</span>
        </div>
        <span id="pmBadge" class="badge b-na">等待感測器資料</span>
      </div>
      <div class="grid">
        <div class="kv"><div class="k">最新原始值</div><div class="v" id="pmRaw">--</div></div>
        <div class="kv"><div class="k">感測器狀態</div><div class="v" id="sensorState">--</div></div>
        <div class="kv"><div class="k">有效封包 / 校驗錯誤</div><div class="v" id="frameStats">--</div></div>
        <div class="kv"><div class="k">Wi-Fi / IP</div><div class="v" id="wifiInfo">--</div></div>
        <div class="kv"><div class="k">WeeWX 推送狀態</div><div class="v" id="weewxState">--</div></div>
        <div class="kv"><div class="k">韌體版本 / 運行時間</div><div class="v" id="sysInfo">--</div></div>
      </div>
    </div>

    <div class="card">
      <h2>Wi-Fi 網路設定</h2>
      <div class="row" style="margin-top:0">
        <button class="sec" id="btnScan" type="button">掃描附近 Wi-Fi</button>
      </div>
      <div id="scanWrap" class="hidden">
        <label for="ssidSelect">選擇掃描到的網路</label>
        <select id="ssidSelect"></select>
      </div>
      <form id="wifiForm">
        <label for="wifiSsid">Wi-Fi SSID</label>
        <input id="wifiSsid" name="ssid" maxlength="32" required>
        <label for="wifiPass">Wi-Fi 密碼（留空表示不變更現有密碼；開放網路請勾選清除）</label>
        <input id="wifiPass" name="password" type="password" maxlength="63" autocomplete="new-password">
        <div class="row">
          <button type="submit">儲存並連線 Wi-Fi</button>
        </div>
      </form>
      <div id="wifiMsg" class="msg hidden"></div>
    </div>

    <div class="card">
      <h2>WeeWX 伺服器設定</h2>
      <form id="weewxForm">
        <label for="wxHost">WeeWX 主機 IP / Hostname</label>
        <input id="wxHost" name="host" maxlength="128" required>
        <label for="wxPort">連接埠 (Port)</label>
        <input id="wxPort" name="port" type="number" min="1" max="65535" required>
        <label for="wxPath">API 路徑</label>
        <input id="wxPath" name="path" maxlength="128" required>
        <label for="wxToken">API Token (Bearer，留空表示不變更)</label>
        <input id="wxToken" name="token" type="password" maxlength="128" autocomplete="off">
        <label for="wxInterval">推送間隔 (秒，10–3600)</label>
        <input id="wxInterval" name="interval" type="number" min="10" max="3600" required>
        <div class="row">
          <button type="submit">儲存 WeeWX 設定</button>
          <button class="sec" id="btnPushNow" type="button">立即推送測試</button>
        </div>
      </form>
      <div id="wxMsg" class="msg hidden"></div>
    </div>

    <div class="card">
      <h2>線上韌體更新 (Web OTA)</h2>
      <div class="grid" style="margin-top:0;margin-bottom:10px">
        <div class="kv"><div class="k">目前韌體版本</div><div class="v" id="otaFwNow">--</div></div>
        <div class="kv"><div class="k">最新版本狀態</div><div class="v" id="otaCheckState">--</div></div>
      </div>
      <div class="row" style="margin-top:0">
        <button class="sec" id="btnCheckUpdate" type="button">立即檢查新版韌體</button>
        <button id="btnOneClickOta" class="hidden" type="button">一鍵線上更新 (GitHub)</button>
      </div>
      <p class="hint">
        手動更新說明：前往 GitHub Releases（<a href="https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx/releases/latest" target="_blank" rel="noopener" style="color:var(--accent)">https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx/releases/latest</a>）下載最新版 <code>vindriktning_weewx.ino.bin</code>（請勿下載 <code>merged.bin</code>），再於下方選取檔案上傳。
      </p>
      <form id="otaForm">
        <label for="otaFile">選擇韌體檔案（vindriktning_weewx.ino.bin，非 merged.bin）</label>
        <input id="otaFile" type="file" accept=".bin" required>
        <div class="row">
          <button type="submit" id="btnOtaUpload">上傳並更新韌體</button>
        </div>
      </form>
      <div id="otaProgWrap" class="prog hidden"><div id="otaProgBar" class="prog-bar"></div></div>
      <div id="otaMsg" class="msg hidden"></div>
      <p class="hint">系統每 6 小時會自動檢查 GitHub Releases 是否有新版韌體。</p>
    </div>

    <div class="card">
      <h2>修改登入密碼</h2>
      <form id="passForm">
        <label for="curPass">目前密碼</label>
        <input id="curPass" name="current_password" type="password" required>
        <label for="newPass">新密碼（至少 8 碼）</label>
        <input id="newPass" name="new_password" type="password" minlength="8" maxlength="64" required>
        <label for="cfmPass">確認新密碼</label>
        <input id="cfmPass" type="password" minlength="8" maxlength="64" required>
        <div class="row">
          <button type="submit">更新密碼</button>
        </div>
      </form>
      <div id="passMsg" class="msg hidden"></div>
    </div>
  </div>
</div>

<script>
(function(){
  let csrfToken = '';
  let pollTimer = null;
  let formLoaded = false;

  const $ = id => document.getElementById(id);

  function showMsg(el, text, ok) {
    el.textContent = text;
    el.className = 'msg ' + (ok ? 'msg-ok' : 'msg-err');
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

  async function refreshStatus() {
    try {
      const res = await fetch('/api/status', {credentials:'same-origin'});
      if (res.status === 401) { showLogin(); return; }
      const d = await res.json();
      csrfToken = d.csrf || '';
      showApp();

      $('defPassWarn').classList.toggle('hidden', !d.default_password);

      if (d.sensor_valid) {
        $('pmAvg').textContent = Number(d.pm25_avg).toFixed(1);
        $('pmRaw').textContent = d.pm25_raw + ' µg/m³';
        $('sensorState').textContent = '正常 (' + d.last_frame_age + 's 前)';
        const badge = $('pmBadge');
        badge.textContent = d.quality;
        badge.className = 'badge ' + (d.pm25_avg <= 12 ? 'b-good' : (d.pm25_avg <= 35.4 ? 'b-mod' : 'b-bad'));
      } else {
        $('pmAvg').textContent = '--';
        $('pmRaw').textContent = '--';
        $('sensorState').textContent = '無訊號（請檢查 REST 接線）';
        const badge = $('pmBadge');
        badge.textContent = '等待感測器資料';
        badge.className = 'badge b-na';
      }

      $('frameStats').textContent = d.frames + ' / ' + d.crc_errors;
      $('wifiInfo').textContent = d.wifi_connected
        ? (d.hostname + ' / ' + d.wifi_ssid + ' (' + d.ip + ', ' + d.rssi + ' dBm)')
        : ('AP 模式: ' + d.ap_ssid + ' (' + d.ap_ip + ')');
      $('weewxState').textContent = d.weewx_last_status;
      $('sysInfo').textContent = 'v' + d.fw + ' / ' + d.uptime_sec + 's';
      $('otaFwNow').textContent = 'v' + d.fw;
      $('otaCheckState').textContent = d.update_available
        ? ('有新版 v' + d.latest_fw)
        : (d.latest_fw ? ('已是最新 (v' + d.latest_fw + ')') : d.update_status);
      $('otaWarn').classList.toggle('hidden', !d.update_available);
      $('btnOneClickOta').classList.toggle('hidden', !d.update_available);
      if (d.update_available) {
        $('otaNewVer').textContent = 'v' + d.latest_fw;
        $('otaCurVer').textContent = d.fw;
        $('btnOneClickOta').textContent = '一鍵線上更新至 v' + d.latest_fw + ' (GitHub)';
      }

      if (!formLoaded) {
        $('wifiSsid').value = d.cfg_wifi_ssid || '';
        $('wxHost').value = d.wx_host || '';
        $('wxPort').value = d.wx_port || 8088;
        $('wxPath').value = d.wx_path || '/api/v1/airquality';
        $('wxInterval').value = d.wx_interval || 60;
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
      showMsg($('loginMsg'), r.data.error || '登入失敗', false);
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
      defOpt.textContent = '-- 請選擇 Wi-Fi --';
      sel.appendChild(defOpt);
      (d.networks || []).forEach(n => {
        const opt = document.createElement('option');
        opt.value = n.ssid;
        opt.textContent = n.ssid + ' (' + n.rssi + ' dBm' + (n.enc ? ', 加密' : ', 開放') + ')';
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
    const r = await apiPost('/api/wifi', {
      ssid: $('wifiSsid').value,
      password: $('wifiPass').value
    });
    showMsg($('wifiMsg'), r.data.message || r.data.error || '完成', r.ok);
    if (r.ok) $('wifiPass').value = '';
  });

  $('weewxForm').addEventListener('submit', async e => {
    e.preventDefault();
    const r = await apiPost('/api/weewx', {
      host: $('wxHost').value,
      port: $('wxPort').value,
      path: $('wxPath').value,
      token: $('wxToken').value,
      interval: $('wxInterval').value
    });
    showMsg($('wxMsg'), r.data.message || r.data.error || '完成', r.ok);
    if (r.ok) $('wxToken').value = '';
  });

  $('btnPushNow').addEventListener('click', async () => {
    const r = await apiPost('/api/push', {});
    showMsg($('wxMsg'), r.data.message || r.data.error || '完成', r.ok);
    refreshStatus();
  });

  $('btnCheckUpdate').addEventListener('click', async () => {
    $('btnCheckUpdate').disabled = true;
    showMsg($('otaMsg'), '正在連線 GitHub 檢查最新版本...', true);
    try {
      const r = await apiPost('/api/check_update', {});
      showMsg($('otaMsg'), r.data.message || r.data.error || '檢查完成', r.ok);
      refreshStatus();
    } finally {
      $('btnCheckUpdate').disabled = false;
    }
  });

  $('btnOneClickOta').addEventListener('click', async () => {
    if (!confirm('確定要從 GitHub 自動下載最新正式版韌體並進行更新嗎？更新期間（約 15–30 秒）請勿斷電！')) return;
    $('btnOneClickOta').disabled = true;
    $('btnCheckUpdate').disabled = true;
    $('btnOtaUpload').disabled = true;
    $('otaProgWrap').classList.remove('hidden');
    $('otaProgBar').style.width = '0%';
    showMsg($('otaMsg'), '正在啟動線上更新，切勿斷電...', true);

    const r = await apiPost('/api/ota_github', {});
    if (!r.ok || !r.data.ok) {
      showMsg($('otaMsg'), r.data.error || '無法啟動一鍵更新', false);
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
          showMsg($('otaMsg'), (p.message || '一鍵更新成功！') + ' 請於 10 秒後重新整理頁面。', true);
        } else if (p.state === 'error') {
          clearInterval(otaPoll);
          showMsg($('otaMsg'), p.message || '一鍵更新失敗', false);
          $('btnOneClickOta').disabled = false;
          $('btnCheckUpdate').disabled = false;
          $('btnOtaUpload').disabled = false;
          pollTimer = setInterval(refreshStatus, 3000);
        } else {
          const kbInfo = p.total > 0
            ? (' (' + Math.round(p.downloaded / 1024) + ' / ' + Math.round(p.total / 1024) + ' KB)')
            : '';
          showMsg($('otaMsg'), (p.message || '正在下載並寫入...') + ' ' + pct + '%' + kbInfo, true);
        }
      } catch (e) {
        clearInterval(otaPoll);
        $('otaProgBar').style.width = '100%';
        showMsg($('otaMsg'), '裝置正在重新啟動以套用新版韌體，請於 10 秒後重新整理頁面。', true);
      }
    }, 500);
  });

  $('otaForm').addEventListener('submit', e => {
    e.preventDefault();
    const fileInput = $('otaFile');
    if (!fileInput.files || !fileInput.files.length) {
      showMsg($('otaMsg'), '請先選擇 .bin 韌體檔案', false);
      return;
    }
    const file = fileInput.files[0];
    if (!file.name.toLowerCase().endsWith('.bin')) {
      showMsg($('otaMsg'), '僅接受 .bin 韌體檔案', false);
      return;
    }
    if (!confirm('確定要上傳並更新韌體？更新期間請勿斷電！')) return;

    const fd = new FormData();
    fd.append('firmware', file, file.name);

    $('btnOtaUpload').disabled = true;
    $('otaProgWrap').classList.remove('hidden');
    $('otaProgBar').style.width = '0%';
    showMsg($('otaMsg'), '正在上傳韌體，請勿關閉電源...', true);

    const xhr = new XMLHttpRequest();
    xhr.open('POST', '/api/ota', true);
    xhr.withCredentials = true;
    if (csrfToken) xhr.setRequestHeader('X-CSRF-Token', csrfToken);

    xhr.upload.onprogress = ev => {
      if (ev.lengthComputable) {
        const pct = Math.round((ev.loaded / ev.total) * 100);
        $('otaProgBar').style.width = pct + '%';
      }
    };
    xhr.onload = () => {
      $('btnOtaUpload').disabled = false;
      let resp = {};
      try { resp = JSON.parse(xhr.responseText); } catch(err) {}
      if (xhr.status === 200 && resp.ok) {
        $('otaProgBar').style.width = '100%';
        showMsg($('otaMsg'), '韌體更新成功！裝置正在重新啟動，請於 10 秒後重新整理頁面。', true);
      } else {
        showMsg($('otaMsg'), resp.error || ('更新失敗 (HTTP ' + xhr.status + ')'), false);
      }
    };
    xhr.onerror = () => {
      $('btnOtaUpload').disabled = false;
      showMsg($('otaMsg'), '上傳連線中斷，請確認網路狀態後重試', false);
    };
    xhr.send(fd);
  });

  $('passForm').addEventListener('submit', async e => {
    e.preventDefault();
    if ($('newPass').value !== $('cfmPass').value) {
      showMsg($('passMsg'), '兩次輸入的新密碼不一致', false);
      return;
    }
    const r = await apiPost('/api/password', {
      current_password: $('curPass').value,
      new_password: $('newPass').value
    });
    showMsg($('passMsg'), r.data.message || r.data.error || '完成', r.ok);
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
    showLogin('已登出');
  });

  $('btnReboot').addEventListener('click', async () => {
    if (!confirm('確定要重新啟動 ESP32-C3 嗎？')) return;
    await apiPost('/api/reboot', {});
    showLogin('裝置正在重新啟動，請稍候再重新連線...');
  });

  // Initial check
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
