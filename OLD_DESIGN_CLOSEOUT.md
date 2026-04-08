# xllm 旧设计收尾清单

本文档用于在切换到基于 [MEMORY_DESIGN.md](./MEMORY_DESIGN.md) 的下一轮整体设计前，
快速确认当前这轮“旧设计”开发的完成状态、已接受限制，以及后续仅保留的验证工作。

## 1. 当前状态

当前 `xllm` 旧设计主线已经具备以下能力：

- 三层入口可用：`xllm_runtime`、高层 `xllm`、`xllm_session`
- 单头文件分发可生成：[singlehead/xllm.h](./singlehead/xllm.h)
- 三个 adapter 主线已打通：
  - `openai_compat`
  - `anthropic_native`
  - `ollama_native`
- 统一输入/输出/流式事件可用
- 自动工具循环、session 压缩/摘要、trace/log、代理、真实 probe 工具链均已有实现

## 2. 本地回归入口

旧设计这一轮的本地回归，统一以这两个入口为准：

- 本地 smoke matrix：
  - [run_smoke_matrix.ps1](./run_smoke_matrix.ps1)
  - [run_smoke_matrix.bat](./run_smoke_matrix.bat)
- 真实联调 matrix：
  - [run_real_provider_probe_matrix.ps1](./run_real_provider_probe_matrix.ps1)
  - [run_real_provider_probe_matrix.bat](./run_real_provider_probe_matrix.bat)

当前本地 smoke matrix 已全量通过，报告默认输出到：

- [smoke_matrix_report.json](./build/smoke_runs/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs/smoke_matrix_report.txt)

本轮最新一次 fresh 全量 `139` case 报告输出到：

- [smoke_matrix_report.json](./build/smoke_runs_fresh_139/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_fresh_139/smoke_matrix_report.txt)

`run_smoke_matrix.ps1` / `run_smoke_matrix.bat` 现在也支持这些可选参数，方便长矩阵分段或恢复执行：

- `-OutputDir`
- `-Filter`
- `-StartAt`
- `-ListCases`

示例：

```powershell
.\run_smoke_matrix.ps1 -OutputDir .\build\smoke_runs_tail -StartAt probe_qwen_tool_alias_envs
```

当前 matrix 已覆盖并通过这些 probe alias-env 入口：

- `OPENAI_*`
- `ANTHROPIC_*`
- `GLM_*`
- `MINIMAX_*`
- `KIMI_*`
- `QWEN_*`
- `DOUBAO_*`
- `GEMINI_*`
- `VERTEX_GEMINI_*`

当前 matrix 也已经覆盖并通过这些 probe 多模态 alias-env 入口：
- `OPENAI_*`
- `ANTHROPIC_*`
- `GLM_*`
- `MINIMAX_*`
- `KIMI_*`
- `QWEN_*`
- `DOUBAO_*`
- `GEMINI_*`
- `VERTEX_GEMINI_*`

当前 matrix 也已经纳入并通过这些平台直驱示例构建链：

- `examples/glm/build.bat`
- `examples/minimax/build.bat`
- `examples/kimi/build.bat`
- `examples/qwen/build.bat`
- `examples/doubao/build.bat`
- `examples/gemini/build.bat`

当前 `memory` 还额外提供了宿主侧 bridge helper，便于在不让 `session` 反向依赖 `memory` 的前提下，把检索结果直接附着到高层请求对象：

- [xllm-memory.h](./xllm-memory.h)
 - `xllm_memory_apply_search_to_request`
 - `xllm_memory_apply_search_to_turn`
 - `xllm_memory_search_and_apply_to_request`
 - `xllm_memory_search_and_apply_to_turn`
 - `xllm_memory_search_and_apply_from_turn_to_request`
 - `xllm_memory_search_and_apply_from_turn_to_turn`
 - `xllm_memory_turn_search_apply_options` 支持从 `turn_request` 自动提取检索 query，默认使用最新 user 文本，也可切到 all-user / visible-text 模式
 - `xllm_memory_context_options` 支持总字符预算，可让检索注入的 context block 按整体内容大小裁切
 - `xllm_memory_context_options` 支持按 `record_id` 去重，可避免同一记录的多个 chunk 命中重复注入
 - `xllm_memory_context_options` 支持 `min_score` 二次筛选，可在已有 search result 上按分数阈值裁切注入内容
