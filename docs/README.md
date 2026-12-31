# docs/: decisions and verification

| File | What |
|---|---|
| [decisions.md](decisions.md) | **The decision log**: every real design decision (D-001 … D-059), written when it was made. Each entry has the context, the options, the decision, why, and the consequences. |
| [verification.md](verification.md) | **System test results** against every requirement (FR-01…FR-12, NFR-01…NFR-03): method, setup, measured numbers, pass/fail, and the known limitations. |

## How to read the decision log

Entries are in the order we decided them, grouped by stage (1 bring-up, 2 servos, 3 vision,
4 tracking, 5 search, 6 integration). A later entry can replace an earlier one, and it says so,
for example "D-030 reverted". Some useful starting points:

- Architecture: D-006 (3 threads, newest frame only), D-012/D-013 (syslog, Control never logs),
  D-046 (thread hand-off slots), D-048 (main, signals).
- Control: D-007/D-008 (P-control on new offsets only, 50 Hz interpolation), D-049 (windup fix),
  D-050 (latency compensation).
- Product: D-017 (BR2_EXTERNAL, configuration-only changes), D-055…D-059 (package, start script,
  restart loop, console warnings).

## Verification method (V-model)

- **Unit tests** (PC, GoogleTest): the detailed design (mapping, controller, state machine, target
  selection, …). Run with `ctest`, see [app/README.md](../app/README.md).
- **Integration tests**: at the end of every stage, on the real hardware.
- **System tests**: the whole device against the requirements, in two rounds: round 1 on the
  development build, round 2 on the final image. Timing requirements are judged on the **p99**
  (soft real-time on Linux); the max is reported too.
