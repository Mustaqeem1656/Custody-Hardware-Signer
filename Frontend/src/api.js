import { useEffect, useRef, useState, useCallback } from 'react';

// ---------------------------------------------------------------------------
// Backend: every call goes to a relative /api/... URL. In development the Vite
// proxy forwards it to the C++ server on localhost:8080.
// ---------------------------------------------------------------------------
async function request(url, options, unreachable) {
  let res;
  try {
    res = await fetch(url, options);
  } catch {
    return { ok: false, status: 0, data: { error: unreachable } };
  }
  let data;
  try {
    data = await res.json();
  } catch {
    data = { error: `HTTP ${res.status} with a non-JSON body` };
  }
  return { ok: res.ok, status: res.status, data };
}

const BACKEND_DOWN = 'Backend unreachable. Is custody_server running on port 8080?';

export function getJson(path, params = {}) {
  const qs = new URLSearchParams(params).toString();
  return request(qs ? `${path}?${qs}` : path, undefined, BACKEND_DOWN);
}

// The backend expects application/x-www-form-urlencoded bodies.
export function postForm(path, fields) {
  return request(path, {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: new URLSearchParams(fields).toString(),
  }, BACKEND_DOWN);
}

// Re-fetches every `ms` milliseconds while the component is on screen.
export function usePoll(fetcher, deps, ms = 2000) {
  const [state, setState] = useState({ loading: true, ok: false, status: 0, data: null });
  const fetchRef = useRef(fetcher);
  fetchRef.current = fetcher;
  const refresh = useCallback(async () => {
    const r = await fetchRef.current();
    if (r) setState({ loading: false, ...r });
  }, []);
  useEffect(() => {
    let alive = true;
    const tick = async () => {
      const r = await fetchRef.current();
      if (alive && r) setState({ loading: false, ...r });
    };
    tick();
    const id = setInterval(tick, ms);
    return () => { alive = false; clearInterval(id); };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, deps);
  return [state, refresh];
}

// ---------------------------------------------------------------------------
// Canonical messages: a mirror of shared/canonical_message.h. The browser
// builds the same bytes only to SHOW them (and their hash) to the user, and
// to print keytool commands. The device builds its own copy from the fields
// and signs that; the backend rebuilds it again to verify.
// ---------------------------------------------------------------------------
export const SPECS = {
  order: ['owner_id', 'instrument', 'side', 'units', 'price', 'nonce', 'ts'],
  cancel: ['owner_id', 'order_id', 'nonce', 'ts'],
  issue: ['owner_id', 'instrument', 'units', 'nonce', 'ts'],
  revoke: ['owner_id', 'public_key', 'nonce', 'ts'],
  recover: ['owner_id', 'new_public_key', 'new_backup_key', 'nonce', 'ts'],
  override: ['action', 'subject', 'instrument', 'units', 'to_owner', 'case_ref', 'nonce', 'ts'],
};
const FIELD_RE = /^[A-Za-z0-9._:-]{1,160}$/;

export function buildMessage(type, values) {
  const spec = SPECS[type];
  if (!spec) return { error: `unknown type ${type}` };
  for (const f of spec) {
    const v = values[f];
    if (v === undefined || v === '') return { error: `${f} is required` };
    if (!FIELD_RE.test(String(v))) return { error: `${f} may only use letters, digits and . _ : -` };
  }
  return { message: ['v2', type, ...spec.map((f) => String(values[f]))].join('|') };
}

export async function shortHash(text) {
  if (!crypto?.subtle) return '';
  const buf = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text));
  return [...new Uint8Array(buf)].slice(0, 4).map((b) => b.toString(16).padStart(2, '0')).join('');
}

export function newNonce() {
  return crypto.randomUUID();
}
export function nowTs() {
  return String(Math.floor(Date.now() / 1000));
}
export const NONCE_WINDOW_S = 300;

// Command the operator runs in Ubuntu, from the project folder, to sign with an
// institutional key held by keytool (never in the browser).
export function keytoolCommand(keyFile, message) {
  return `./Backend/build/custody_keytool sign ${keyFile} '${message}'`;
}

// ---------------------------------------------------------------------------
// Signing device (pi-agent). The browser talks to it directly, not through
// the Vite proxy: it is the investor's own device, often on another machine
// (the Pi on Wi-Fi). Only order fields go to it; only a signature comes back.
// ---------------------------------------------------------------------------
export const DEFAULT_DEVICE = 'custody-pi.local:9090';

export function agentUrl(address) {
  const a = address.trim();
  return /^https?:\/\//.test(a) ? a.replace(/\/$/, '') : `http://${a}`;
}

function agentRequest(address, path, options) {
  return request(agentUrl(address) + path, options,
    `Signing device unreachable at ${address}. Is pi_agent running there, and is this page's origin in its allow_origin list?`);
}

export function agentPubkey(address) {
  return agentRequest(address, '/pubkey');
}

export function agentSign(address, type, fields) {
  return agentRequest(address, '/sign', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: new URLSearchParams({ type, ...fields }).toString(),
  });
}

// ---------------------------------------------------------------------------
// Formatting
// ---------------------------------------------------------------------------
export function fmtTime(epoch) {
  if (epoch === -1) return 'open';
  return new Date(epoch * 1000).toLocaleTimeString([], { hour12: false });
}
export function fmtDateTime(epoch) {
  return new Date(epoch * 1000).toLocaleString([], { hour12: false });
}
export function fmtNum(n, digits = 2) {
  return Number(n).toLocaleString(undefined, { minimumFractionDigits: digits, maximumFractionDigits: digits });
}
export function shortKey(h) {
  return h ? `${h.slice(0, 10)}...${h.slice(-6)}` : '';
}
// Kept for existing imports.
export const shortHashText = shortKey;
