import { useState } from 'react';
import { getJson, postForm, usePoll, fmtTime, shortKey } from '../api.js';
import SignedRequest from './SignedRequest.jsx';

export default function HoldingsTab({ owner }) {
  const [state, refresh] = usePoll(() => getJson('/api/holdings', { owner_id: owner }), [owner]);
  const holdings = state.data?.holdings || [];

  return (
    <>
      <div className="panel">
        <div className="panel-head">
          <h2>Positions for {owner}{state.data?.frozen ? ' (account frozen)' : ''}</h2>
          <span className="meta mono">root {shortKey(state.data?.root)}</span>
        </div>
        {!state.ok && !state.loading && <p className="error">{state.data?.error}</p>}
        <table>
          <thead>
            <tr>
              <th>Instrument</th>
              <th className="num">Units held</th>
              <th className="num">In open sell orders</th>
              <th className="num">Available to sell</th>
              <th>Status</th>
            </tr>
          </thead>
          <tbody>
            {holdings.length === 0 && (
              <tr><td colSpan={5} className="muted">{owner} holds no units. The issuer can mint some below.</td></tr>
            )}
            {holdings.map((h) => (
              <tr key={h.instrument}>
                <td>{h.instrument}</td>
                <td className="num">{h.units}</td>
                <td className="num">{h.reserved}</td>
                <td className="num">{h.available}</td>
                <td>{h.frozen ? <span className="status rejected">instrument frozen</span> : <span className="muted">tradable</span>}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>

      <div className="panel">
        <div className="panel-head">
          <h2>Holding intervals</h2>
          <span className="meta">Input to the coupon calculator</span>
        </div>
        <table>
          <thead><tr><th>Instrument</th><th>From</th><th>To</th><th className="num">Units</th></tr></thead>
          <tbody>
            {holdings.length === 0 && <tr><td colSpan={4} className="muted">No open positions.</td></tr>}
            {holdings.flatMap((h) =>
              h.history.map((iv, i) => (
                <tr key={h.instrument + i}>
                  <td>{h.instrument}</td>
                  <td className="mono">{fmtTime(iv.start)}</td>
                  <td className="mono">{fmtTime(iv.end)}</td>
                  <td className="num">{iv.units}</td>
                </tr>
              ))
            )}
          </tbody>
        </table>
      </div>

      <IssuePanel owner={owner} onDone={refresh} />
    </>
  );
}

function IssuePanel({ owner, onDone }) {
  const [instrument, setInstrument] = useState('BOND-A');
  const [units, setUnits] = useState('100');

  const submit = async ({ fields, signatures }) => {
    const r = await postForm('/api/issue', { ...fields, signature: signatures.issuer || '' });
    onDone();
    return r.ok
      ? { ok: true, text: `ISSUER minted ${r.data.units} ${r.data.instrument} to ${r.data.owner_id}. Balance now ${r.data.balance}. Audit entry ${r.data.audit_seq}.` }
      : { ok: false, text: r.data.error };
  };

  return (
    <div className="panel form">
      <div className="panel-head">
        <h2>Issue units</h2>
        <span className="meta">Minting needs the issuer key, held offline by keytool</span>
      </div>
      <div className="row">
        <label>Instrument<input value={instrument} onChange={(e) => setInstrument(e.target.value)} /></label>
        <label>Units<input value={units} onChange={(e) => setUnits(e.target.value)} inputMode="numeric" /></label>
      </div>
      <SignedRequest
        type="issue"
        values={{ owner_id: owner, instrument: instrument.trim(), units: units.trim() }}
        signers={[{ name: 'issuer', label: 'Issuer', keyFile: '~/custody-keys/issuer.priv' }]}
        onSubmit={submit}
        submitLabel={`Issue to ${owner}`}
      />
    </div>
  );
}
