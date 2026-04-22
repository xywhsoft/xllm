# Resource Ownership

This document fixes the public cleanup contract used by downstream hosts and
long-running agents.

## Rules

- Every `*_init` function is safe to call on a stack object before first use.
- Every `*_reset` function releases owned nested allocations and leaves the
  object reusable as an initialized empty value.
- Public reset functions are intended to be idempotent on initialized or already
  reset stack objects.
- `*_destroy` and `*_free` functions that take opaque heap objects release the
  object itself. Do not use the pointer again after calling them.
- `xllm_response_free` releases the response object itself because responses are
  returned as heap pointers from provider calls.
- `xllm_tool_exec_result_free` releases nested fields only; the result object is
  usually stack-owned by a tool executor.

## Must Reset Or Free

- Core: `xllm_request_reset`, `xllm_response_free`,
  `xllm_tool_exec_result_free`, `xllm_error_reset` / `xllm_error_free`,
  `xllm_runtime_destroy`, `xllm_cancel_token_destroy`.
- Session: `xllm_turn_reset`, `xllm_session_destroy`,
  `xllm_session_state_free`, `xllm_destroy`.
- Memory: `xllm_memory_destroy`, `xllm_memory_search_result_reset`,
  `xllm_memory_retrieval_debug_dump_reset`,
  `xllm_memory_record_list_result_reset`,
  `xllm_memory_chunk_list_result_reset`,
  `xllm_memory_ingest_directory_result_reset`,
  `xllm_memory_sync_workspace_result_reset`,
  `xllm_memory_change_set_reset`, `xllm_memory_embedder_reset`,
  `xllm_memory_builtin_embedder_probe_reset`.
- Memory workers/watchers: `xllm_memory_file_event_queue_destroy`,
  `xllm_memory_watcher_bridge_destroy`,
  `xllm_memory_watcher_pump_destroy`,
  `xllm_memory_watcher_worker_destroy`.

## Smoke Coverage

`resource_cleanup` exercises representative cleanup paths:

- stack-owned request, turn, error, tool result, change set, directory/sync
  results;
- memory search/list/debug result reset and repeated reset;
- diagnostics, health, workspace status re-init after use;
- synthetic context apply into both request and turn followed by reset.

Run:

```powershell
cmd /c .\build.bat smoke -Filter resource_cleanup
```

For stronger leak checks, run the same smoke under the host's preferred external
tooling such as Dr. Memory, Application Verifier, ASan builds, or CI-provided
heap instrumentation. The default Windows smoke validates cleanup contracts and
crash-free repeated reset behavior, not byte-accurate leak accounting.
