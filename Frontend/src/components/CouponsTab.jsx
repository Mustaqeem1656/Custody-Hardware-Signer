import { useState } from 'react';
import { postForm, fmtNum, fmtTime } from '../api.js';

const nowSec = () => Math.floor(Date.now() / 1000);

export default function CouponsTab({ instrument, setInstrument }) {
  const [start, setStart] = useState(() => String(nowSec() - 600));
  const [end, setEnd] = useState(() => String(nowSec()));
  const [pool, setPool] = useState('1000');
  const [result, setResult] = useState(null);
  const [error, setError] = useState(null);

  const lastMinutes = (m) => {
    const n = nowSec();
    setStart(String(n - m * 60));
    setEnd(String(n));
  };

  const submit = async (e) => {
    e.preventDefault();
    const r = await postForm('/api/coupon/calculate', { instrument, period_start: start, period_end: end, pool });
    if (r.ok) { setResult(r.data); setError(null); } else { setError(r.data.error); setResult(null); }
  };

  const valid = (v) => /^\d+$/.test(v);

  return (
    <>
      <form className="panel form" onSubmit={submit}>
        <div className="panel-head">
          <h2>Coupon period</h2>
          <span className="meta">Times are Unix seconds. Payout is pro rata by units x seconds held.</span>
        </div>
        <div className="row">
          <label>Instrument<input value={instrument} onChange={(e) => setInstrument(e.target.value)} /></label>
          <label>
            Period start
            <input value={start} onChange={(e) => setStart(e.target.value)} className="mono" />
            <small className="mono muted">{valid(start) ? new Date(start * 1000).toLocaleString() : 'not a timestamp'}</small>
          </label>
          <label>
            Period end
            <input value={end} onChange={(e) => setEnd(e.target.value)} className="mono" />
            <small className="mono muted">{valid(end) ? new Date(end * 1000).toLocaleString() : 'not a timestamp'}</small>
          </label>
          <label>Pool<input value={pool} onChange={(e) => setPool(e.target.value)} inputMode="decimal" /></label>
          <button type="submit" className="primary">Calculate payouts</button>
        </div>
        <div className="row tight">
          <button type="button" onClick={() => lastMinutes(5)}>Last 5 min</button>
          <button type="button" onClick={() => lastMinutes(60)}>Last hour</button>
          <button type="button" onClick={() => lastMinutes(60 * 24)}>Last 24 h</button>
        </div>
        {error && <p className="error">{error}</p>}
      </form>

      {result && (
        <div className="panel">
          <div className="panel-head">
            <h2>Payouts for {result.instrument}</h2>
            <span className="meta mono">
              {fmtTime(result.period_start)} to {fmtTime(result.period_end)}, {result.total_unit_seconds} unit-seconds total
            </span>
          </div>
          <table>
            <thead>
              <tr><th>Owner</th><th className="num">Unit-seconds</th><th className="num">Share</th><th className="num">Payout</th></tr>
            </thead>
            <tbody>
              {result.payouts.length === 0 && (
                <tr><td colSpan={4} className="muted">Nobody held {result.instrument} during this period.</td></tr>
              )}
              {result.payouts.map((p) => (
                <tr key={p.owner_id}>
                  <td>{p.owner_id}</td>
                  <td className="num">{p.unit_seconds}</td>
                  <td className="num">{fmtNum(p.share * 100)}%</td>
                  <td className="num">{fmtNum(p.payout)}</td>
                </tr>
              ))}
            </tbody>
            {result.payouts.length > 0 && (
              <tfoot>
                <tr><td>Total</td><td className="num">{result.total_unit_seconds}</td><td className="num">100.00%</td><td className="num">{fmtNum(result.pool)}</td></tr>
              </tfoot>
            )}
          </table>
        </div>
      )}
    </>
  );
}