- [xllm-memory-bridge.h](./xllm-memory-bridge.h)
 - `xllm_memory_bridge_send_ex`
 - `xllm_memory_bridge_session_chat_ex`
 - `xllm_memory_chat_bridge_options` 支持一条调用里串起 pre-search context 注入、同步 chat，以及可选 post-chat `ingest_turn_response`
 - bridge helper 内部会 clone `turn` 再增强，避免污染宿主传入的原始 `turn_request`
- 对话记忆宿主侧 ingest helper：
- `xllm_memory_ingest_turn_response`
- 支持 `conversation_id` / `turn_id` / `stable identity`，用于幂等更新同一回合对话记忆
- 支持 `priority` / `expires_at_unix` metadata
- 支持 `xllm_memory_remove_expired` 清理已过期 conversation memory
- `xllm_memory_search_options` / `xllm_memory_list_options` 支持 `conversation_id` / `turn_id` 专用过滤
- 支持 `xllm_memory_remove_by_conversation`，可按 `conversation_id` 或 `conversation_id + turn_id` 清理 conversation memory
- `xllm_memory_search_options` 新增 `priority` 权重，可让 conversation memory 的 `priority` 参与检索排序
- `turn_response` ingest 会自动写入 `created_at_unix` / `updated_at_unix` metadata，并支持 recency-aware search
- `xllm_memory_list_options` 新增 `updated_at desc` 排序，可按最近更新时间枚举 conversation memory
- 支持 `xllm_memory_trim_conversation`，可按 `conversation_id` 保留最近 N 条 conversation memory，并可选叠加总字符数 / 总 chunk 数预算，以及优先保留高优先级记录
- `xllm_memory_search_options` 新增 `skip expired` 过滤，可在不做物理清理时直接屏蔽过期记忆
- `xllm_memory_list_options` 新增 `skip expired` 过滤，可让 record/chunk 枚举结果与检索面保持一致

对应本地回归用例：

- `memory_search_apply_turn`
- `memory_search_apply_from_turn`
- `memory_chat_bridge`
- `memory_search_apply_budget`
- `memory_search_apply_distinct`
- `memory_search_apply_min_score`
- `memory_sync_file_threaded`
- `memory_ingest_turn_response`
- `memory_ingest_turn_response_stable`
- `memory_conversation_filters`
- `memory_remove_by_conversation`
- `memory_remove_expired`
- `memory_priority_search`
- `memory_recency_search`
- `memory_list_recency_sort`
- `memory_trim_conversation`
- `memory_trim_conversation_priority`
- `memory_trim_conversation_budget`
- `memory_search_skip_expired`
- `memory_list_skip_expired`

本轮还额外补了两组更宽的 `memory` 基线回归，用于覆盖 threaded file-sync / watcher worker / async bridge 以及 conversation/search/apply 全链路：

- `memory_ingest_workspace`
- `memory_ingest_workspace_ignore_patterns`
- `memory_workspace_gitignore`
- `memory_workspace_nested_gitignore`
- `memory_sync_file`
- `memory_sync_file_threaded`
- `memory_sync_files`
- `memory_sync_file_events`
- `memory_file_event_queue`
- `memory_watcher_compact_pending`
- `memory_watcher_bridge`
- `memory_watcher_pump`
- `memory_watcher_worker_state`
- `memory_watcher_worker`
- `memory_watcher_worker_run_ready`
- `memory_watcher_worker_run_loop`
- `memory_sync_workspace`
- `memory_change_set`
- `memory_workspace_incremental`
- `memory_chat_bridge`
- `memory_list_filters`
- `memory_exact_source_uri`
- `memory_remove_by_source_uri`
- `memory_remove_by_conversation`
- `memory_metadata_filters`
- `memory_builtin_e5`
- `memory_search_apply_turn`
- `memory_search_apply_from_turn`
- `memory_search_apply_budget`
- `memory_search_apply_distinct`
- `memory_search_apply_min_score`
- `memory_ingest_turn_response`
- `memory_ingest_turn_response_stable`
- `memory_conversation_filters`
- `memory_remove_expired`
- `memory_priority_search`
- `memory_recency_search`
- `memory_list_recency_sort`
- `memory_trim_conversation`
- `memory_trim_conversation_priority`
- `memory_trim_conversation_budget`
- `memory_search_skip_expired`
- `memory_list_skip_expired`
- `memory_scheme_mode`
- `memory_scheme_mode_custom`
- `memory_examples_build`
- `memory_ingest_directory`
- `memory_workspace_defaults`

