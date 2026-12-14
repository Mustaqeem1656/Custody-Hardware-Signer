# Build log

## 2026-11-22: receipts move from local llama.cpp to a hosted LLM API

- **What changed:** `ReceiptWriter` now calls any OpenAI-compatible chat
  completions API over HTTPS. Default: Groq, `llama-3.1-8b-instant`.
- **Config:** `LLM_BASE_URL`, `LLM_MODEL`, `LLM_API_KEY` in `Backend/.env`
  (template in `Backend/.env.example`). Real environment variables override
  the file. `--env-file` picks another file, `--no-llm` disables the call.
- **Data minimisation:** only instrument, side, units, price, matched units,
  time and signature status are sent. Owner, order id, status and reason stay
  in the backend.
- **Key secrecy:** `.env` is git-ignored. `/api/receipts/llm` returns only
  provider URL, model name and a configured flag.
- **Fallback:** template receipt when there is no key, the API errors, or the
  call exceeds 5 seconds (2 s connect + 3 s read).
- **Build:** CMake links OpenSSL when found (`libssl-dev`) to enable HTTPS.
  Without it the server still builds and uses the template.
- **Removed:** `scripts/setup_llm.sh`, `scripts/run_llm.sh`.

## 2026-11-22: editable device address

- **Bug:** clearing the Device field fell back to `custody-pi.local:9090`
  immediately (an empty string counted as "not set"), so the field looked
  read-only. Only a missing value now uses the default.
- **Added:** quick buttons for `custody-pi.local:9090` and `localhost:9090`.
  The address is still saved per owner in browser storage.

## 2026-11-22: GitHub README

- Rewrote `README.md`: problem (eDIS TPIN + OTP), idea, diagram, features,
  hardware, stack, setup per terminal, data structures with complexities,
  limitations, and links to every file in `docs/`.

## 2026-12-14: Dashboard regrouped into 4 tabs

- `App.jsx` now has 4 tabs (Device, Trade, Portfolio, Ledger) that stack the
  existing panel components; no component or backend code changed.
- Overrides panel lives at the bottom of Ledger, next to the audit log.
- Default tab is Trade; a stale saved tab name falls back to Trade.
