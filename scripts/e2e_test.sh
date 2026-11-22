#!/usr/bin/env bash
# End-to-end test of backend + signing agents + keytool, in isolated temp dirs.
# Run in Ubuntu (WSL):   bash scripts/e2e_test.sh
# Agents run in terminal mode; this script "types" approvals and PINs by
# appending to a file each agent reads as its stdin.
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SERVER="$ROOT/Backend/build/custody_server"
KEYTOOL="$ROOT/Backend/build/custody_keytool"
AGENT="$ROOT/pi-agent/build/pi_agent"
for b in "$SERVER" "$KEYTOOL" "$AGENT"; do [ -x "$b" ] || { echo "missing $b: build first"; exit 1; }; done

T=$(mktemp -d)
PORT=8180
B=http://127.0.0.1:$PORT/api
PASS=0; FAIL=0
PIDS=()
cleanup() { for p in "${PIDS[@]}"; do kill "$p" 2>/dev/null; done; pkill -f "tail -n +1 -f $T" 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT

j() { python3 -c "import sys,json; d=json.load(sys.stdin); print(eval(sys.argv[1]))" "$1" 2>/dev/null; }
check() { # name expected actual
  if [ "$2" == "$3" ]; then PASS=$((PASS+1)); printf "  PASS  %-58s %s\n" "$1" "$3"
  else FAIL=$((FAIL+1)); printf "  FAIL  %-58s expected %s, got %s\n" "$1" "$2" "$3"; fi
}
code() { tail -n1 <<<"$1"; }   # last line = HTTP status
body() { sed '$d' <<<"$1"; }

start_server() {
  "$SERVER" --port $PORT --data-dir "$T/data" --no-llm > "$T/server.log" 2>&1 &
  SERVER_PID=$!
  PIDS+=($SERVER_PID)
  for _ in $(seq 1 50); do curl -s -o /dev/null $B/status && return; sleep 0.1; done
  echo "server did not start"; cat "$T/server.log"; exit 1
}
start_agent() { # name port [extra args]
  local n=$1 p=$2; shift 2
  printf '1111\n1111\n' > "$T/$n.in"
  tail -n +1 -f "$T/$n.in" | "$AGENT" --port "$p" --data-dir "$T/$n-device" --label "$n" "$@" > "$T/$n.log" 2>&1 &
  PIDS+=($!)
  for _ in $(seq 1 50); do curl -s -o /dev/null "127.0.0.1:$p/pubkey" && return; sleep 0.1; done
  echo "agent $n did not start"; cat "$T/$n.log"; exit 1
}
now() { date +%s; }
nonce() { head -c 8 /dev/urandom | od -An -tx1 | tr -d ' \n'; }

# device_sign <agent> <port> <approve:a|d> <pin> <type> k=v...   -> prints body + status line
device_sign() {
  local n=$1 p=$2 ap=$3 pin=$4 type=$5; shift 5
  printf '%s\n%s\n' "$ap" "$pin" >> "$T/$n.in"
  local args=(--data-urlencode "type=$type"); for kv in "$@"; do args+=(--data-urlencode "$kv"); done
  curl -s -X POST "127.0.0.1:$p/sign" "${args[@]}" -w '\n%{http_code}'
}
post() { local path=$1; shift; local args=(); for kv in "$@"; do args+=(--data-urlencode "$kv"); done; curl -s -X POST "$B$path" "${args[@]}" -w '\n%{http_code}'; }
ksign() { "$KEYTOOL" sign "$1" "$2"; }

# signed order through a device, then submitted. Echo: status of backend call
order() { # agent port owner side units price [nonce] [ts]
  local n=$1 p=$2 o=$3 s=$4 u=$5 pr=$6 nc=${7:-$(nonce)} ts=${8:-$(now)}
  local r; r=$(device_sign "$n" "$p" a 1111 order owner_id=$o instrument=BOND-A side=$s units=$u price=$pr nonce=$nc ts=$ts)
  local sig; sig=$(body "$r" | j 'd["signature"]')
  LAST_SIG=$sig; LAST_NONCE=$nc; LAST_TS=$ts
  post /orders owner_id=$o instrument=BOND-A side=$s units=$u price=$pr nonce=$nc ts=$ts signature=$sig
}

echo "== setup: keys, server, devices"
"$KEYTOOL" init-trust "$T/keys" "$T/data" > /dev/null
start_server
"$AGENT" --data-dir "$T/alice-device" --label alice --make-recovery "$T/alice.recovery" > /dev/null
start_agent alice 9190
start_agent bob 9191
APK=$(curl -s 127.0.0.1:9190/pubkey | j 'd["public_key"]'); ABK=$(curl -s 127.0.0.1:9190/pubkey | j 'd["backup_public_key"]')
BPK=$(curl -s 127.0.0.1:9191/pubkey | j 'd["public_key"]')
check "register alice with backup key" 200 "$(code "$(post /register owner_id=alice public_key=$APK backup_public_key=$ABK)")"
check "register bob" 200 "$(code "$(post /register owner_id=bob public_key=$BPK)")"
check "re-register alice with another key refused" 409 "$(code "$(post /register owner_id=alice public_key=$BPK)")"

echo "== issuance needs the issuer key"
M=$("$KEYTOOL" build issue owner_id=alice instrument=BOND-A units=100)
F=(owner_id=alice instrument=BOND-A units=100 nonce=$(cut -d'|' -f6 <<<"$M") ts=$(cut -d'|' -f7 <<<"$M"))
check "issue signed by a non-issuer key rejected" 401 "$(code "$(post /issue "${F[@]}" signature=$(ksign "$T/keys/court.priv" "$M"))")"
check "issue signed by issuer accepted" 200 "$(code "$(post /issue "${F[@]}" signature=$(ksign "$T/keys/issuer.priv" "$M"))")"
check "replayed issuance rejected" 409 "$(code "$(post /issue "${F[@]}" signature=$(ksign "$T/keys/issuer.priv" "$M"))")"

echo "== trading"
check "alice signs and sells 10 @ 100" 200 "$(code "$(order alice 9190 alice sell 10 100)")"
R=$(order bob 9191 bob buy 10 100)
check "bob signs and buys 10 @ 100" 200 "$(code "$R")"
check "bob's order matched" matched "$(body "$R" | j 'd["order"]["status"]')"
check "alice now holds" 90 "$(curl -s "$B/holdings?owner_id=alice" | j 'd["holdings"][0]["units"]')"
check "bob now holds" 10 "$(curl -s "$B/holdings?owner_id=bob" | j 'd["holdings"][0]["units"]')"

echo "== cancellation"
R=$(order alice 9190 alice sell 5 120); OID=$(body "$R" | j 'd["order"]["id"]')
check "book shows alice's ask" 1 "$(curl -s "$B/orderbook?instrument=BOND-A" | j 'len(d["asks"])')"
NC=$(nonce); TS=$(now)
R=$(device_sign alice 9190 a 1111 cancel owner_id=alice order_id=$OID nonce=$NC ts=$TS); S=$(body "$R" | j 'd["signature"]')
check "bob cannot cancel alice's order (bad signature for bob)" 401 "$(code "$(post /orders/cancel owner_id=bob order_id=$OID nonce=$NC ts=$TS signature=$S)")"
check "alice cancels with a device-signed request" 200 "$(code "$(post /orders/cancel owner_id=alice order_id=$OID nonce=$NC ts=$TS signature=$S)")"
check "ask removed from book" 0 "$(curl -s "$B/orderbook?instrument=BOND-A" | j 'len(d["asks"])')"

echo "== attacks on orders"
NC=$(nonce); TS=$(now)
R=$(device_sign alice 9190 a 1111 order owner_id=alice instrument=BOND-A side=sell units=5 price=100 nonce=$NC ts=$TS); S=$(body "$R" | j 'd["signature"]')
check "tampered price rejected" 401 "$(code "$(post /orders owner_id=alice instrument=BOND-A side=sell units=5 price=1 nonce=$NC ts=$TS signature=$S)")"
check "reformatted price 100.0 rejected" 401 "$(code "$(post /orders owner_id=alice instrument=BOND-A side=sell units=5 price=100.0 nonce=$NC ts=$TS signature=$S)")"
order bob 9191 bob buy 1 50 > /dev/null
check "replayed order rejected" 409 "$(code "$(post /orders owner_id=bob instrument=BOND-A side=buy units=1 price=50 nonce=$LAST_NONCE ts=$LAST_TS signature=$LAST_SIG)")"
check "unregistered owner rejected" 403 "$(code "$(order alice 9190 carol buy 1 100)")"
check "stale timestamp (10 min old) rejected" 400 "$(code "$(order bob 9191 bob buy 1 50 "$(nonce)" "$(( $(now) - 600 ))")")"
check "old placeholder signature rejected" 400 "$(code "$(post /orders owner_id=bob instrument=BOND-A side=buy units=1 price=1 nonce=x1 ts=$(now) signature=unsigned-dev-mode)")"
check "device reject (D) returns 403" 403 "$(code "$(device_sign bob 9191 d 1111 order owner_id=bob instrument=BOND-A side=buy units=1 price=1 nonce=$(nonce) ts=$(now))")"
check "device refuses other message types" 400 "$(code "$(device_sign bob 9191 a 1111 issue owner_id=bob instrument=X units=1 nonce=n ts=1)")"

echo "== revocation (issuer-signed, Bloom filter + exact set)"
M=$("$KEYTOOL" build revoke owner_id=bob public_key=$BPK)
check "revoke bob's device" 200 "$(code "$(post /admin/revoke owner_id=bob public_key=$BPK nonce=$(cut -d'|' -f5 <<<"$M") ts=$(cut -d'|' -f6 <<<"$M") signature=$(ksign "$T/keys/issuer.priv" "$M"))")"
check "revoked device's order rejected" 403 "$(code "$(order bob 9191 bob buy 1 50)")"
check "revoked key cannot be re-registered" 403 "$(code "$(post /register owner_id=dave public_key=$BPK)")"
check "device status shows revoked" revoked "$(curl -s "$B/register?owner_id=bob" | j 'd["status"]')"

echo "== recovery with the backup key"
start_agent alice2 9192
NPK=$(curl -s 127.0.0.1:9192/pubkey | j 'd["public_key"]')
M=$("$KEYTOOL" build recover owner_id=alice new_public_key=$NPK new_backup_key=-)
RF=(owner_id=alice new_public_key=$NPK new_backup_key=- nonce=$(cut -d'|' -f6 <<<"$M") ts=$(cut -d'|' -f7 <<<"$M"))
check "recovery signed by wrong key rejected" 401 "$(code "$(post /recover "${RF[@]}" signature=$(ksign "$T/keys/issuer.priv" "$M"))")"
check "recovery signed by backup key accepted" 200 "$(code "$(post /recover "${RF[@]}" signature=$(ksign "$T/alice.recovery" "$M"))")"
check "old device now rejected" 403 "$(code "$(order alice 9190 alice sell 1 200)")"
check "new device accepted" 200 "$(code "$(order alice2 9192 alice sell 1 200)")"
check "backup key works only once" 403 "$(code "$(post /recover "${RF[@]}" nonce=zz signature=$(ksign "$T/alice.recovery" "$M"))")"

echo "== legal override (2 of 3) and audit chain"
M=$("$KEYTOOL" build override action=freeze_owner subject=alice instrument=- units=- to_owner=- case_ref=CASE-2026-14)
OF=(action=freeze_owner subject=alice instrument=- units=- to_owner=- case_ref=CASE-2026-14 nonce=$(cut -d'|' -f9 <<<"$M") ts=$(cut -d'|' -f10 <<<"$M"))
check "override with 1 of 3 signatures rejected" 403 "$(code "$(post /override "${OF[@]}" sig_court=$(ksign "$T/keys/court.priv" "$M"))")"
check "override with a forged second signature rejected" 403 "$(code "$(post /override "${OF[@]}" sig_court=$(ksign "$T/keys/court.priv" "$M") sig_regulator=$(ksign "$T/keys/issuer.priv" "$M"))")"
check "override with 2 of 3 applied" 200 "$(code "$(post /override "${OF[@]}" sig_court=$(ksign "$T/keys/court.priv" "$M") sig_depository=$(ksign "$T/keys/depository.priv" "$M"))")"
check "frozen account's order rejected" 403 "$(code "$(order alice2 9192 alice sell 1 200)")"
check "frozen account's open orders were cancelled" 0 "$(curl -s "$B/orderbook?instrument=BOND-A" | j 'sum(a["units"] for a in d["asks"])')"
M=$("$KEYTOOL" build override action=court_transfer subject=alice instrument=BOND-A units=20 to_owner=bob case_ref=CASE-2026-15)
OF=(action=court_transfer subject=alice instrument=BOND-A units=20 to_owner=bob case_ref=CASE-2026-15 nonce=$(cut -d'|' -f9 <<<"$M") ts=$(cut -d'|' -f10 <<<"$M"))
check "court-ordered transfer (regulator + depository)" 200 "$(code "$(post /override "${OF[@]}" sig_regulator=$(ksign "$T/keys/regulator.priv" "$M") sig_depository=$(ksign "$T/keys/depository.priv" "$M"))")"
check "bob received 20 by court order" 30 "$(curl -s "$B/holdings?owner_id=bob" | j 'd["holdings"][0]["units"]')"
check "audit chain verifies" True "$(curl -s $B/audit | j 'd["verified"]')"
check "audit recorded the rejected override attempts" 2 "$(curl -s $B/audit | j 'sum(1 for e in d["entries"] if e["type"]=="override_rejected")')"

echo "== persistence across restart"
ROOT_BEFORE=$(curl -s $B/ledger/root | j 'd["root"]')
kill "$SERVER_PID"; wait "$SERVER_PID" 2>/dev/null
start_server
check "Merkle root identical after restart" "$ROOT_BEFORE" "$(curl -s $B/ledger/root | j 'd["root"]')"
check "registrations survive restart" revoked "$(curl -s "$B/register?owner_id=bob" | j 'd["status"]')"
check "freeze survives restart" True "$(curl -s "$B/register?owner_id=alice" | j 'd["frozen"]')"
check "used nonces survive restart (replay still rejected)" 409 "$(code "$(post /issue "${F[@]}" signature=$(ksign "$T/keys/issuer.priv" "$("$KEYTOOL" build issue owner_id=alice instrument=BOND-A units=100 nonce=$(cut -d'=' -f2 <<<"${F[3]}") ts=$(cut -d'=' -f2 <<<"${F[4]}"))"))")"
check "audit chain still verifies" True "$(curl -s $B/audit | j 'd["verified"]')"
python3 - "$T/data/state.json" <<'PY'
import json,sys
p=sys.argv[1]; s=json.load(open(p)); s["audit"][1]["details"]=s["audit"][1]["details"].replace("bob","mallory"); json.dump(s,open(p,"w"))
PY
kill "$SERVER_PID"; wait "$SERVER_PID" 2>/dev/null
start_server
check "tampered audit log detected on reload" False "$(curl -s $B/audit | j 'd["verified"]')"

echo "== PIN lockout on bob's device"
R1=$(code "$(device_sign alice2 9192 a 0000 order owner_id=alice instrument=BOND-A side=buy units=1 price=1 nonce=$(nonce) ts=$(now))")
R2=$(code "$(device_sign alice2 9192 a 0001 order owner_id=alice instrument=BOND-A side=buy units=1 price=1 nonce=$(nonce) ts=$(now))")
R3=$(code "$(device_sign alice2 9192 a 0002 order owner_id=alice instrument=BOND-A side=buy units=1 price=1 nonce=$(nonce) ts=$(now))")
R4=$(code "$(device_sign alice2 9192 a 1111 order owner_id=alice instrument=BOND-A side=buy units=1 price=1 nonce=$(nonce) ts=$(now))")
check "wrong PIN x3 then correct PIN" "401 401 423 423" "$R1 $R2 $R3 $R4"

echo
echo "RESULT: $PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
