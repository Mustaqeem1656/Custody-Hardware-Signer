import { useState } from 'react';
import { agentPubkey, getJson, postForm, usePoll, shortKey } from '../api.js';

// Top bar: the owner's signing device address (host:port, e.g. the Pi on
// Wi-Fi) and binding that device's public key, plus its backup key, to the owner.
// One-click addresses: the Pi on Wi-Fi, or an agent running on this laptop.
const QUICK = ['custody-pi.local:9090', 'localhost:9090'];

export default function DeviceBar({ owner, address, setAddress }) {
  const [reg, refresh] = usePoll(() => (owner ? getJson('/api/register', { owner_id: owner }) : null), [owner], 4000);
  const [msg, setMsg] = useState(null);
  const [busy, setBusy] = useState(false);

  const register = async () => {
    setBusy(true);
    setMsg(null);
    const pk = await agentPubkey(address);
    if (!pk.ok) {
      setMsg({ ok: false, text: pk.data.error });
      setBusy(false);
      return;
    }
    const fields = { owner_id: owner, public_key: pk.data.public_key };
    if (pk.data.backup_public_key) fields.backup_public_key = pk.data.backup_public_key;
    const r = await postForm('/api/register', fields);
    setMsg(r.ok
      ? { ok: true, text: `Registered ${address} for ${owner}${r.data.backup_registered ? ' with backup key' : ', no backup key'}` }
      : { ok: false, text: r.data.error });
    setBusy(false);
    refresh();
  };

  const d = reg.ok ? reg.data : null;
  const badge = !owner ? ['pending', 'no owner']
    : !d ? ['pending', 'checking']
    : d.status === 'active' ? ['matched', `device ${shortKey(d.public_key)}${d.backup_registered ? ', backup on file' : ''}`]
    : d.status === 'revoked' ? ['rejected', 'device revoked']
    : ['pending', 'no device registered'];

  return (
    <div className="device-bar">
      <label className="inline">
        <span>Device</span>
        <input
          type="text"
          value={address}
          onChange={(e) => setAddress(e.target.value)}
          placeholder="host:port"
          className="mono addr"
          spellCheck={false}
          autoComplete="off"
        />
      </label>
      {QUICK.map((q) => (
        <button key={q} type="button" className="quick mono" onClick={() => setAddress(q)} disabled={address === q}>{q}</button>
      ))}
      <span className={`status ${badge[0]}`} title={d?.public_key || ''}>{badge[1]}</span>
      {d?.frozen && <span className="status rejected">account frozen</span>}
      {owner && d && d.status === 'none' && (
        <button onClick={register} disabled={busy}>{busy ? 'Registering' : 'Register device'}</button>
      )}
      {msg && <span className={msg.ok ? 'success inline-msg' : 'error inline-msg'}>{msg.text}</span>}
    </div>
  );
}
