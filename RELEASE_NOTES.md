# xllm 0.1.0 Release Notes

Status: pre-release / Windows-first engineering bundle.

## Highlights

- Core runtime, request/response, streaming, tool loop, and session orchestration are available.
- Memory/RAG plumbing includes workspace/file ingest, sync, watcher/worker paths, conversation memory lifecycle, search/apply helpers, and host-side session bridge helpers.
- Memory diagnostics can report resolved scheme/profile, sqlite/vector/embedder state, and record/chunk counts.
- SQLite-backed memory stores namespace-level schema/profile metadata and rejects reopening the same namespace with a different memory profile.
- Builtin E5 memory smoke supports both persisted cosine fallback and sqlite-vec accelerated candidate retrieval.
- Local smoke matrix latest fresh baseline: `build\smoke_runs_fresh_140`.
- Release bundle generation is available through `build.bat release-bundle`.
- Release preflight orchestration is available through `build.bat release-gate` and emits `release_gate_report.json` / `.txt`.
- Release gate reports include smoke report pointers when `-RunSmoke` is enabled.
- Release artifact verification supports both complete output directories and extracted `xllm-windows` bundles.
- Release gate verifies generated zip archives by extracting them and running the bundled artifact checker.
- Checksum and metadata verification reject absolute paths and paths escaping the artifact root.

## Verification

- Full local smoke baseline: `140/140` passed in `build\smoke_runs_fresh_140`.
- sqlite-vec + builtin E5 focused baseline: `build\smoke_runs_memory_builtin_e5_vec`.
- Release bundle compile verification: `build.bat release-bundle -VerifyCompile`.
- Downstream integration verification: `build.bat downstream-smoke`.
- Release checksum verification: `tools\release\verify_release_checksums.ps1`.
- Complete release gate verification: `build.bat release-gate`.
- Existing artifact verification: `build.bat verify-artifact`.

## Changelog Categories

Future release entries should use `core`, `session`, `memory`, `provider`, `release`, and `security` categories. See `docs\RELEASE_CHECKLIST.md`.

## Known Gaps

- Repository license is not selected yet.
- Real-provider probes require external credentials and are not part of the default CI smoke workflow.
- The release bundle is Windows-first and expects MinGW-w64 `gcc` on `PATH` for compile verification.
