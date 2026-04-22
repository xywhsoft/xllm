# xllm API Ownership

This document defines ownership boundaries for public APIs so agent infrastructure features do not drift across core, session, memory, and bridge layers.

## Core

Owned by `xllm.h` / `xllm.c`.

Responsibilities:

- runtime, adapter, profile registration.
- request, response, output item, content part, tool call/result wire model.
- provider invocation and streaming.
- provider error normalization.
- provider capability checks.
- trace callback dispatch for provider request/response/stream events.

Not owned:

- session history.
- long-term memory.
- workspace indexing.
- task state machines.
- tool execution business logic.

Stable integration entrypoints:

- `xllm_runtime_create`
- `xllm_runtime_register_profile`
- `xllm_create`
- `xllm_chat`
- `xllm_chat_stream`
- `xllm_response_free`
- `xllm_runtime_set_trace_callback`

## Session

Owned by `xllm-session.h` / `xllm-session.c`.

Responsibilities:

- short-term conversation history.
- session compact/summary.
- session state export/import.
- auto tool-loop protocol orchestration.
- trace callback dispatch for compact and tool-loop events.

Not owned:

- long-term memory persistence.
- RAG indexing.
- tool execution implementation.
- project/user policy.

Stable integration entrypoints:

- `xllm_session_create`
- `xllm_session_chat`
- `xllm_session_chat_ex`
- `xllm_session_export_state`
- `xllm_session_import_state`
- `xllm_session_compact`

## Memory

Owned by `xllm-memory.h` and `src\xllm_memory\*`.

Responsibilities:

- local memory storage.
- workspace/file ingest and sync.
- search/list/remove.
- context apply to request/turn.
- typed long-memory records such as conversation summaries and task memory.
- memory diagnostics.

Not owned:

- provider calls.
- session history ownership.
- xwork task queue.
- IDE UI.
- remote vector database operations by default.

Stable integration entrypoints:

- `xllm_memory_create`
- `xllm_memory_ingest_text`
- `xllm_memory_sync_workspace`
- `xllm_memory_search`
- `xllm_memory_search_and_apply_to_turn`
- `xllm_memory_ingest_turn_response`
- `xllm_memory_ingest_task`
- `xllm_memory_get_diagnostics`

## Memory Bridge

Owned by `xllm-memory-bridge.h` / `src\xllm_memory\xllm_memory_bridge.c`.

Responsibilities:

- opt-in convenience glue for search-before-chat.
- optional explicit ingest-after-chat when enabled by host policy.
- async wrappers for host integration.

Not owned:

- default long-term writes.
- task scheduling.
- tool execution.
- product approval flows.

Default policy:

- `bSearchBeforeChat=true`
- `bIngestAfterChat=false`

## xwork / Host Boundary

xwork or the product host owns:

- agent task lifecycle.
- tool registry and execution.
- permissions and sandboxing.
- task checkpoints and recovery.
- UI state and user approval.
- product-level logging and telemetry policy.

xllm should expose enough typed inputs, outputs, and diagnostics for the host to coordinate these systems, but should not own their policy.

## Change Rules

- Add new public APIs only when the capability is reusable outside one host product.
- Prefer extending options structs over adding parallel entrypoints.
- Keep memory bridge optional.
- Do not make session depend on memory.
- Do not make core depend on xwork.
- Keep dynamic provider plugin discovery/loading outside core; see `docs\PROVIDER_ADAPTER_BOUNDARY.md`.
- New API ownership must be recorded in this document or the relevant design document.
