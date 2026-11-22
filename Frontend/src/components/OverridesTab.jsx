import { useState } from 'react';
import { getJson, postForm, usePoll } from '../api.js';
import SignedRequest from './SignedRequest.jsx';

const ACTIONS = {
  freeze_owner: { label: 'Freeze an owner', subject: 'Owner to freeze' },
  unfreeze_owner: { label: 'Unfreeze an owner', subject: 'Owner to unfreeze' },
  freeze_instrument: { label: 'Freeze an instrument', subject: 'Instrument to freeze' },
  unfreeze_instrument: { label: 'Unfreeze an instrument', subject: 'Instrument to unfreeze' },
  court_transfer: { label: 'Court-ordered transfer', subject: 'From owner' },
};

const AUTHORITIES = [
  { name: 'court', label: 'Court', keyFile: '~/custody-keys/court.priv' },
  { name: 'regulator', label: 'Regulator', keyFile: '~/custody-keys/regulator.priv' },
  { name: 'depository', label: 'Depository', keyFile: '~/custody-keys/depository.priv' },
];

export default function OverridesTab() {
  const [status, refresh] = usePoll(() => getJson('/api/status'), [], 3000);
  const [action, setAction] = useState('freeze_owner');
  const [subject, setSubject] = useState('alice');
  const [instrument, setInstrument] = useState('BOND-A');
  const [units, setUnits] = useState('10');
  const [toOwner, setToOwner] = useState('bob');
  const [caseRef, setCaseRef] = useState('CASE-2026-001');
  const transfer = action === 'court_transfer';
  const s = status.data;

  const submit = async ({ fields, signatures }) => {
    const body = { ...fields };
    for (const [n, v] of Object.entries(signatures)) body[`sig_${n}`] = v;
    const r = await postForm('/api/override', body);
    refresh();
    return r.ok
      ? { ok: true, text: `Applied, signed by ${r.data.signed_by.join(' and ')}. Audit entry ${r.data.audit_seq}.` }
      : { ok: false, text: r.data.error };
  };

  return (
    <>
      <div className="panel">
        <div className="panel-head">
          <h2>Current restrictions</h2>
          <span className="meta">Any {s?.override_quorum ?? 2} of {AUTHORITIES.length} authority signatures are required</span>
        </div>
        {s && !s.trust_loaded && <p className="error">{s.trust_error}</p>}
        <table className="compact">
          <tbody>
            <tr><td className="label">Frozen owners</td><td className="mono">{s?.frozen_owners?.length ? s.frozen_owners.join(', ') : 'none'}</td></tr>
            <tr><td className="label">Frozen instruments</td><td className="mono">{s?.frozen_instruments?.length ? s.frozen_instruments.join(', ') : 'none'}</td></tr>
            {s && Object.entries(s.authorities || {}).map(([n, k]) => (
              <tr key={n}><td className="label">{n} key</td><td className="mono">{k}...</td></tr>
            ))}
          </tbody>
        </table>
      </div>

      <div className="panel form">
        <div className="panel-head">
          <h2>New legal override</h2>
          <span className="meta">Each authority signs separately with its own key. Every attempt, accepted or not, is written to the audit log.</span>
        </div>
        <div className="row">
          <label>Action
            <select value={action} onChange={(e) => setAction(e.target.value)}>
              {Object.entries(ACTIONS).map(([k, v]) => <option key={k} value={k}>{v.label}</option>)}
            </select>
          </label>
          <label>{ACTIONS[action].subject}<input value={subject} onChange={(e) => setSubject(e.target.value)} /></label>
          {transfer && <label>Instrument<input value={instrument} onChange={(e) => setInstrument(e.target.value)} /></label>}
          {transfer && <label>Units<input value={units} onChange={(e) => setUnits(e.target.value)} inputMode="numeric" /></label>}
          {transfer && <label>To owner<input value={toOwner} onChange={(e) => setToOwner(e.target.value)} /></label>}
          <label>Case reference<input value={caseRef} onChange={(e) => setCaseRef(e.target.value)} /></label>
        </div>
        <SignedRequest
          type="override"
          values={{
            action,
            subject: subject.trim(),
            instrument: transfer ? instrument.trim() : '-',
            units: transfer ? units.trim() : '-',
            to_owner: transfer ? toOwner.trim() : '-',
            case_ref: caseRef.trim(),
          }}
          signers={AUTHORITIES}
          required={s?.override_quorum ?? 2}
          onSubmit={submit}
          submitLabel="Submit override"
        />
      </div>
    </>
  );
}
