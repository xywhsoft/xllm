# xllm Smoke Baseline

This document records the fixed smoke baseline used by local development and release readiness checks.

## Fixed Full Baseline

Latest full local smoke pass:

- Directory: `build\smoke_runs_fresh_140`
- Report: `build\smoke_runs_fresh_140\smoke_matrix_report.txt`
- Generated: `2026-04-09T12:30:27`
- Case count: `140`
- Failed count: `0`
- Duration: `5146987 ms`

Refresh command:

```powershell
cmd /c .\build.bat smoke -OutputDir build\smoke_runs_full_current
```

Use this only when you intentionally want the complete local matrix. It is long-running.

## Current Delta Baseline

The smoke matrix has grown after `smoke_runs_fresh_140`. Until the next complete full run is refreshed, these focused reports are part of the current working baseline:

- `build\smoke_runs_task_type_recheck`
- `build\smoke_runs_workspace_long_run`
- `build\smoke_runs_watcher_reopen`
- `build\smoke_runs_extraction_policy_recheck`
- `build\smoke_runs_builtin_sparse_recheck`
- `build\smoke_runs_workspace_incremental_recheck`
- `build\smoke_runs_sync_workspace_recheck`
- `build\smoke_runs_watcher_run_loop_recheck`
- `build\smoke_runs_memory_sqlite_policy2`
- `build\smoke_runs_agent_loop_example`
- `build\smoke_runs_ai_ide_memory_example`
- `build\smoke_runs_conversation_memory_example2`

## Broad Memory Baselines

Existing broader memory baselines:

- Worker/watcher/threaded memory: `build\smoke_runs_memory_worker_watcher_broad`
- Conversation/search/apply memory: `build\smoke_runs_memory_conversation_search_broad`
- sqlite-vec + builtin E5 accelerated: `build\smoke_runs_memory_builtin_e5_vec`
- builtin E5 fallback: `build\smoke_runs_memory_builtin_e5_novec`

## Latest Release Gate

Latest local release-gate pass after the memory internal boundary split:

- Directory: `build\release_gate_downstream_nonoverlap`
- Report: `build\release_gate_downstream_nonoverlap\release_gate_report.txt`
- Version: `0.1.0`
- Status: `passed`
- Smoke: skipped
- Downstream: `build\downstream_for_release_gate_nonoverlap\downstream_integration_report.txt`
- Flags: `-SkipSQLiteVec -RunDownstream`
- Duration: `70996 ms`

## Latest Downstream Integration

Latest local downstream integration smoke after the memory internal boundary split:

- Directory: `build\downstream_smoke_memory_boundary`
- Report: `build\downstream_smoke_memory_boundary\downstream_integration_report.txt`
- Status: `passed`
- Release zip: `build\downstream_smoke_memory_boundary\release\xllm-windows.zip`
- Extracted bundle: `build\downstream_smoke_memory_boundary\extracted\xllm-windows`

## Latest Release Gate Option Tests

Latest local release-gate option test pass:

- Directory: `build\release_gate_option_tests`
- Report: `build\release_gate_option_tests\release_gate_option_tests_report.txt`
- Status: `passed`
- Case count: `4`

## Required Pre-Release Checks

Before release:

```powershell
cmd /c .\build.bat static-analysis
cmd /c .\build.bat singlehead
cmd /c .\build.bat release-gate -RunDownstream
```

If release risk is high or matrix changed materially:

```powershell
cmd /c .\build.bat smoke -OutputDir build\smoke_runs_full_current
```

After a successful refresh, update this document and `README.md` status notes with the new full baseline directory.

## Baseline Rules

- A fixed baseline must include report directory, generated timestamp, case count, failed count, and command.
- New smoke cases must be added to `tests\smoke\run_smoke_matrix.ps1`.
- New critical smoke cases should be validated immediately with a focused `-Filter` run.
- Full baseline may lag focused delta runs, but deltas must be recorded here until the full baseline is refreshed.
- Failed full runs must not replace the latest passing baseline.
