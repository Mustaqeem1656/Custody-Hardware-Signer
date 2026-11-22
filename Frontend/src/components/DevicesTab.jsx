import { useState } from 'react';
import { agentPubkey, getJson, postForm, usePoll, fmtDateTime, shortKey } from '../api.js';
import SignedRequest from './SignedRequest.jsx';

export default function DevicesTab({ owner }) {
  const [list, refresh] = usePoll(() => getJson('/api/devices'), [], 3000);
  const [status] = usePoll(() => getJson('/api/status'), [], 5000);
  const devices = list.data?.devices || [];
  const me = devices.find((d) => d.owner_id === owner);

  return (
    <>
      <div className="panel">
        <div className="panel-head">
          <h2>Registered devices</h2>
          <span className="meta">
            {list.data?.revoked_keys ?? 0} revoked keys. Bloom filter: {status.data?.bloom_bits_set ?? 0} of {status.data?.bloom_bits ?? 8192} bits set.
          </span>
        </div>
        <table>
          <thead><tr><th>Owner</th><th>Device key</th><th>Backup key</th><th>Status</th><th>Registered</th></tr></thead>
          <tbody>
            {devices.length === 0 && <tr><td colSpan={5} className="muted">No devices registered yet.</td></tr>}
            {devices.map((d) => (
              <tr key={d.owner_id}>
                <td>{d.owner_id}</td>
                <td className="mono">{shortKey(d.public_key)}</td>
                <td>{d.backup_registered ? 'on file' : <span className="muted">none</span>}</td>
                <td>
                  <span className={`status ${d.status === 'active' ? 'matched' : 'rejected'}`}>{d.status}</span>
                  {d.frozen && <span className="status rejected spaced">frozen</span>}
                </td>
                <td className="mono">{d.registered_at ? fmtDateTime(d.registered_at) : ''}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      <RevokePanel owner={owner} device={me} onDone={refresh} />
      <RecoveryPanel owner={owner} device={me} onDone={refresh} />
    </>
  );
}

function RevokePanel({ owner, device, onDone }) {
  if (!device || device.status !== 'active') {
    return (
      <div className="panel"><div className="panel-head"><h2>Revoke device</h2></div>
        <p className="muted">{owner} has no active device to revoke.</p></div>
    );
  }
  const submit = async ({ fields, signatures }) => {
    const r = await postForm('/api/admin/revoke', { ...fields, signature: signatures.issuer || '' });
    onDone();
    return r.ok ? { ok: true, text: `Revoked. ${r.data.orders_cancelled.length} open order(s) cancelled. Audit entry ${r.data.audit_seq}.` } : { ok: false, text: r.data.error };
  };
  return (
    <div className="panel form">
      <div className="panel-head">
        <h2>Revoke {owner}'s device</h2>
        <span className="meta">Admin action. Use when a device is lost or stolen. Signed by the issuer key and audited.</span>
      </div>
      <SignedRequest
        type="revoke"
        values={{ owner_id: owner, public_key: device.public_key }}
        signers={[{ name: 'issuer', label: 'Issuer (admin)', keyFile: '~/custody-keys/issuer.priv' }]}
        onSubmit={submit}
        submitLabel="Revoke device"
      />
    </div>
  );
}

function RecoveryPanel({ owner, device, onDone }) {
  const [address, setAddress] = useState('localhost:9092');
  const [newKeys, setNewKeys] = useState(null);
  const [error, setError] = useState(null);

  if (!device) {
    return (
      <div className="panel"><div className="panel-head"><h2>Recover account</h2></div>
        <p className="muted">{owner} is not registered, so there is nothing to recover.</p></div>
    );
  }
  const fetchKey = async () => {
    setError(null);
    const pk = await agentPubkey(address);
    if (!pk.ok) { setError(pk.data.error); return; }
    if (pk.data.public_key === device.public_key) { setError('That is the current device. Start a NEW device (new data directory) for recovery.'); return; }
    setNewKeys({ pub: pk.data.public_key, backup: pk.data.backup_public_key || '-' });
  };
  const submit = async ({ fields, signatures }) => {
    const r = await postForm('/api/recover', { ...fields, signature: signatures.recovery || '' });
    onDone();
    return r.ok ? { ok: true, text: `Recovered. Old device ${r.data.revoked_old_key} revoked, new device active. Audit entry ${r.data.audit_seq}.` } : { ok: false, text: r.data.error };
  };
  return (
    <div className="panel form">
      <div className="panel-head">
        <h2>Recover {owner}'s account onto a new device</h2>
        <span className="meta">Signed with the recovery file created at enrollment. The old device is revoked.</span>
      </div>
      {!device.backup_registered && <p className="error">{owner} registered without a backup key, so self-recovery is not possible. A legal override is the only route.</p>}
      <div className="row">
        <label>New device address<input className="mono" value={address} onChange={(e) => setAddress(e.target.value)} /></label>
        <button type="button" onClick={fetchKey}>Read new device key</button>
      </div>
      {error && <p className="error">{error}</p>}
      {newKeys && (
        <SignedRequest
          type="recover"
          values={{ owner_id: owner, new_public_key: newKeys.pub, new_backup_key: newKeys.backup }}
          signers={[{ name: 'recovery', label: `${owner}'s recovery key`, keyFile: `~/custody-recovery/${owner}.recovery` }]}
          onSubmit={submit}
          submitLabel="Recover account"
        />
      )}
    </div>
  );
}
