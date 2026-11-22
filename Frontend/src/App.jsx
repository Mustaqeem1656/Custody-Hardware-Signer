import { useState } from 'react';
import Sidebar from './components/Sidebar.jsx';
import HoldingsTab from './components/HoldingsTab.jsx';
import OrdersTab from './components/OrdersTab.jsx';
import OrderBookTab from './components/OrderBookTab.jsx';
import LedgerTab from './components/LedgerTab.jsx';
import CouponsTab from './components/CouponsTab.jsx';
import DevicesTab from './components/DevicesTab.jsx';
import OverridesTab from './components/OverridesTab.jsx';
import AuditTab from './components/AuditTab.jsx';
import ReceiptsTab from './components/ReceiptsTab.jsx';
import DeviceBar from './components/DeviceBar.jsx';
import { DEFAULT_DEVICE } from './api.js';

function load(key, fallback) {
  try { return localStorage.getItem(key) || fallback; } catch { return fallback; }
}
function save(key, value) {
  try { localStorage.setItem(key, value); } catch { /* storage unavailable */ }
}

const TABS = {
  holdings: { label: 'Holdings', Component: HoldingsTab },
  orders: { label: 'Orders', Component: OrdersTab },
  book: { label: 'Order book', Component: OrderBookTab, global: true },
  ledger: { label: 'Ledger', Component: LedgerTab },
  coupons: { label: 'Coupons', Component: CouponsTab, global: true },
  devices: { label: 'Devices', Component: DevicesTab },
  overrides: { label: 'Overrides', Component: OverridesTab, global: true },
  audit: { label: 'Audit', Component: AuditTab, global: true },
  receipts: { label: 'Receipts', Component: ReceiptsTab },
};

export default function App() {
  const [tab, setTab] = useState(() => load('custody.tab', 'holdings'));
  const [owner, setOwner] = useState(() => load('custody.owner', 'alice'));
  const [instrument, setInstrument] = useState(() => load('custody.instrument', 'BOND-A'));
  // Device address is remembered per owner, e.g. alice -> custody-pi.local:9090,
  // bob -> localhost:9091 for a simulated second device.
  const [devices, setDevices] = useState(() => {
    try { return JSON.parse(load('custody.devices', '{}')); } catch { return {}; }
  });
  // Orders rejected before reaching the engine (by the device or input checks)
  // are kept in the browser so the history table can show them.
  const [localRejects, setLocalRejects] = useState([]);

  const choose = (t) => { setTab(t); save('custody.tab', t); };
  const changeOwner = (v) => { setOwner(v); save('custody.owner', v); };
  const changeInstrument = (v) => { setInstrument(v); save('custody.instrument', v); };

  const { label, Component, global } = TABS[tab] || TABS.holdings;
  const ownerId = owner.trim();
  // `??` not `||`: an empty string is a valid in-progress edit, not "unset".
  const deviceAddress = devices[ownerId] ?? DEFAULT_DEVICE;
  const changeDevice = (v) => {
    const next = { ...devices, [ownerId]: v };
    setDevices(next);
    save('custody.devices', JSON.stringify(next));
  };

  return (
    <div className="shell">
      <Sidebar tabs={TABS} active={tab} onSelect={choose} />
      <main className="main">
        <header className="topbar">
          <h1>{label}</h1>
          <div className="topbar-right">
            <DeviceBar owner={ownerId} address={deviceAddress} setAddress={changeDevice} />
            <label className="viewing-as">
              <span>Viewing as</span>
              <input value={owner} onChange={(e) => changeOwner(e.target.value)} spellCheck={false} placeholder="owner_id" />
            </label>
          </div>
        </header>
        <section className="content">
          {ownerId === '' && !global ? (
            <p className="muted">Enter an owner_id in "Viewing as" to load data.</p>
          ) : (
            <Component
              owner={ownerId}
              instrument={instrument}
              deviceAddress={deviceAddress}
              setInstrument={changeInstrument}
              localRejects={localRejects}
              addLocalReject={(o) => setLocalRejects((xs) => [o, ...xs])}
            />
          )}
        </section>
      </main>
    </div>
  );
}
