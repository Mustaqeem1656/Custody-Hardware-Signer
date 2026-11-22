import { getJson, usePoll } from '../api.js';

export default function Sidebar({ tabs, active, onSelect }) {
  const [health] = usePoll(() => getJson('/api/ledger/root'), [], 3000);
  const up = health.ok;
  return (
    <nav className="sidebar">
      <div className="brand">
        <div className="brand-name">custody</div>
        <div className="brand-sub">signature-gated ledger</div>
      </div>
      <ul>
        {Object.entries(tabs).map(([key, t]) => (
          <li key={key}>
            <button className={key === active ? 'nav active' : 'nav'} onClick={() => onSelect(key)}>
              {t.label}
            </button>
          </li>
        ))}
      </ul>
      <div className="backend-status">
        <span className={up ? 'dot ok' : 'dot down'} />
        {health.loading ? 'Checking backend' : up ? 'Backend :8080 reachable' : 'Backend :8080 unreachable'}
      </div>
    </nav>
  );
}