本轮新增 `turn/response -> memory ingest` 和 chunking 修正后，已额外完成一轮 `memory_*` 子集回归，报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_memory_regression_turn_response_retry/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_memory_regression_turn_response_retry/smoke_matrix_report.txt)

本轮最新一次 `turn_response` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_stable/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_stable/smoke_matrix_report.txt)

本轮最新一次 `turn_response + expiry` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_expiry/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_expiry/smoke_matrix_report.txt)

本轮最新一次 `turn_response + priority + expiry + search/list skip expired` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_priority_expiry_list/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_priority_expiry_list/smoke_matrix_report.txt)

本轮最新一次 `turn_response + conversation lifecycle + recency` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_recency_lifecycle/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_recency_lifecycle/smoke_matrix_report.txt)

本轮最新一次 `turn_response + conversation lifecycle + recency + list sort` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_recency_listsort_lifecycle/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_recency_listsort_lifecycle/smoke_matrix_report.txt)

本轮最新一次 `turn_response + conversation lifecycle + recency + list sort + trim` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_recency_trim_lifecycle/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_recency_trim_lifecycle/smoke_matrix_report.txt)

本轮最新一次 `turn_response + conversation lifecycle + priority + recency + list sort + trim` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_priority_recency_trim_lifecycle/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_priority_recency_trim_lifecycle/smoke_matrix_report.txt)

本轮最新一次 `turn_response + conversation lifecycle + priority + recency + list sort + trim + budget` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_turn_response_priority_recency_trim_budget_lifecycle/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_turn_response_priority_recency_trim_budget_lifecycle/smoke_matrix_report.txt)

本轮最新一次 `memory worker/watcher/threaded` 宽回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_memory_worker_watcher_broad/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_memory_worker_watcher_broad/smoke_matrix_report.txt)

本轮最新一次 `memory conversation/search/apply` 宽回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_memory_conversation_search_broad/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_memory_conversation_search_broad/smoke_matrix_report.txt)

本轮最新一次 `memory tail cases` 回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_memory_tail_cases/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_memory_tail_cases/smoke_matrix_report.txt)

本轮最新一次 `search/apply + turn-derived bridge` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_search_apply_turn_bridge/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_search_apply_turn_bridge/smoke_matrix_report.txt)

本轮最新一次 `memory bridge pipeline` 专项回归报告位于：

- [smoke_matrix_report.json](./build/smoke_runs_memory_bridge_pipeline/smoke_matrix_report.json)
- [smoke_matrix_report.txt](./build/smoke_runs_memory_bridge_pipeline/smoke_matrix_report.txt)

## 3. 已完成的旧设计范围

### 3.1 OpenAI-compatible

- 文本 / 流式 / 首个输出前自动重试
- 结构化输出基础
- refusal / content filter / incomplete 状态归一
- 多模态输入：
  - text
  - image url / inline bytes / `file_id`
  - file url / inline bytes / `file_id`
- 多模态输出：
  - text
  - image
  - file
- tool loop / tool result artifacts
- session 连续性
- HTTP 代理 / SOCKS5 代理

### 3.2 Anthropic-native

- 文本 / 流式 / retry / refusal / incomplete
- thinking / reasoning
- thinking 在 session 中的连续性保持
- 多模态输入：
  - image url / inline bytes / `file_id`
  - document url / inline bytes / `file_id`（当前主力为 PDF）
