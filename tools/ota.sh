#!/usr/bin/env bash
# Aggiorna il tracker via WiFi (ArduinoOTA) passando dal server: espota richiede
# che il tracker si connetta indietro a chi invia, e il firewall del PC di
# lavoro lo bloccherebbe.
#
# Uso: tools/ota.sh
# Password SSH del server: SERVER_PASSWORD nel file .env della repo (richiede
# sshpass); se manca, ssh usa chiavi o chiede la password.
# Destinazione SSH del server: ISS_OTA_SSH, da variabile d'ambiente o da .env
# (es. user@server.home.arpa).
# Variabili opzionali:
#   ISS_OTA_HOST    nome/IP del tracker visto dal server (default: iss-tracker.home.arpa)
#   ISS_OTA_WAIT_S  secondi di attesa per il RESET (default: 120)
#   ISS_OTA_PORT    porta TCP sul server a cui il tracker si connette per
#                   scaricare il firmware: va aperta nel firewall del server
#                   (default: 40000)
set -euo pipefail

TRACKER="${ISS_OTA_HOST:-iss-tracker.home.arpa}"
WAIT_S="${ISS_OTA_WAIT_S:-120}"
HOST_PORT="${ISS_OTA_PORT:-40000}"
ESPOTA="$HOME/.platformio/packages/framework-arduinoespressif32/tools/espota.py"

cd "$(dirname "$0")/.."

PASS=$(sed -n 's/^#define OTA_PASSWORD "\(.*\)"$/\1/p' include/secrets.h)
[[ -n "$PASS" ]] || { echo "OTA_PASSWORD mancante in include/secrets.h" >&2; exit 1; }
[[ -f "$ESPOTA" ]] || { echo "espota.py non trovato: $ESPOTA" >&2; exit 1; }

# .env letto senza eseguirlo (niente source): si estraggono solo le chiavi che servono.
env_value() {
  [[ -f .env ]] || return 0
  local value
  value=$(sed -n "s/^$1=//p" .env | tail -n1)
  value="${value%\"}"; value="${value#\"}"
  value="${value%\'}"; value="${value#\'}"
  printf '%s' "$value"
}
SSH_TARGET="${ISS_OTA_SSH:-$(env_value ISS_OTA_SSH)}"
[[ -n "$SSH_TARGET" ]] || { echo "ISS_OTA_SSH mancante: impostala in .env" >&2; exit 1; }
SERVER_PASSWORD=$(env_value SERVER_PASSWORD)
if [[ -n "$SERVER_PASSWORD" ]]; then
  command -v sshpass >/dev/null || { echo "SERVER_PASSWORD impostata ma sshpass non installato" >&2; exit 1; }
  export SSHPASS="$SERVER_PASSWORD"
  remote() { sshpass -e ssh "$@"; }
  rcopy() { sshpass -e scp "$@"; }
else
  remote() { ssh "$@"; }
  rcopy() { scp "$@"; }
fi

pio run

REMOTE_DIR=$(remote "$SSH_TARGET" mktemp -d /tmp/iss-ota.XXXXXX)
trap 'remote "$SSH_TARGET" rm -rf "$REMOTE_DIR"' EXIT
rcopy -q .pio/build/xiao_esp32c3/firmware.bin "$ESPOTA" "$SSH_TARGET:$REMOTE_DIR/"

echo ">>> Premi RESET sul tracker (attendo fino a ${WAIT_S}s)"

# La password viaggia nello script inviato su stdin, non negli argomenti di ssh.
{
  printf 'PASS=%q\n' "$PASS"
  cat <<'EOF'
dir=$1 host=$2 wait=$3 port=$4
deadline=$((SECONDS + wait))
# Dopo il RESET il tracker prima aggiorna lo schermo, poi apre la finestra OTA:
# si ritenta finché risponde o scade il tempo.
until python3 "$dir/espota.py" -i "$host" -a "$PASS" -f "$dir/firmware.bin" -P "$port" -t 2 -r </dev/null; do
  if (( SECONDS >= deadline )); then
    echo "Timeout: $host non ha risposto" >&2
    exit 1
  fi
  sleep 2
done
EOF
} | remote "$SSH_TARGET" bash -s -- "$REMOTE_DIR" "$TRACKER" "$WAIT_S" "$HOST_PORT"

echo ">>> Aggiornamento completato, il tracker si riavvia"
