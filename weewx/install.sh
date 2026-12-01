#!/usr/bin/env bash
set -euo pipefail

# ============================================================================
# Automated Installer for WeeWX VINDRIKTNING Air Quality Service
# Supports WeeWX 4.x (/usr/share/weewx/user) and WeeWX 5.x (/etc/weewx/bin/user)
# ============================================================================

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WEEWX_CONF="${WEEWX_CONF:-/etc/weewx/weewx.conf}"
PORT="${PORT:-8088}"

if [[ $EUID -ne 0 ]]; then
  echo "Please run as root (sudo bash install.sh)"
  exit 1
fi

if [[ ! -f "$WEEWX_CONF" ]]; then
  echo "[ERROR] WeeWX config not found at $WEEWX_CONF"
  exit 1
fi

# Detect user directory (WeeWX 5 vs WeeWX 4)
if [[ -d "/etc/weewx/bin/user" ]]; then
  USER_DIR="/etc/weewx/bin/user"
elif [[ -d "/usr/share/weewx/user" ]]; then
  USER_DIR="/usr/share/weewx/user"
else
  echo "[ERROR] Could not find WeeWX user directory."
  exit 1
fi

echo "[1/6] Installing vindriktning_service.py into $USER_DIR ..."
install -m 644 "$SCRIPT_DIR/vindriktning_service.py" "$USER_DIR/vindriktning_service.py"
if id -u weewx >/dev/null 2>&1; then
  chown weewx:weewx "$USER_DIR/vindriktning_service.py"
fi

echo "[2/6] Ensuring pm2_5 column exists in WeeWX database ..."
if command -v weectl >/dev/null 2>&1; then
  if weectl database add-column pm2_5 --type=REAL -y 2>&1 | tee /tmp/weectl_add_col.log; then
    echo "  -> Added pm2_5 column."
  elif grep -qi "duplicate column\|already exists" /tmp/weectl_add_col.log; then
    echo "  -> pm2_5 column already exists in active WeeWX database."
  else
    echo "  -> [WARN] Could not verify pm2_5 column automatically; check /tmp/weectl_add_col.log"
  fi
  rm -f /tmp/weectl_add_col.log
fi

# Generate API token if not provided
API_TOKEN="${API_TOKEN:-$(python3 -c 'import secrets; print(secrets.token_hex(24))')}"

echo "[3/6] Backing up and updating $WEEWX_CONF ..."
cp -a "$WEEWX_CONF" "${WEEWX_CONF}.bak.$(date +%Y%m%d%H%M%S)"

python3 - "$WEEWX_CONF" "$PORT" "$API_TOKEN" <<'PYEOF'
import sys
from configobj import ConfigObj

conf_path, port, api_token = sys.argv[1], sys.argv[2], sys.argv[3]
cfg = ConfigObj(conf_path, file_error=True, encoding="utf-8")

# 1. Add [Vindriktning] section
if "Vindriktning" not in cfg:
    cfg["Vindriktning"] = {}
cfg["Vindriktning"]["bind_address"] = "0.0.0.0"
cfg["Vindriktning"]["port"] = port
cfg["Vindriktning"]["api_path"] = "/api/v1/airquality"
cfg["Vindriktning"]["api_token"] = api_token
cfg["Vindriktning"]["stale_timeout"] = "300"

# 2. Register service under [Engine] -> [[Services]] -> data_services
services = cfg["Engine"]["Services"]
data_svcs = services.get("data_services", [])
if isinstance(data_svcs, str):
    data_svcs = [s.strip() for s in data_svcs.split(",") if s.strip()]
target = "user.vindriktning_service.VindriktningService"
if target not in data_svcs:
    data_svcs.append(target)
services["data_services"] = data_svcs

# 3. Ensure Seasons skin displays pm2_5 in observations_current if SeasonsReport exists
try:
    seasons = cfg["StdReport"]["SeasonsReport"]
    if "DisplayOptions" not in seasons:
        seasons["DisplayOptions"] = {}
    obs = seasons["DisplayOptions"].get("observations_current", [])
    if isinstance(obs, str):
        obs = [obs]
    if obs and "pm2_5" not in obs:
        obs.append("pm2_5")
        seasons["DisplayOptions"]["observations_current"] = obs
except KeyError:
    pass

cfg.write()
print("Updated weewx.conf successfully.")

# 4. Also add pm2_5 to Belchertown skin station_observations if installed
import os
bt_skin = "/etc/weewx/skins/Belchertown/skin.conf"
if os.path.isfile(bt_skin):
    bt = ConfigObj(bt_skin, encoding="utf-8")
    extras = bt.get("Extras", {})
    obs = extras.get("station_observations")
    if isinstance(obs, list) and not any("pm2_5" in x for x in obs):
        obs.append("pm2_5(data_binding=wx_binding)")
        extras["station_observations"] = obs
        bt.write()
        print("Added pm2_5(data_binding=wx_binding) to Belchertown station_observations.")
PYEOF

echo "[4/6] Checking firewall (UFW) ..."
if command -v ufw >/dev/null 2>&1 && ufw status | grep -q "Status: active"; then
  ufw allow "${PORT}/tcp" comment "WeeWX VINDRIKTNING PM2.5 API"
fi

echo "[5/6] Restarting WeeWX service ..."
systemctl restart weewx
sleep 3
systemctl is-active --quiet weewx

echo "[6/6] Verifying HTTP health endpoint ..."
curl -fsS "http://127.0.0.1:${PORT}/health"
HOST_IP="$(hostname -I 2>/dev/null | awk '{print $1}')"
HOST_IP="${HOST_IP:-<WEEWX_SERVER_IP>}"
echo ""
echo "============================================================"
echo " Installation complete!"
echo " WeeWX API Endpoint : http://${HOST_IP}:${PORT}/api/v1/airquality"
echo " WeeWX Bearer Token : ${API_TOKEN}"
echo " (Enter this token into the ESP32-C3 Web UI -> WeeWX settings)"
echo "============================================================"
