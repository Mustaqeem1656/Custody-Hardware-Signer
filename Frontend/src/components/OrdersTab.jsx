import { useState } from 'react';
import { agentSign, buildMessage, getJson, newNonce, nowTs, postForm, shortHash, usePoll, fmtTime, fmtNum } from '../api.js';

// Order flow:
//   1. browser builds the order fields plus a fresh nonce and timestamp
//   2. browser -> signing device /sign; the device shows the order on its own
//      screen, the owner presses A, then enters the PIN on the device
//   3. device returns a signature (never the private key, never the PIN)
//   4. browser -> backend /api/orders with the fields, nonce, ts and signature
//   5. backend verifies against the registered public key, then matches
export default function OrdersTab({ owner, instrument, setInstrument, deviceAddress, localRejects, addLocalReject }) {
  const [side, setSide] = useState('buy');
  const [units, setUnits] = useState('10');
  const [price, setPrice] = useState('100');
  const [compromised, setCompromised] = useState(false);
  const [phase, setPhase] = useState(null); // { kind, text, fills?, hash? }
  const [state, refresh] = usePoll(() => getJson('/api/orders', { owner_id: owner }), [owner]);
  const busy = phase?.kind === 'waiting' || phase?.kind === 'sending';

  const rejectLocally = (reason, fields) =>
    addLocalReject({
      id: `local-${Date.now()}`, owner_id: owner, instrument: fields.instrument, side: fields.side,
      units: fields.units, price: fields.price, filled: 0, status: 'rejected', reason,
      created_at: Math.floor(Date.now() / 1000), local: true,
    });

  // Sends `fields` to the device, then to `backendPath` with the signature.
  const signAndSubmit = async (type, fields, backendPath, intendedHash) => {
    setPhase({ kind: 'waiting', hash: intendedHash, text: `Waiting for device at ${deviceAddress}. Check the screen on the device, press A to approve or D to reject, then enter the PIN on the device.` });
    const signed = await agentSign(deviceAddress, type, fields);
    if (!signed.ok) {
      setPhase({ kind: 'error', text: `Not signed. ${signed.data.error}` });
      if (type === 'order') rejectLocally(`device: ${signed.data.error}`, fields);
      return null;
    }
    setPhase({ kind: 'sending', text: `Signed by device (message hash ${signed.data.message_hash}). Sending to backend.` });
    const r = await postForm(backendPath, { ...fields, signature: signed.data.signature });
    refresh();
    return { r, signed };
  };

  const submit = async (e) => {
    e.preventDefault();
    const typed = { owner_id: owner, instrument: instrument.trim(), side, units: units.trim(), price: price.trim(), nonce: newNonce(), ts: nowTs() };
    const built = buildMessage('order', typed);
    if (built.error) { setPhase({ kind: 'error', text: built.error }); rejectLocally(built.error, typed); return; }
    const intendedHash = await shortHash(built.message);
    // DEMO ONLY: a compromised browser silently changes what it sends to the device.
    const sent = compromised ? { ...typed, price: String(Number(typed.price) + 5) } : typed;
    const out = await signAndSubmit('order', sent, '/api/orders', intendedHash);
    if (!out) return;
    const { r } = out;
    if (r.ok) {
      const o = r.data.order;
      const filled = r.data.fills.reduce((a, f) => a + f.units, 0);
      setPhase({ kind: 'ok', fills: r.data.fills, text: `Signed and accepted. Order #${o.id} ${o.status}. Filled ${filled} of ${o.units} units in ${r.data.fills.length} trade(s).` });
    } else {
      setPhase({ kind: 'error', text: `Signed, but rejected by backend. ${r.data.error}` });
      if (!r.data.order) rejectLocally(r.data.error, sent);
    }
  };

  const cancel = async (orderId) => {
    const fields = { owner_id: owner, order_id: String(orderId), nonce: newNonce(), ts: nowTs() };
    const out = await signAndSubmit('cancel', fields, '/api/orders/cancel', await shortHash(buildMessage('cancel', fields).message));
    if (!out) return;
    setPhase(out.r.ok ? { kind: 'ok', text: `Order #${orderId} cancelled.` } : { kind: 'error', text: `Cancel rejected by backend. ${out.r.data.error}` });
  };

  const serverOrders = state.data?.orders || [];
  const history = [...localRejects.filter((o) => o.owner_id === owner), ...serverOrders].sort((a, b) => b.created_at - a.created_at);
  const phaseClass = { waiting: 'notice', sending: 'notice', ok: 'success', error: 'error' };
  const open = (o) => !o.local && (o.status === 'pending' || o.status === 'partial');

  return (
    <>
      <form className="panel form" onSubmit={submit}>
        <div className="panel-head">
          <h2>New limit order</h2>
          <span className="meta mono">signed on device {deviceAddress}</span>
        </div>
        <div className="row">
          <label>Instrument<input value={instrument} onChange={(e) => setInstrument(e.target.value)} disabled={busy} /></label>
          <label>
            Side
            <div className="segmented">
              <button type="button" className={side === 'buy' ? 'seg on' : 'seg'} onClick={() => setSide('buy')} disabled={busy}>Buy</button>
              <button type="button" className={side === 'sell' ? 'seg on' : 'seg'} onClick={() => setSide('sell')} disabled={busy}>Sell</button>
            </div>
          </label>
          <label>Units<input value={units} onChange={(e) => setUnits(e.target.value)} inputMode="numeric" disabled={busy} /></label>
          <label>Limit price<input value={price} onChange={(e) => setPrice(e.target.value)} inputMode="decimal" disabled={busy} /></label>
          <button type="submit" className="primary" disabled={busy}>{busy ? 'Waiting for device' : 'Sign and place order'}</button>
        </div>
        <label className="inline check">
          <input type="checkbox" checked={compromised} onChange={(e) => setCompromised(e.target.checked)} />
          <span>Demo: simulate a compromised browser (secretly adds 5 to the price sent to the device)</span>
        </label>
        {compromised && <p className="notice">Compromised browser simulation is ON. This page will show your price, but the device will receive a higher one. Compare the device screen with what you typed.</p>}
        {phase?.hash && busy && <p className="muted small mono">You typed an order with message hash {phase.hash}. The device screen must show the same hash and the same price.</p>}
        {phase && <p className={phaseClass[phase.kind]}>{phase.text}</p>}
        {phase?.fills?.length > 0 && (
          <table className="compact">
            <thead><tr><th>Buyer</th><th>Seller</th><th className="num">Units</th><th className="num">Price</th></tr></thead>
            <tbody>
              {phase.fills.map((f, i) => (
                <tr key={i}><td>{f.buyer}</td><td>{f.seller}</td><td className="num">{f.units}</td><td className="num">{fmtNum(f.price)}</td></tr>
              ))}
            </tbody>
          </table>
        )}
      </form>

      <div className="panel">
        <div className="panel-head">
          <h2>Order history for {owner}</h2>
          <span className="meta">{history.length} orders. Cancelling also needs the device.</span>
        </div>
        <table>
          <thead>
            <tr>
              <th>#</th><th>Time</th><th>Instrument</th><th>Side</th>
              <th className="num">Units</th><th className="num">Filled</th><th className="num">Price</th><th>Status</th><th></th>
            </tr>
          </thead>
          <tbody>
            {history.length === 0 && <tr><td colSpan={9} className="muted">No orders yet.</td></tr>}
            {history.map((o) => (
              <tr key={o.id}>
                <td className="mono">{o.local ? '-' : o.id}</td>
                <td className="mono">{fmtTime(o.created_at)}</td>
                <td>{o.instrument}</td>
                <td className={o.side === 'buy' ? 'buy' : 'sell'}>{o.side}</td>
                <td className="num">{o.units}</td>
                <td className="num">{o.filled}</td>
                <td className="num">{Number.isFinite(Number(o.price)) ? fmtNum(o.price) : o.price}</td>
                <td>
                  <span className={`status ${o.status}`}>{o.status === 'partial' ? 'pending (partial)' : o.status}</span>
                  {o.reason && <div className="reason">{o.reason}</div>}
                </td>
                <td>{open(o) && <button type="button" onClick={() => cancel(o.id)} disabled={busy}>Cancel</button>}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </>
  );
}
