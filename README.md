# xllm

`xllm` is a Windows-first C library for LLM runtime access, session orchestration, and local memory/RAG plumbing.

Current codebase status:

- `core` / `session` mainline is broadly in place.
- `memory` is active development focus.
- local smoke coverage is available through `run_smoke_matrix.ps1`.

## Requirements

- Windows
- PowerShell
- MinGW-w64 `gcc` on `PATH`

Optional for specific features:

- `sqlite-vec` for `onnx_e5` vector retrieval
- ONNX Runtime + `multilingual-e5-small` assets for builtin E5 smoke coverage
- real provider credentials only when running real probe scripts

## Quick Start

Build the single-head distribution:

```powershell
cmd /c .\build_single_head.bat
```

List available smoke cases:

```powershell
powershell -ExecutionPolicy Bypass -File .\run_smoke_matrix.ps1 -ListCases
```

Run a small local smoke subset:

```powershell
powershell -ExecutionPolicy Bypass -File .\run_smoke_matrix.ps1 -Filter "core,session"
```

Run the current conversation-memory lifecycle subset:

```powershell
powershell -ExecutionPolicy Bypass -File .\run_smoke_matrix.ps1 -Filter "memory_ingest_turn_response,memory_ingest_turn_response_stable,memory_conversation_filters,memory_remove_by_conversation,memory_remove_expired,memory_priority_search,memory_recency_search,memory_list_recency_sort,memory_trim_conversation,memory_trim_conversation_priority,memory_trim_conversation_budget,memory_search_skip_expired,memory_list_skip_expired"
```

Run the current search/apply subset:

```powershell
powershell -ExecutionPolicy Bypass -File .\run_smoke_matrix.ps1 -Filter "memory_search_apply_turn,memory_search_apply_from_turn,memory_chat_bridge,memory_search_apply_budget,memory_search_apply_distinct,memory_search_apply_min_score"
```

Run the current worker/watcher/threaded-memory subset:

```powershell
powershell -ExecutionPolicy Bypass -File .\run_smoke_matrix.ps1 -Filter "memory_ingest_workspace,memory_ingest_workspace_ignore_patterns,memory_workspace_gitignore,memory_workspace_nested_gitignore,memory_sync_file,memory_sync_file_threaded,memory_sync_files,memory_sync_file_events,memory_file_event_queue,memory_watcher_compact_pending,memory_watcher_bridge,memory_watcher_pump,memory_watcher_worker_state,memory_watcher_worker,memory_watcher_worker_run_ready,memory_watcher_worker_run_loop,memory_sync_workspace,memory_change_set,memory_workspace_incremental,memory_chat_bridge"
```

Artifacts are written under `build\smoke_runs*` unless `-OutputDir` is specified.

## Repo Layout

- `xllm.h` / `xllm.c`: core runtime and adapters
- `xllm-session.h` / `xllm-session.c`: session layer
- `xllm-memory.h` / `xllm-memory.c`: memory layer
- `xllm-memory-bridge.h`: optional host-side memory/session bridge layer
- `src/`: internal implementation modules
- `examples/`: examples and smoke sources
- `run_smoke_matrix.ps1`: local smoke orchestrator
- `run_real_provider_probe_matrix.ps1`: real-provider probe orchestrator

## CI

GitHub Actions Windows smoke coverage lives in `.github/workflows/windows-smoke.yml`.
The workflow intentionally runs local smoke subsets only, not real-provider probes.

## Status Notes

- Latest full fresh smoke report currently checked in: `build\smoke_runs_fresh_139`
- Latest worker/watcher/threaded memory report: `build\smoke_runs_memory_worker_watcher_broad`
- Latest conversation/search/apply memory report: `build\smoke_runs_memory_conversation_search_broad`
- Latest remaining memory-tail report: `build\smoke_runs_memory_tail_cases`
- Newer memory and search/apply capabilities have additional focused subset reports under `build\smoke_runs_*`
- Design closeout and accepted adapter limitations are documented in `OLD_DESIGN_CLOSEOUT.md`
- Memory roadmap is documented in `MEMORY_DESIGN.md`
