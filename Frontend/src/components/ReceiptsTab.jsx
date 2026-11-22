import { useState } from 'react';
import { getJson, postForm, usePoll, fmtTime, fmtNum } from '../api.js';

// Plain-English receipts written by a hosted LLM (OpenAI-compatible API). The backend
// sends it only facts it has already computed; the text is display-only and
// can never trigger an action. If the API is down or slow, a template is used.
export default function ReceiptsTab({ owner }) {
  const [state, refresh] = usePoll(() => getJson('/api/receipts', { owner_id: owner }), [owner], 4000);
  const [llm] = usePoll(() => getJson('/api/receipts/llm'), [], 10000);
  const [busy, setBusy] = useState(null);
  const [error, setError] = useState(null);
  const orders = state.data?.orders || [];

  const generate = async (id) => {
    setBusy(id);
    setError(null);
    const r = await postForm('/api/receipts/generate', { order_id: String(id) });
    if (!r.ok) setError(r.data.error);
    setBusy(null);
    refresh();
  };

  return (
    <>
      <div className="panel">
        <div className="panel-head">
          <h2>Receipts for {owner}</h2>
          <span className="meta">
            Receipt LLM:{' '}
            {llm.ok ? (llm.data.configured ? <span className="buy">{llm.data.model}</span> : <span className="sell">no API key, template receipts will be used</span>) : 'checking'}
          </span>
        </div>
        <p className="muted small">
          The model only receives facts the backend has already verified (instrument, side, units, price, matched units, time, signature status).
          If the API is down or takes more than 5 seconds, a template receipt is used.
          Its output is shown as text and nothing it writes can place, change or cancel an order.
        </p>
        {error && <p className="error">{error}</p>}
      </div>
      {orders.length === 0 && <div className="panel"><p className="muted">No orders for {owner} yet.</p></div>}
      {orders.map((o) => (
        <div className="panel" key={o.id}>
          <div className="panel-head">
            <h2>Order #{o.id}: {o.side} {o.units} {o.instrument} @ {fmtNum(o.price)}</h2>
            <span className="meta mono">{fmtTime(o.created_at)} <span className={`status ${o.status}`}>{o.status}</span></span>
          </div>
          {o.receipt ? (
            <>
              <p className="receipt">{o.receipt.text}</p>
              <p className="muted small">
                Written by {o.receipt.source === 'llm' ? `hosted LLM${o.receipt.model ? ` (${o.receipt.model})` : ''}` : 'template'}
                {o.receipt.note ? `: ${o.receipt.note}` : ''}.{' '}
                <button type="button" onClick={() => generate(o.id)} disabled={busy !== null}>{busy === o.id ? 'Writing' : 'Write again'}</button>
              </p>
            </>
          ) : (
            <button type="button" onClick={() => generate(o.id)} disabled={busy !== null}>{busy === o.id ? 'Writing receipt' : 'Write receipt'}</button>
          )}
        </div>
      ))}
    </>
  );
}
