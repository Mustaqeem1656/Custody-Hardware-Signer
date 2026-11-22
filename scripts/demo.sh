#!/usr/bin/env bash
# Demo helper: each command runs one attack (or setup step) against the
# running backend and prints what happened. See docs/DEMO.md for what to say.
# Run in Ubuntu (WSL), from the project folder:  bash scripts/demo.sh <command>
#
# Environment (defaults in brackets):
#   API     backend base URL            [http://127.0.0.1:8080/api]
#   DEVICE  alice's signing device      [localhost:9090]   e.g. custody-pi.local:9090
#   KEYS    institutional key folder    [~/custody-keys]
#
# Commands:
#   setup               issue 100 BOND-A to alice (issuer-signed)
#   issue OWNER INST N  issuer mints N units
#   tamper              device signs price 100, attacker sends price 1        -> 401
#   replay              a signed order is submitted twice                      -> 409
#   unregistered        order for "mallory", signed by a key nobody registered -> 403
#   revoke OWNER        issuer revokes OWNER's device (then try an order)      -> 403
#   freeze-one OWNER    freeze with only the court's signature                 -> 403
#   freeze OWNER        freeze with court + regulator                          -> 200
#   unfreeze OWNER      unfreeze with regulator + depository                   -> 200
#   frozen-order OWNER  OWNER (frozen) tries to trade, signed on DEVICE        -> 403
#   audit               show the audit log and whether the chain verifies
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
API=${API:-http://127.0.0.1:8080/api}
DEVICE=${DEVICE:-localhost:9090}
KEYS=${KEYS:-$HOME/custody-keys}
K="$ROOT/Backend/build/custody_keytool"
[ -x "$K" ] || { echo "build the backend first (custody_keytool missing)"; exit 1; }

j() { python3 -c "import sys,json; d=json.load(sys.stdin); print(eval(sys.argv[1]))" "$1"; }
say() { printf '\n\033[1m%s\033[0m\n' "$*"; }
show() { # pretty-print a response: body then HTTP status
  local r="$1"; local code; code=$(tail -n1 <<<"$r")
  printf '  HTTP %s  ' "$code"; sed '$d' <<<"$r" | python3 -c "import sys,json
try:
  d=json.load(sys.stdin); print(d.get('error') or json.dumps({k:d[k] for k in list(d)[:6]}))
except Exception: print('(no JSON)')"
}
post() { local p=$1; shift; local a=(); for kv in "$@"; do a+=(--data-urlencode "$kv"); done; curl -s -X POST "$API$p" "${a[@]}" -w '\n%{http_code}'; }
field() { cut -d'|' -f"$2" <<<"$1"; }
nonce() { head -c 8 /dev/urandom | od -An -tx1 | tr -d ' \n'; }

device_sign() { # owner side units price nonce ts -> signature
  say "-> Approve on the device: check the screen, press A, enter the PIN"
  curl -s -X POST "http://$DEVICE/sign" --data-urlencode type=order --data-urlencode "owner_id=$1" \
    --data-urlencode instrument=BOND-A --data-urlencode "side=$2" --data-urlencode "units=$3" \
    --data-urlencode "price=$4" --data-urlencode "nonce=$5" --data-urlencode "ts=$6" | j 'd.get("signature") or d.get("error")'
}

override() { # action subject signer1 signer2...
  local action=$1 subject=$2; shift 2
  local M; M=$("$K" build override action=$action subject=$subject instrument=- units=- to_owner=- case_ref=DEMO-$(date +%H%M%S))
  local args=(action=$action subject=$subject instrument=- units=- to_owner=- case_ref=$(field "$M" 8) nonce=$(field "$M" 9) ts=$(field "$M" 10))
  for s in "$@"; do args+=("sig_$s=$("$K" sign "$KEYS/$s.priv" "$M")"); done
  echo "  message: $M"
  echo "  signed by: $*"
  show "$(post /override "${args[@]}")"
}

issue() {
  local M; M=$("$K" build issue owner_id=$1 instrument=$2 units=$3)
  show "$(post /issue owner_id=$1 instrument=$2 units=$3 nonce=$(field "$M" 6) ts=$(field "$M" 7) signature=$("$K" sign "$KEYS/issuer.priv" "$M"))"
}

case "${1:-}" in
  setup) say "Issuer mints 100 BOND-A to alice (signed with the issuer key)"; issue alice BOND-A 100 ;;
  issue) say "Issuer mints $4 $3 to $2"; issue "$2" "$3" "$4" ;;
  tamper)
    say "1. alice's device signs: sell 5 BOND-A at 100"
    N=$(nonce); TS=$(date +%s); S=$(device_sign alice sell 5 100 "$N" "$TS")
    say "2. An attacker in the middle changes the price to 1 and submits"
    show "$(post /orders owner_id=alice instrument=BOND-A side=sell units=5 price=1 nonce=$N ts=$TS signature=$S)" ;;
  replay)
    say "1. alice signs and submits: buy 1 BOND-A at 1 (rests in the book)"
    N=$(nonce); TS=$(date +%s); S=$(device_sign alice buy 1 1 "$N" "$TS")
    show "$(post /orders owner_id=alice instrument=BOND-A side=buy units=1 price=1 nonce=$N ts=$TS signature=$S)"
    say "2. An attacker who recorded that request sends it again"
    show "$(post /orders owner_id=alice instrument=BOND-A side=buy units=1 price=1 nonce=$N ts=$TS signature=$S)" ;;
  unregistered)
    say "mallory makes her own key and signs a perfectly valid order with it"
    TMP=$(mktemp -u); "$K" keygen "$TMP" >/dev/null
    M=$("$K" build order owner_id=mallory instrument=BOND-A side=buy units=1 price=100)
    show "$(post /orders owner_id=mallory instrument=BOND-A side=buy units=1 price=100 nonce=$(field "$M" 8) ts=$(field "$M" 9) signature=$("$K" sign "$TMP" "$M"))"
    rm -f "$TMP" ;;
  revoke)
    O=${2:?owner}; PK=$(curl -s "$API/register?owner_id=$O" | j 'd["public_key"]')
    say "Issuer revokes $O's device (key ${PK:0:16}...), e.g. reported stolen"
    M=$("$K" build revoke owner_id=$O public_key=$PK)
    show "$(post /admin/revoke owner_id=$O public_key=$PK nonce=$(field "$M" 5) ts=$(field "$M" 6) signature=$("$K" sign "$KEYS/issuer.priv" "$M"))"
    say "Now try any order from that device: expect 403 'device has been revoked'" ;;
  freeze-one) say "Freeze ${2:?owner} with ONLY the court's signature (needs 2 of 3)"; override freeze_owner "$2" court ;;
  freeze) say "Freeze ${2:?owner} with court + regulator"; override freeze_owner "$2" court regulator ;;
  unfreeze) say "Unfreeze ${2:?owner} with regulator + depository"; override unfreeze_owner "$2" regulator depository ;;
  frozen-order)
    O=${2:?owner}; say "$O is frozen and tries to sell 1 BOND-A (signed on the device)"
    N=$(nonce); TS=$(date +%s); S=$(device_sign "$O" sell 1 100 "$N" "$TS")
    show "$(post /orders owner_id=$O instrument=BOND-A side=sell units=1 price=100 nonce=$N ts=$TS signature=$S)" ;;
  audit)
    curl -s "$API/audit" | python3 -c "import sys,json
d=json.load(sys.stdin)
for e in d['entries']: print(f\"  #{e['seq']:<3} {e['type']:<18} {e['hash'][:12]}  prev {e['prev_hash'][:12]}\")
print('  chain verifies' if d['verified'] else f\"  CHAIN BROKEN at entry {d['first_bad']}: {d['reason']}\")" ;;
  *) sed -n '2,25p' "$0" ;;
esac