- 多模态输出：
  - text
  - image
  - document/file
- tool loop / provider tool 基础 / tool result artifacts
- 流式输出附件

### 3.3 Ollama-native

- 文本 / 流式 / retry / incomplete
- thinking 基础
- 多模态输入：
  - inline image
  - image url
- 多模态输出：
  - text
  - image
- tool loop 基础
- session 中的多模态/输出附件连续性

### 3.4 公共层

- `*_ex` 错误出口
- `effective_params`
- `session` 自动压缩与摘要
- `artifact_sink`
- 本地 smoke 与真实 probe 工具链

## 4. 本轮接受的限制

以下项目不再作为旧设计阶段的继续开发目标，直接作为“已知限制”保留到下一轮设计：

- Anthropic 结构化输出当前仍为 `best-effort`
  - [xllm_adapter.c](./src/xllm_adapter/xllm_adapter.c#L8065)
- Anthropic 文档输入当前主力只支持 PDF
  - [xllm_adapter.c](./src/xllm_adapter/xllm_adapter.c#L7232)
  - [xllm_adapter.c](./src/xllm_adapter/xllm_adapter.c#L7270)
- Ollama 图片 `provider_file_id` 不支持，这是当前 REST chat API 限制
  - [xllm_adapter.c](./src/xllm_adapter/xllm_adapter.c#L10276)
- Ollama 仅支持 `tool_choice=auto/none`
  - [xllm_adapter.c](./src/xllm_adapter/xllm_adapter.c#L10616)
- Ollama 结构化输出当前仍为 `best-effort`
  - [xllm_adapter.c](./src/xllm_adapter/xllm_adapter.c#L10719)
- 更广义模态（如音频、视频）不纳入本轮收尾

## 5. 尚未完成但保留到收尾后的工作

这些工作不是旧设计代码实现的阻塞项，但仍然建议在切换新设计前后继续保留：

- 使用真实 `API key` 做一轮平台联调
  - OpenAI-compatible：当前可先做
  - Anthropic：待 key 可用
  - Ollama：待真实部署环境可用
- 对新增 smoke / probe / build 脚本做一次仓库纳管整理
- 在下一轮设计中重新评估：
  - memory/session 职责边界
  - provider feature 的保留方式
  - 旧设计中为兼容性加入的临时实现

## 6. Azure OpenAI 真实联调结论

基于 `openai_compat` adapter，已使用真实 Azure OpenAI 环境完成一轮基础联调，测试入口位于：

- [azure_openai_stateless.c](./examples/openai/azure_openai/azure_openai_stateless.c)
- [azure_openai_session.c](./examples/openai/azure_openai/azure_openai_session.c)
- [azure_openai_stream.c](./examples/openai/azure_openai/azure_openai_stream.c)
- [azure_openai_json_schema.c](./examples/openai/azure_openai/azure_openai_json_schema.c)
- [azure_openai_tool_loop.c](./examples/openai/azure_openai/azure_openai_tool_loop.c)
- [azure_openai_multimodal.c](./examples/openai/azure_openai/azure_openai_multimodal.c)

当前已确认可用的能力：

- 文本非流式
- `session` 多轮上下文
- 流式输出
- 严格 JSON Schema 输出
- 高层自动工具循环
- 多模态图片输入：
  - `image_url`
  - 小尺寸 inline image bytes

当前已确认的 Azure 侧已知行为：

- 在 `https://eastus2.api.cognitive.microsoft.com/` 这条 endpoint 上，较大的 inline image base64 请求体可能被 upstream 直接关闭连接，日志表现为：
  - `transport_status=-4`
  - `http_status=0`
  - `error_code=network`
- 该现象不能据此推断为 Azure OpenAI 的公开通用限制，因为：
  - 同一 deployment 的 `image_url` 路径可用
  - 小尺寸 inline image bytes 可用
- 因此本轮将其记录为“当前 Azure endpoint/网关/legacy chat-completions 路径下的真实联调行为”，而不是 `xllm` 自身 bug 的定论

本轮收尾建议：

- Azure OpenAI 的真实多模态联调优先使用 `image_url`
- 如需走 inline image bytes，优先使用小尺寸图片
- 更大图片、更多输入物料或资源专属 endpoint 的进一步验证，保留到下一轮设计/联调阶段

## 7. GLM / Kimi 多模态真实联调补充

基于原生 adapter，已对 GLM / Kimi 做了一轮真实多模态补充联调，测试入口位于：

- [glm_multimodal.c](./examples/glm/glm_multimodal.c)
- [kimi_multimodal.c](./examples/kimi/kimi_multimodal.c)

已确认可用的真实能力：

- `image_url` 输入：
  - GLM native 可用
  - Kimi native 可用
- 本地小图 `inline image bytes`：
  - Azure OpenAI 已验证可用
  - 本轮 GLM / Kimi 未再单独复测小图，但链路与原生输入构造保持一致

已观察到的真实行为：

- 对本地图片 `C:\1.png`（约 67 KB，编码后请求体约 89 KB）：
  - GLM native 失败
  - Kimi native 失败
- 两者的失败表现一致：
  - `transport_status=-4`
  - `http_status=0`
  - `error_code=network`
- 相同图片改用公开 `image_url` 后，两家都能成功完成识图

当前更合理的工程结论是：

- `xllm` 的本地图像读取与 base64 data URL 构造并非整体失效；因为更小图片和 `image_url` 路径都已成功
- 当前更像是特定 provider / 网关 / 路由对较大 inline image body 存在尺寸敏感行为
- 因此本轮将其记录为“真实联调行为差异”，而不是直接归因到 `xllm` 输入编码 bug

本轮收尾建议：

- GLM / Kimi 真实多模态联调优先使用 `image_url`
- 若必须测试 `inline image bytes`，优先先用小尺寸图片
- 后续若要继续深挖大图行为，建议在下一轮设计/联调阶段结合 provider 官方端点差异继续验证

## 8. 建议的切换点

满足以下条件后，可以视为旧设计阶段完成，开始进入下一轮整体设计与开发：

- 本地 smoke matrix 通过
- OpenAI 真实联调至少完成一轮基础验证
- 当前已接受限制已明确记录
- 新一轮设计以 [MEMORY_DESIGN.md](./MEMORY_DESIGN.md) 为主线重新展开

## 9. Unsupported Capability Baselines

当前本地 `probe` matrix 已固定以下“明确不支持”的能力边界，并持续自动回归：

- `probe_anthropic_json_schema_unsupported`
  - `anthropic_native` 在未开启 best-effort 时，请求 `json_schema` 应返回 `unsupported_capability`
- `probe_ollama_tool_choice_required_unsupported`
  - `ollama_native` 请求 `tool_choice=required` 应返回 `unsupported_capability`
- `probe_ollama_file_alias_envs_unsupported`
  - `ollama_native` 的文件输入应返回 `unsupported_input_type`
- `probe_ollama_image_file_id_alias_envs_unsupported`
  - `ollama_native` 的图片 `file_id` 输入应返回 `unsupported_input_type`

说明：

- `ollama_native + json_schema` 当前不会在本地前置失败，而是会继续发请求；因此这条没有被记录成 unsupported 基线，避免把错误假设固化进回归。

## 10. Additional ASCII Notes

- `probe_qwen_named_tool_with_thinking_unsupported`
  - `qwen_native` with `reasoning/thinking` enabled and `tool_choice=named`
  - Expected local result: `unsupported_capability`
  - Expected message: `qwen native thinking mode does not support forcing a specific tool`
- `probe_gemini_tool_result_image_unsupported`
  - `gemini_native` tool result with image/file content should fail locally
  - Expected local result: `unsupported_input_type`
  - Expected message: `gemini tool result currently supports only text/json parts`
- `probe_vertex_gemini_tool_result_image_unsupported`
  - `vertex_gemini_native` tool result with image/file content should fail locally
  - Expected local result: `unsupported_input_type`
  - Expected message: `gemini tool result currently supports only text/json parts`
