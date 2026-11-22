#!/usr/bin/env bash
# Builds and installs the signing agent on a Raspberry Pi (Raspberry Pi OS Lite 64-bit).
# Run ON THE PI, from the repository root:   bash pi-agent/deploy/setup_pi.sh [--with-chip] [--service]
#
#   (no flags)    install packages, add swap if needed, enable I2C, build with -j1,
#                 install /opt/custody/pi_agent and /etc/custody/agent.conf
#   --with-chip   also build Microchip cryptoauthlib (about 10 to 20 minutes on a Pi 3)
#   --service     also create the "custody" user and enable the systemd service
#
# Safe to re-run. It never touches the ATECC608A's lock bits.
set -euo pipefail
WITH_CHIP=0; SERVICE=0
for a in "$@"; do
  case "$a" in
    --with-chip) WITH_CHIP=1 ;;
    --service) SERVICE=1 ;;
    *) echo "unknown option $a"; exit 2 ;;
  esac
done
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
step() { echo; echo "==> $*"; }

step "Packages"
sudo apt-get update -qq
sudo apt-get install -y -qq build-essential cmake pkg-config git libgpiod-dev gpiod i2c-tools

step "Swap (a Pi 3 has 1 GB RAM; compiling the HTTP library needs more)"
SWAP_MB=$(free -m | awk '/^Swap:/ {print $2}')
if [ "${SWAP_MB:-0}" -lt 900 ]; then
  if [ -f /etc/dphys-swapfile ]; then
    sudo sed -i 's/^#\?CONF_SWAPSIZE=.*/CONF_SWAPSIZE=1024/' /etc/dphys-swapfile
    sudo systemctl restart dphys-swapfile
  elif [ ! -f /swapfile ]; then
    sudo fallocate -l 1G /swapfile && sudo chmod 600 /swapfile && sudo mkswap /swapfile && sudo swapon /swapfile
    grep -q '^/swapfile' /etc/fstab || echo '/swapfile none swap sw 0 0' | sudo tee -a /etc/fstab
  fi
fi
free -m | awk '/^Swap:/ {print "swap now " $2 " MB"}'

step "Enable I2C (for the OLED and the chip)"
if command -v raspi-config >/dev/null; then sudo raspi-config nonint do_i2c 0; fi
ls /dev/i2c-* 2>/dev/null || echo "I2C device not visible yet: reboot once, then re-run."

if [ "$WITH_CHIP" -eq 1 ]; then
  step "Build cryptoauthlib (ATECC608A support)"
  if [ ! -f /usr/local/lib/libcryptoauth.so ]; then
    rm -rf /tmp/cryptoauthlib && git clone -q --depth 1 https://github.com/MicrochipTech/cryptoauthlib.git /tmp/cryptoauthlib
    cmake -S /tmp/cryptoauthlib -B /tmp/cryptoauthlib/build -DATCA_HAL_I2C=ON -DATCA_BUILD_SHARED_LIBS=ON -DCMAKE_BUILD_TYPE=Release
    cmake --build /tmp/cryptoauthlib/build -j1
    sudo cmake --install /tmp/cryptoauthlib/build && sudo ldconfig
  else
    echo "already installed"
  fi
fi

step "Build pi_agent with -j1"
cmake -S "$REPO/pi-agent" -B "$REPO/pi-agent/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$REPO/pi-agent/build" -j1

step "Install"
sudo install -d -m 0755 /opt/custody /etc/custody
sudo install -m 0755 "$REPO/pi-agent/build/pi_agent" /opt/custody/pi_agent
if [ ! -f /etc/custody/agent.conf ]; then
  sudo install -m 0644 "$REPO/pi-agent/deploy/agent.conf.example" /etc/custody/agent.conf
  echo "Installed /etc/custody/agent.conf. Edit owner, label and allow_origin."
else
  echo "Kept existing /etc/custody/agent.conf"
fi

if [ "$SERVICE" -eq 1 ]; then
  step "Service user and systemd unit"
  id custody >/dev/null 2>&1 || sudo useradd --system --no-create-home --shell /usr/sbin/nologin custody
  sudo usermod -a -G gpio,i2c custody
  sudo install -m 0644 "$REPO/pi-agent/deploy/custody-agent.service" /etc/systemd/system/custody-agent.service
  sudo systemctl daemon-reload
  sudo systemctl enable custody-agent
  echo "Enabled. Start with: sudo systemctl start custody-agent ; logs: journalctl -u custody-agent -f"
  echo "First start asks for a new PIN on the keypad (type it, press #, repeat)."
fi

step "Done"
/opt/custody/pi_agent --chip-info || true
echo "Run interactively (terminal + console, no hardware):"
echo "  /opt/custody/pi_agent --data-dir ~/custody-device --pin-input terminal --display console --signer software --owner alice"
