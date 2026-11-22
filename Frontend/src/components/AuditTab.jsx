import { useEffect, useState } from 'react';
import { getJson, usePoll, fmtDateTime, shortKey } from '../api.js';

async function sha256Hex(text) {
  const buf = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text));
  return [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

// Recomputes the hash chain in the browser, so the check does not rely on the
// server's own "verified" flag. Details are hashed as the server stored them.
async function verifyChain(entries) {
  let prev = '0'.repeat(64);
  for (const e of entries) {
    const details = e.details_raw; // the exact bytes the server hashed
    if (e.prev_hash !== prev) return { ok: false, at: e.seq, why: 'prev_hash does not match the previous entry' };
    const h = await sha256Hex(`${e.prev_hash}|${e.seq}|${e.ts}|${e.type}|${details}`);
    if (h !== e.hash) return { ok: false, at: e.seq, why: 'contents do not match the hash' };
    prev = e.hash;
  }
  return { ok: true };
}

function summary(e) {
  const d = e.details || {};
  switch (e.type) {
    case 'register': return `${d.owner_id} registered device ${d.device_key}..., backup ${d.backup_key}`;
    case 'issue': return `ISSUER minted ${d.units} ${d.instrument} to ${d.owner_id}`;
    case 'revoke': return `${d.owner_id}'s device ${d.device_key}... revoked, ${d.orders_cancelled?.length ?? 0} orders cancelled`;
    case 'recover': return `${d.owner_id} recovered onto ${d.new_device_key}..., old ${d.old_device_key}... revoked`;
    case 'override': return `${d.action} ${d.subject}${d.action === 'court_transfer' ? ` -> ${d.to_owner}, ${d.units} ${d.instrument}` : ''} (${d.case_ref}), signed by ${d.valid_signatures?.join(' + ')}`;
    case 'override_rejected': return `REJECTED ${d.action} ${d.subject} (${d.case_ref}): ${d.reason}`;
    default: return JSON.stringify(d);
  }
}

export default function AuditTab() {
  const [state] = usePoll(() => getJson('/api/audit'), [], 3000);
  const [local, setLocal] = useState(null);
  const entries = state.data?.entries || [];
  const key = state.data?.head_hash;

  useEffect(() => {
    if (!crypto?.subtle || !state.ok) return;
    verifyChain(entries).then(setLocal);
  }, [key, state.ok]); // eslint-disable-line react-hooks/exhaustive-deps

  return (
    <>
      <div className="panel">
        <div className="panel-head">
          <h2>Hash-chained audit log</h2>
          <span className="meta">{entries.length} entries. Each hash covers the previous one, so editing any entry breaks every later link.</span>
        </div>
        <table className="compact">
          <tbody>
            <tr>
              <td className="label">Server check</td>
              <td>{state.ok && (state.data.verified
                ? <span className="status matched">chain verifies</span>
                : <span className="status rejected">BROKEN at entry {state.data.first_bad}: {state.data.reason}</span>)}</td>
            </tr>
            <tr>
              <td className="label">Browser check</td>
              <td>{local && (local.ok
                ? <span className="status matched">chain verifies (recomputed here)</span>
                : <span className="status rejected">BROKEN at entry {local.at}: {local.why}</span>)}</td>
            </tr>
            <tr><td className="label">Head hash</td><td className="mono hash">{key}</td></tr>
          </tbody>
        </table>
      </div>
      <div className="panel">
        <table>
          <thead><tr><th className="num">#</th><th>Time</th><th>Type</th><th>What happened</th><th>Hash</th><th>Previous</th></tr></thead>
          <tbody>
            {entries.length === 0 && <tr><td colSpan={6} className="muted">No audited actions yet.</td></tr>}
            {[...entries].reverse().map((e) => (
              <tr key={e.seq}>
                <td className="num">{e.seq}</td>
                <td className="mono">{fmtDateTime(e.ts)}</td>
                <td><span className={`status ${e.type === 'override_rejected' ? 'rejected' : e.type === 'override' ? 'pending' : 'matched'}`}>{e.type}</span></td>
                <td>{summary(e)}</td>
                <td className="mono">{shortKey(e.hash)}</td>
                <td className="mono muted">{shortKey(e.prev_hash)}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </>
  );
}
