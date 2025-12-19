# PaperTrader Unit Tests (GoogleTest + GoogleMock)

## What’s covered
- `core/portfoliomanager.*`: validation + fill/PNL accounting
- `core/ordermanager.*`: order placement behavior while **mocking** `PortfolioManager::validateOrder(...)`
- `core/executionsimulator.*`: limit/stop triggering on candle data (core-only, no GUI)
- `core/storagemanager.*`: persistence round-trips using a temporary directory (no real AppData writes)

## Open in Qt Creator
1. Open `code/PaperTrader/tests/tests.pro` in Qt Creator.
2. Configure a kit (Desktop Qt 6.x MinGW 64-bit).
3. Build the `papertrader_tests` target.
4. Use the **Tests** pane to discover/run GoogleTest tests (Qt Creator uses `--gtest_list_tests`).

Tip: you can also open both the app and tests by opening `code/PaperTrader/PaperTrader.pro` and `code/PaperTrader/tests/tests.pro` in the same Qt Creator session.

## Run from CLI
From a Qt Creator build directory for `tests.pro`:
- Run all tests: `papertrader_tests`
- Run a subset: `papertrader_tests --gtest_filter=OrderManagerPlaceOrder.*`
- Show discovered tests: `papertrader_tests --gtest_list_tests`

## Notes / Constraints
- Tests are deterministic: no sleeping, no network calls, and filesystem writes only in `StorageManager` persistence tests (via `QTemporaryDir`).
- Only core sources required by the tests are compiled into the test executable.

## Edge cases covered (examples)
- Input validation: invalid symbols/qty/price, expected error codes and signals.
- Portfolio validation: partial acceptance when funds/margin are insufficient; side-flip closes exposure first.
- Event-driven execution: stop orders trigger on `high/low` crosses; missing `high/low` falls back to `close`.
- Persistence: missing files return empty, and corrupted JSON is handled safely.

## Sample test output
From a Qt 6 build directory:

```
$ ./papertrader_tests
[==========] Running 35 tests from 13 test suites.
[  PASSED  ] 35 tests.
```

