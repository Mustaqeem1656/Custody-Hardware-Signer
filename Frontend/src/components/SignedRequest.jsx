import { useEffect, useMemo, useState } from 'react';
import { buildMessage, keytoolCommand, newNonce, nowTs, shortHash, NONCE_WINDOW_S } from '../api.js';

// An action signed OFFLINE by institutional keys (issuer, court, regulator,
// depository, or an owner's recovery key). The browser never holds those keys:
// it shows the exact message, the keytool command to sign it in Ubuntu, and
// collects the pasted signature(s).
//
// props:
//   type      canonical message type
//   values    fields except nonce and ts
//   signers   [{ name, keyFile, label }]  one signature box each
//   required  how many signatures are needed (default: all)
//   onSubmit  async ({ fields, signatures }) -> { ok, text }
export default function SignedRequest({ type, values, signers, required, onSubmit, submitLabel = 'Submit signed request' }) {
  const [stamp, setStamp] = useState(() => ({ nonce: newNonce(), ts: nowTs() }));
  const [sigs, setSigs] = useState({});
  const [hash, setHash] = useState('');
  const [result, setResult] = useState(null);
  const [now, setNow] = useState(Date.now());
  const [busy, setBusy] = useState(false);

  const valuesKey = JSON.stringify(values);
  // New nonce and timestamp whenever the content changes: an old signature no longer applies.
  useEffect(() => { setStamp({ nonce: newNonce(), ts: nowTs() }); setSigs({}); setResult(null); }, [valuesKey]);
  useEffect(() => { const id = setInterval(() => setNow(Date.now()), 1000); return () => clearInterval(id); }, []);

  const fields = useMemo(() => ({ ...values, ...stamp }), [valuesKey, stamp]); // eslint-disable-line react-hooks/exhaustive-deps
  const built = buildMessage(type, fields);
  useEffect(() => { if (built.message) shortHash(built.message).then(setHash); }, [built.message]);

  const age = Math.floor(now / 1000) - Number(stamp.ts);
  const left = NONCE_WINDOW_S - age;
  const filled = signers.filter((s) => (sigs[s.name] || '').trim()).length;
  const need = required ?? signers.length;

  const submit = async () => {
    setBusy(true);
    const signatures = {};
    for (const s of signers) if ((sigs[s.name] || '').trim()) signatures[s.name] = sigs[s.name].trim();
    const r = await onSubmit({ fields, signatures });
    setResult(r);
    setBusy(false);
  };

  if (built.error) return <p className="error">{built.error}</p>;

  return (
    <div className="signed-request">
      <table className="compact">
        <tbody>
          <tr><td className="label">Message</td><td className="mono hash">{built.message}</td></tr>
          <tr><td className="label">Hash</td><td className="mono">{hash}</td></tr>
          <tr>
            <td className="label">Valid for</td>
            <td className={left > 30 ? 'mono' : 'mono error'}>
              {left > 0 ? `${left} s (timestamp window is ${NONCE_WINDOW_S} s)` : 'expired: refresh to get a new timestamp'}
              {' '}
              <button type="button" onClick={() => { setStamp({ nonce: newNonce(), ts: nowTs() }); setSigs({}); setResult(null); }}>Refresh</button>
            </td>
          </tr>
        </tbody>
      </table>
      {signers.map((s) => (
        <div key={s.name} className="sig-box">
          <div className="sig-head">
            <b>{s.label}</b>
            <span className="muted small">Run in Ubuntu, from the project folder:</span>
          </div>
          <code className="cmd">{keytoolCommand(s.keyFile, built.message)}</code>
          <input
            className="mono wide"
            placeholder={`paste ${s.name} signature (128 hex characters)`}
            value={sigs[s.name] || ''}
            onChange={(e) => setSigs({ ...sigs, [s.name]: e.target.value })}
            spellCheck={false}
          />
        </div>
      ))}
      <div className="row tight">
        <button className="primary" onClick={submit} disabled={busy || left <= 0}>
          {busy ? 'Sending' : `${submitLabel} (${filled} of ${need} signatures)`}
        </button>
      </div>
      {result && <p className={result.ok ? 'success' : 'error'}>{result.text}</p>}
    </div>
  );
}
