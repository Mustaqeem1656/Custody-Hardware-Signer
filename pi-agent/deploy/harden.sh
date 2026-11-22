#!/usr/bin/env bash
# Pi hardening. Run ON THE PI:  sudo bash pi-agent/deploy/harden.sh [--disable-password-login]
#
# Without flags (safe, cannot lock you out):
#   - checks that SSH key login is set up for your user
#   - ufw firewall: deny incoming except SSH and the agent port, from the local network only
#   - unattended security updates
#   - the agent's dedicated user is created by setup_pi.sh --service
#
# --disable-password-login: ONLY after you have confirmed, in a second terminal,
#   that "ssh mustaqeem@custody-pi.local" logs in with your key and no password.
set -euo pipefail
[ "$(id -u)" -eq 0 ] || { echo "run with sudo"; exit 1; }
DISABLE_PW=0
[ "${1:-}" == "--disable-password-login" ] && DISABLE_PW=1
ADMIN="${SUDO_USER:-mustaqeem}"
AGENT_PORT=$(awk -F= '/^[[:space:]]*port[[:space:]]*=/ {gsub(/[[:space:]]/,"",$2); print $2}' /etc/custody/agent.conf 2>/dev/null || true)
AGENT_PORT=${AGENT_PORT:-9090}
step() { echo; echo "==> $*"; }

step "SSH key login for $ADMIN"
AK="/home/$ADMIN/.ssh/authorized_keys"
if [ -s "$AK" ]; then
  echo "found $(wc -l < "$AK") key(s) in $AK"
else
  echo "No SSH key installed for $ADMIN. On the laptop (PowerShell) run:"
  echo "  ssh-keygen -t ed25519"
  echo "  type \$env:USERPROFILE\\.ssh\\id_ed25519.pub | ssh $ADMIN@custody-pi.local \"mkdir -p ~/.ssh && chmod 700 ~/.ssh && cat >> ~/.ssh/authorized_keys && chmod 600 ~/.ssh/authorized_keys\""
  [ "$DISABLE_PW" -eq 1 ] && { echo "Refusing to disable password login without a key."; exit 1; }
fi

if [ "$DISABLE_PW" -eq 1 ]; then
  step "Disable SSH password login"
  cat > /etc/ssh/sshd_config.d/10-custody-hardening.conf <<'CONF'
PasswordAuthentication no
KbdInteractiveAuthentication no
PermitRootLogin no
PubkeyAuthentication yes
CONF
  sshd -t && systemctl reload ssh
  echo "Password login disabled. Keep this session open and test a new login before closing it."
  echo "Undo: sudo rm /etc/ssh/sshd_config.d/10-custody-hardening.conf && sudo systemctl reload ssh"
  exit 0
fi

step "Firewall (ufw): only SSH and port $AGENT_PORT, only from the local network"
apt-get install -y -qq ufw python3 >/dev/null
IFACE=$(ip route show default | awk '{print $5; exit}')
CIDR=$(ip -o -f inet addr show "$IFACE" | awk '{print $4; exit}')
LAN=$(python3 -c "import ipaddress,sys; print(ipaddress.ip_interface(sys.argv[1]).network)" "$CIDR")
echo "local network: $LAN on $IFACE"
ufw --force reset >/dev/null
ufw default deny incoming
ufw default allow outgoing
ufw allow from "$LAN" to any port 22 proto tcp comment 'SSH from LAN'
ufw allow from "$LAN" to any port "$AGENT_PORT" proto tcp comment 'custody agent from LAN'
ufw --force enable
ufw status verbose

step "Unattended security updates"
apt-get install -y -qq unattended-upgrades >/dev/null
echo 'APT::Periodic::Update-Package-Lists "1";
APT::Periodic::Unattended-Upgrade "1";' > /etc/apt/apt.conf.d/20auto-upgrades
systemctl enable --now unattended-upgrades >/dev/null 2>&1 || true
echo "enabled"

step "Agent account"
if id custody >/dev/null 2>&1; then
  echo "custody user: $(id custody)"
  echo "login shell: $(getent passwd custody | cut -d: -f7) (no interactive login)"
else
  echo "custody user not created yet: run  bash pi-agent/deploy/setup_pi.sh --service"
fi

echo
echo "Next: confirm key login works from a NEW terminal, then run"
echo "  sudo bash pi-agent/deploy/harden.sh --disable-password-login"
