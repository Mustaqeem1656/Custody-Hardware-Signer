import { getJson, usePoll, fmtNum } from '../api.js';

export default function OrderBookTab({ instrument, setInstrument }) {
  const inst = instrument.trim();
  const [state] = usePoll(() => (inst ? getJson('/api/orderbook', { instrument: inst }) : null), [inst], 1500);
  const bids = state.data?.bids || [];
  const asks = state.data?.asks || [];
  const spread = bids.length && asks.length ? asks[0].price - bids[0].price : null;

  return (
    <>
      <div className="panel form">
        <div className="row">
          <label>Instrument<input value={instrument} onChange={(e) => setInstrument(e.target.value)} /></label>
          <div className="stat"><span>Best bid</span><b className="mono">{bids.length ? fmtNum(bids[0].price) : '-'}</b></div>
          <div className="stat"><span>Best ask</span><b className="mono">{asks.length ? fmtNum(asks[0].price) : '-'}</b></div>
          <div className="stat"><span>Spread</span><b className="mono">{spread === null ? '-' : fmtNum(spread)}</b></div>
        </div>
        {!state.ok && !state.loading && <p className="error">{state.data?.error}</p>}
      </div>
      <div className="split">
        <BookSide title="Bids: buy orders, highest price first" levels={bids} cls="buy" />
        <BookSide title="Asks: sell orders, lowest price first" levels={asks} cls="sell" />
      </div>
    </>
  );
}

function BookSide({ title, levels, cls }) {
  return (
    <div className="panel">
      <div className="panel-head"><h2>{title}</h2></div>
      <table>
        <thead><tr><th className="num">Price</th><th className="num">Units</th><th className="num">Orders</th></tr></thead>
        <tbody>
          {levels.length === 0 && <tr><td colSpan={3} className="muted">No resting orders.</td></tr>}
          {levels.map((l) => (
            <tr key={l.price}>
              <td className={`num ${cls}`}>{fmtNum(l.price)}</td>
              <td className="num">{l.units}</td>
              <td className="num">{l.orders}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}
