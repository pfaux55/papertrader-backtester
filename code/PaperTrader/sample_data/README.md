# Sample OHLC Data (CSV)

This folder contains **local CSV OHLC data** you can load into the backtester.

## Format
CSV columns (header row supported):
- `timestamp` (ISO 8601 recommended, e.g. `2024-01-01T00:00:00Z`, or epoch seconds/ms)
- `open`
- `high`
- `low`
- `close`
- `volume`

## Included file
- `BTCUSDT_1m_sample_20000.csv` — 20,000 rows of 1‑minute bars (synthetic but realistic-looking).

## How to use in the app
In PaperTrader:
1. Switch to **Backtest** mode.
2. Set **Data Source** to **CSV (OHLC)**.
3. Click **Browse** and select a CSV file from this folder.
4. Click **Run Backtest**.

Tip: after selecting a CSV file, PaperTrader will auto-set the Backtest **From/To** dates to match the file’s date range (you can still adjust them to filter).
