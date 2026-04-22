# xllm Quickstart

This quickstart covers the four paths needed by AI IDE / claw integrations: core chat, session chat, memory RAG, and conversation memory.

## Build

```powershell
cmd /c .\build.bat singlehead
```

Run focused local smoke cases:

```powershell
cmd /c .\build.bat smoke -Filter "core,session,memory_search_apply_turn,conversation_memory_example,ai_ide_memory_example"
```

## 1. Core Chat

Use core chat when the host wants a direct provider call without session history.

```c
xllm_runtime *runtime = NULL;
xllm *llm = NULL;
xllm_request req;
xllm_response *res = NULL;
xllm_error err;

xllm_error_init(&err);
xllm_request_init(&req);
xllm_runtime_create(&runtime_options, &runtime);
xllm_create(runtime, "profile-id", &llm);

xllm_request_add_user_text(&req, "Explain this diagnostic.");
xllm_chat(llm, &req, NULL, &res, &err);

printf("%s\n", xllm_response_get_text(res));

xllm_response_free(res);
xllm_request_reset(&req);
xllm_destroy(llm);
xllm_runtime_destroy(runtime);
xllm_error_free(&err);
```

Recommended examples and smokes:

- `examples\chat_ex_low_level.c`
- `build.bat smoke -Filter chat_ex_low_level`

## 2. Session Chat

Use session chat for AI IDE task conversations where short-term history and compaction matter.

```c
xllm_session *session = NULL;
xllm_turn turn;
xllm_response *res = NULL;

xllm_turn_init(&turn);
xllm_session_create(runtime, &session_options, &session);

xllm_turn_add_user_text(&turn, "Refactor this function.");
xllm_session_chat(session, &turn, NULL, &res, &err);

xllm_response_free(res);
xllm_turn_reset(&turn);
xllm_session_destroy(session);
```

Recommended policies:

- Keep current task history in session.
- Use summary/compact for long interactions.
- Store session state with the host task checkpoint if the task must resume later.
- Do not use session as long-term memory.

Relevant smokes:

- `session_history`
- `session_summary`
- `session_compact`
- `session_state_options`

## 3. Memory RAG

Use memory RAG for project/workspace knowledge retrieval.

```c
xllm_memory *memory = NULL;
xllm_memory_ingest_workspace_options ingest;
xllm_memory_search_options search;
xllm_memory_context_options ctx;
xllm_turn turn;
xllm_error err;

xllm_memory_create(runtime, &memory_options, &memory);

xllm_memory_ingest_workspace_options_init(&ingest);
ingest.eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
ingest.sPath = "D:\\repo\\project";
ingest.sRecordIdPrefix = "workspace";
ingest.sSourceUriPrefix = "workspace://";
xllm_memory_sync_workspace(memory, &ingest, NULL, &err);

xllm_turn_init(&turn);
xllm_turn_add_user_text(&turn, "Where is the auth policy implemented?");

xllm_memory_search_options_init(&search);
search.eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
search.sQuery = "auth policy implementation";
search.uMaxHits = 5;

xllm_memory_context_options_init(&ctx);
ctx.uMaxHits = 3;
ctx.uMaxTotalChars = 12000;
xllm_memory_search_and_apply_to_turn(memory, &search, &turn, &ctx, &err);
```

Hosts that need an IDE-visible workspace index summary can query the current memory store without running another sync:

```c
xllm_memory_workspace_status_options status_options;
xllm_memory_workspace_status status;

xllm_memory_workspace_status_options_init(&status_options);
status_options.eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
status_options.sRootPath = "D:\\repo\\project";
status_options.sSourceUriPrefix = "workspace://";

xllm_memory_get_workspace_status(memory, &status_options, &status, &err);
```

For large workspace indexing, set `pfnProgress` / `pProgressCtx` on `xllm_memory_ingest_workspace_options` or `xllm_memory_ingest_directory_options`. The callback receives visited/ingested/skipped/failed events and cumulative counters; return non-zero to abort the scan.

Recommended examples and smokes:

- `examples\ai_ide_memory`
- `memory_ingest_progress`
- `memory_workspace_status`
- `memory_workspace_long_run`
- `memory_search_apply_budget`
- `memory_search_apply_distinct`

## 4. Conversation Memory

Conversation memory is explicit. Bridge defaults to search-before-chat and does not write long-term memory automatically.

```c
xllm_memory_ingest_turn_response_options ingest;

xllm_memory_ingest_turn_response_options_init(&ingest);
ingest.pTurn = &turn;
ingest.pResponse = response;
ingest.sConversationId = "conv-001";
ingest.sTurnId = "turn-010";
ingest.bUseStableIdentity = true;
ingest.eExtractionPolicy = XLLM_MEMORY_EXTRACTION_POLICY_TURN_RESPONSE;

xllm_memory_ingest_turn_response(memory, &ingest, &err);
```

Use `XLLM_MEMORY_EXTRACTION_POLICY_SUMMARY` for explicit summaries and `xllm_memory_ingest_task` for typed task memory.

Recommended examples and smokes:

- `examples\conversation_memory`
- `examples\task_memory`
- `memory_ingest_turn_response`
- `memory_ingest_summary`
- `memory_task_type`
- `task_memory_example`
- `memory_remove_by_metadata`

## Diagnostics

Enable trace callback for local diagnostics:

```c
xllm_runtime_set_trace_callback(runtime, on_trace, user_ctx);
```

For production host logs, persist:

- provider/profile/model id.
- request id, response id, HTTP status, retry attempt.
- session compact/tool-loop trace events.
- memory namespace/profile/schema and top hit source/chunk.
- xwork task id and tool execution ids.

See `docs\DIAGNOSTICS_DESIGN.md` and `docs\PROVIDER_OBSERVABILITY.md`.

## Release Gate

Before consuming a new local build:

```powershell
cmd /c .\build.bat release-gate -RunDownstream
```

Before consuming a packed bundle:

```powershell
cmd /c .\build\release_bundle\xllm-windows\verify_release_bundle.bat -VerifyCompile
```
