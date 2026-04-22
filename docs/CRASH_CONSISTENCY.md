# Crash Consistency

This document defines the current crash-consistency boundary for SQLite-backed
memory.

## Guarantee

- A committed `xllm_memory_ingest_text` record is visible after destroy/reopen.
- A write that is interrupted before `COMMIT` must not become visible after
  reopen.
- Health checks after reopen should not report orphan chunks or record/chunk
  count drift caused by an uncommitted write.

## Mechanism

- File-backed memory opens SQLite with `SQLITE_OPEN_FULLMUTEX`.
- SQLite foreign keys are enabled on every connection.
- WAL is enabled by default for file-backed memory unless disabled by host
  options.
- Record replacement and chunk/index persistence use one
  `BEGIN IMMEDIATE TRANSACTION` with explicit `COMMIT` or `ROLLBACK`.
- If a process exits before commit, SQLite rolls back the uncommitted
  transaction during close/recovery.

## Host Boundary

- `xllm` protects its own SQLite-backed memory writes at transaction granularity.
- Host products remain responsible for storage durability policy outside
  SQLite, such as filesystem sync policy, backups, disk failure handling, and
  encryption-at-rest.
- Hosts should not modify `xllm_memory_*` tables directly. Direct SQL writes are
  only used by smoke tests to simulate interrupted or corrupted states.

## Smoke

Run:

```powershell
cmd /c .\build.bat smoke -Filter memory_crash_consistency
```

The smoke creates a committed record, simulates an interrupted transaction by
opening SQLite directly and closing without commit, then reopens memory and
verifies only the committed record remains.
