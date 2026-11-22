import { useEffect, useState } from 'react';
import { getJson, usePoll, fmtTime } from '../api.js';

// Recomputes a Merkle proof in the browser with the Web Crypto API, so the
// check does not depend on trusting the server's own "verified" flag.
async function sha256Hex(text) {
  const buf = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text));
  return [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

async function verifyInBrowser(proof) {
  if (!proof.found || !crypto?.subtle) return null;
  let h = await sha256Hex(proof.leaf);
  for (const step of proof.path) h = await sha256Hex(step.position === 'left' ? step.hash + h : h + step.hash);
  return h === proof.root;
}

export default function LedgerTab({ owner }) {
  const [root] = usePoll(() => getJson('/api/ledger/root'), [], 1500);
  const [proofs] = usePoll(() => getJson('/api/ledger/proof', { owner_id: owner }), [owner], 3000);
  const list = proofs.data?.proofs || [];

  return (
    <>
      <div className="panel">
        <div className="panel-head">
          <h2>Current Merkle root</h2>
          <span className="meta">
            {root.ok ? `${root.data.leaf_count} ownership records, read at ${fmtTime(root.data.at)}` : ''}
          </span>
        </div>
        {root.ok ? <code className="hash big">{root.data.root}</code> : !root.loading && <p className="error">{root.data?.error}</p>}
        <p className="muted small">
          SHA-256 over every owner|instrument|units record. Any change to any balance changes this value.
        </p>
      </div>

      <div className="panel">
        <div className="panel-head">
          <h2>Inclusion proofs for {owner}</h2>
          <span className="meta">One per instrument held</span>
        </div>
        {list.length === 0 && <p className="muted">{owner} has no records in the ledger, so there is nothing to prove.</p>}
        {list.map((p) => <ProofView key={p.instrument} instrument={p.instrument} proof={p.proof} />)}
      </div>
    </>
  );
}

function ProofView({ instrument, proof }) {
  const [browserOk, setBrowserOk] = useState(null);
  useEffect(() => {
    let alive = true;
    verifyInBrowser(proof).then((v) => alive && setBrowserOk(v));
    return () => { alive = false; };
  }, [proof.leaf, proof.root]);

  return (
    <div className="proof">
      <div className="proof-head">
        <b>{instrument}</b>
        <span className="mono muted">leaf {proof.leaf_index + 1} of {proof.leaf_count}, {proof.path.length} sibling hashes</span>
        <span className={browserOk ? 'status matched' : 'status rejected'}>
          {browserOk === null ? 'not checked' : browserOk ? 'verified in browser' : 'verification failed'}
        </span>
      </div>
      <table className="compact">
        <tbody>
          <tr><td className="label">Leaf record</td><td className="mono">{proof.leaf}</td></tr>
          <tr><td className="label">Leaf hash</td><td className="mono hash">{proof.leaf_hash}</td></tr>
          {proof.path.map((s, i) => (
            <tr key={i}>
              <td className="label">Level {i + 1} sibling ({s.position})</td>
              <td className="mono hash">{s.hash}</td>
            </tr>
          ))}
          <tr><td className="label">Expected root</td><td className="mono hash">{proof.root}</td></tr>
        </tbody>
      </table>
    </div>
  );
}
