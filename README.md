# xllm

`xllm` is a Windows-first C library for LLM runtime access, session orchestration, and local memory/RAG plumbing.

Current codebase status:

- `core` / `session` mainline is broadly in place.
- `memory` is active development focus.
- local build/test/release entry is `build.bat`.
- agent infrastructure roadmap and progress are tracked in `XLLM_AGENT_INFRA_SPEC.md`.

## Requirements

- Windows
- PowerShell
- MinGW-w64 `gcc` on `PATH`

Optional for specific features:

- `sqlite-vec` for accelerated `onnx_e5` vector candidate retrieval
- ONNX Runtime + `multilingual-e5-small` assets for builtin E5 smoke coverage
- real provider credentials only when running real probe scripts

Build the local `sqlite-vec` extension artifact:

```powershell
cmd /c .\lib\sqlite-vec\build.bat
```

## Quick Start

Build the single-head distribution:

```powershell
cmd /c .\build.bat singlehead
```

Build a local release bundle with headers, entrypoints, single-head outputs, docs, latest smoke reports, and `sqlite-vec.dll`:

```powershell
cmd /c .\build.bat release-bundle
```

Run the complete local release gate:

```powershell
cmd /c .\build.bat release-gate
```

The release gate writes `release_gate_report.json` and `release_gate_report.txt` under the selected output directory.
When `-RunSmoke` is used, the gate report also records the generated smoke report paths.
When zip generation is enabled, the gate also extracts `xllm-windows.zip` and verifies the extracted bundle with its bundled artifact checker.

Add `-VerifyCompile` to compile the packaged `core` / `session` / `memory` entrypoints directly from the bundle after packaging.
Use `-FreshReportDir` or `-MemoryE5ReportDir` only if you want to override the default "pick the latest matching local report directory" behavior.
The generated bundle also includes `verify_release_bundle.ps1` / `verify_release_bundle.bat`, so consumers can rerun the same compile check after extracting the zip.
It also includes `BUNDLE_README.txt` at bundle root with verification and report pointers.
The release output root also includes `SHA256SUMS.txt` covering the zip, manifest, release metadata, verify scripts, and single-head headers.
`verify_release_checksums.ps1` / `verify_release_checksums.bat` can validate either the output-root `SHA256SUMS.txt` or the bundle-local `BUNDLE_SHA256SUMS.txt`.
The bundle also carries release metadata from `VERSION` and `RELEASE_NOTES.md` into `release_metadata.json`.
`verify_release_version.ps1` / `verify_release_version.bat` checks that `VERSION`, `xllm.h`, `xllm_version()`, and `RELEASE_NOTES.md` stay aligned.
`verify_release_metadata.ps1` / `verify_release_metadata.bat` checks that `release_metadata.json` points to real bundle, report, checksum, and verification files.
Checksum and metadata validation reject absolute paths and `..` paths that escape the release artifact root.
`verify_release_artifact.ps1` / `verify_release_artifact.bat` verifies an existing release output directory or extracted `xllm-windows` bundle without rebuilding it.

List available smoke cases:

```powershell
cmd /c .\build.bat smoke-list
```

Run a small local smoke subset:

```powershell
cmd /c .\build.bat smoke -Filter "core,session"
```

Run the current conversation-memory lifecycle subset:

```powershell
cmd /c .\build.bat smoke -Filter "memory_ingest_turn_response,memory_ingest_turn_response_stable,memory_extraction_policy,memory_conversation_filters,memory_remove_by_conversation,memory_remove_by_metadata,memory_remove_expired,memory_priority_search,memory_recency_search,memory_list_recency_sort,memory_trim_conversation,memory_trim_conversation_priority,memory_trim_conversation_budget,memory_search_skip_expired,memory_list_skip_expired"
```

Run the current search/apply subset:

```powershell
cmd /c .\build.bat smoke -Filter "memory_search_apply_turn,memory_search_apply_from_turn,memory_chat_bridge,memory_search_apply_budget,memory_search_apply_distinct,memory_search_apply_min_score"
```

Run the current worker/watcher/threaded-memory subset:

```powershell
cmd /c .\build.bat smoke -Filter "memory_ingest_workspace,memory_ingest_workspace_ignore_patterns,memory_workspace_gitignore,memory_workspace_nested_gitignore,memory_sync_file,memory_sync_file_threaded,memory_sync_files,memory_sync_file_events,memory_file_event_queue,memory_watcher_compact_pending,memory_watcher_bridge,memory_watcher_pump,memory_watcher_worker_state,memory_watcher_worker,memory_watcher_worker_run_ready,memory_watcher_worker_run_loop,memory_sync_workspace,memory_change_set,memory_workspace_incremental,memory_chat_bridge"
```

Run the current sqlite-vec + E5 accelerated subset:

```powershell
cmd /c .\build.bat smoke -Filter "sqlite_vec_probe,memory_builtin_e5"
```

Artifacts are written under `build\smoke_runs*` unless `-OutputDir` is specified.

## Repo Layout

- `xllm.h` / `xllm.c`: core runtime and adapters
- `xllm-session.h` / `xllm-session.c`: session layer
- `xllm-memory.h` / `xllm-memory.c`: memory layer
- `xllm-memory-bridge.h`: optional host-side memory/session bridge layer
- `src/`: internal implementation modules
- `examples/`: examples and smoke sources
- `tests/smoke/`: local smoke matrix and per-case build scripts
- `tests/probe/`: real-provider probe orchestrator
- `tools/release/`: release bundle, gate, checksum, metadata, and artifact verification tools
- `tools/single_head/`: single-header build entry
- `build.bat`: unified root build/test/release entry
- `XLLM_AGENT_INFRA_SPEC.md`: agent infrastructure roadmap and progress tracking
- `VERSION` / `RELEASE_NOTES.md`: local release version and release notes

## CI

GitHub Actions Windows smoke coverage lives in `.github/workflows/windows-smoke.yml`.
The workflow intentionally runs local smoke subsets only, not real-provider probes.
When triggered with `workflow_dispatch`, it runs the full local release gate and uploads the generated Windows release bundle artifact.

## Status Notes

- Latest full fresh smoke report currently checked in: `build\smoke_runs_fresh_140`
- Latest builtin E5 fallback report: `build\smoke_runs_memory_builtin_e5_novec`
- Latest sqlite-vec + builtin E5 accelerated report: `build\smoke_runs_memory_builtin_e5_vec`
- Local release bundle output path: `build\release_bundle\xllm-windows`
- Optional bundle compile verification output path: `build\release_bundle\verify`
- Release gate report: `build\release_bundle\release_gate_report.txt`
- Release checksum file: `build\release_bundle\SHA256SUMS.txt`
- Bundle-local checksum file: `build\release_bundle\xllm-windows\BUNDLE_SHA256SUMS.txt`
- Release metadata file: `build\release_bundle\release_metadata.json`
- Latest worker/watcher/threaded memory report: `build\smoke_runs_memory_worker_watcher_broad`
- Latest conversation/search/apply memory report: `build\smoke_runs_memory_conversation_search_broad`
- Latest remaining memory-tail report: `build\smoke_runs_memory_tail_cases`
- Newer memory and search/apply capabilities have additional focused subset reports under `build\smoke_runs_*`
- Memory diagnostics API is available through `xllm_memory_get_diagnostics`
- SQLite-backed memory now records namespace-level schema/profile metadata, persists record/chunk concrete profiles, exposes them through list APIs, and rejects profile mismatches for the same namespace
- `xllm_memory_list_chunks` exposes chunk content hash, byte range, and previous/next chunk ids for stable chunk metadata inspection
- Workspace/file ingest and sync now persist record content hashes and let `bSkipUnchanged` skip same-content rewrites even when file mtimes change
- Builtin sparse retrieval now persists SQLite postings and uses BM25-like exact-token scoring with phrase/title/source/path boosts, covered by `memory_builtin_sparse`
- `memory_builtin_e5` now runs the persisted E5 ingest/reload/search closure, exposes builtin E5 asset identity through diagnostics/SQLite meta, and uses vec0 acceleration automatically when `sqlite-vec.dll` is present
- Hybrid retrieval now uses scaled RRF over lexical/vector ranks and exposes per-hit lexical/vector/RRF scores, ranks, and concrete retrieval/embed/index profiles, covered by `memory_hybrid_rrf`
- Conversation memory extraction is explicit: bridge defaults to search-before-chat without post-chat ingest, `XLLM_MEMORY_EXTRACTION_POLICY_NONE` skips long-term writes, and typed `turn_response` records include filterable/removable `memory_type` / `extraction_policy` metadata, covered by `memory_extraction_policy` and `memory_remove_by_metadata`
- Design closeout and accepted adapter limitations are documented in `OLD_DESIGN_CLOSEOUT.md`
- Memory v2 roadmap is documented in `MEMORY_DESIGN.md`; the current v3 landing design is documented in `MEMORY_DESIGN_V3.md`
