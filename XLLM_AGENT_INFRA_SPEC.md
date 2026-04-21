# xllm Agent Infrastructure 规格与进度跟踪

本文件用于跟踪 `xllm` 作为通用 agent 开发基础设施库的后续开发进度。

后续开发时，请以本 spec 为主线推进：每完成设计、实现、测试或文档工作，都同步更新对应勾选状态。

状态说明：

- `[ ]` 未开始
- `[~]` 进行中
- `[x]` 已完成

优先级说明：

- `P0` 直接影响 AI IDE / claw 集成和生产可用性。
- `P1` 影响长期可维护性、质量和扩展能力。
- `P2` 增强体验或后续演进能力。

## 0. 核心定位与边界

目标：把 `xllm` 明确定位为 AI IDE / claw 的 LLM 基础设施库，并与 `xwork` 形成清晰分工。

`xllm` 负责大模型直接相关能力：

- provider/runtime/request/response/tool/error 抽象。
- stream、tool call、multimodal、structured output 等模型协议能力。
- session 短期上下文管理。
- memory 长期记忆、知识入库、检索增强、上下文注入。
- LLM 相关诊断、发布和兼容性验证。

`xwork` 负责 agent 强相关运行时能力：

- 任务规划、调度、状态机和工作流。
- 工具宿主、文件/进程/终端/浏览器/IDE 操作。
- 权限、沙箱、执行环境和人机协作流程。
- 上层 agent 产品逻辑。

任务：

- [x] P0 确认 `xllm` 是 LLM 基础设施库，不是完整 agent 框架。
- [x] P0 确认 `xwork` 承担 agent 执行环境和工具宿主职责。
- [x] P0 确认 `session` 不硬依赖 `memory`。
- [x] P0 确认 `memory-bridge` 是 opt-in 便利层。
- [ ] P0 编写 AI IDE / claw 集成架构说明，明确 `xllm + xwork` 的调用关系。
- [ ] P0 编写最小 agent loop 参考流程：`xwork task -> xllm session -> memory search/apply -> provider -> tool call -> xwork tool executor -> response commit`。
- [ ] P1 为每个模块补充“负责/不负责”边界表，避免后续功能漂移。

验收标准：

- AI IDE / claw 接入方能只看本 spec 和示例理解边界。
- 新功能归属能明确判断放在 `xllm` 还是 `xwork`。

## 1. Core Provider Runtime

目标：提供稳定的模型调用基础能力，对不同 provider 暴露统一请求、响应、stream、错误和能力模型。

当前基线：

- 已有 OpenAI-compatible、Azure/OpenAI、Anthropic、Ollama、GLM、MiniMax、Kimi、Gemini/Vertex、Qwen、Doubao 等适配覆盖。
- 已有 chat、stream、tool call、tool result、JSON/schema、multimodal/file、proxy、错误归一、trace、cancel 等基础能力。
- 已有较多 local smoke 和 real provider probe case。

任务：

- [x] P0 runtime/profile/adapter 注册主线可用。
- [x] P0 request/response/output item 统一模型可用。
- [x] P0 stream event 累积和标准事件模型可用。
- [x] P0 tool call / tool result 抽象可用。
- [x] P0 provider 错误到 `xllm_error` 归一可用。
- [x] P0 proxy HTTP CONNECT / SOCKS5 smoke 覆盖。
- [x] P0 OpenAI-compatible local smoke 覆盖。
- [x] P0 Anthropic local smoke 覆盖。
- [x] P0 Ollama local smoke 覆盖。
- [x] P1 GLM / MiniMax / Kimi / Gemini / Vertex / Qwen / Doubao probe 覆盖。
- [ ] P0 梳理 provider capability matrix 文档，明确每个 provider 支持/不支持的能力。
- [ ] P0 将 accepted adapter limitations 固化成机器可读或表格化文档。
- [ ] P1 为真实 provider probe 输出生成稳定汇总报告，便于发布前对比。
- [ ] P1 补齐 provider 级超时、重试、限流建议文档。
- [ ] P2 评估 provider adapter 插件化边界，避免 core 继续膨胀。

验收标准：

- 新 provider 接入能复用统一 request/response/tool/error 语义。
- AI IDE / claw 不需要直接理解各 provider 的协议差异。
- 发布前能通过 matrix 明确发现 provider 行为回归。

## 2. Session 短期上下文

目标：提供多轮对话的短期上下文管理能力，不直接承担长期记忆和 RAG。

当前基线：

- 已有 turn/session 封装、系统提示、工具执行器、历史管理、compact/summary、session state 导入导出。
- `session` 与 `memory` 保持分层，长期记忆通过 bridge/apply opt-in 接入。

任务：

- [x] P0 `xllm_turn` 构建文本/图片/文件/tool/schema 输入可用。
- [x] P0 `xllm_session_chat` / `xllm_session_chat_ex` 主线可用。
- [x] P0 session history 管理可用。
- [x] P0 session compact / summary smoke 覆盖。
- [x] P0 session state export/import 可用。
- [x] P0 session 不默认写长期 memory。
- [ ] P0 定义 AI IDE 场景的默认 session policy：历史窗口、summary 触发、tool result 保留策略。
- [ ] P0 补充 session + memory apply 的推荐调用示例。
- [ ] P1 增加复杂工具链多轮回归：tool call -> tool result -> continuation -> compact。
- [ ] P1 增加 summary 质量和 token budget 的基准样例。
- [ ] P2 评估 session state 的版本化和前后兼容策略。

验收标准：

- `session` 可支撑 IDE 聊天、多轮任务和工具结果回填。
- 长期记忆写入必须由宿主显式选择，不出现隐式污染。

## 3. Memory v3 总体生产化

目标：把当前 memory v3 从“功能已跑通”收敛成可维护、可诊断、可评测、可长期演进的生产模块。

当前基线：

- Memory v3 Phase A-G 已基本落地。
- SQLite 持久化、schema/profile metadata、chunk metadata、builtin sparse、E5、hybrid RRF、conversation extraction policy、metadata 删除均已有 smoke 覆盖。
- Release gate 已通过。

任务：

- [x] P0 `MEMORY_DESIGN_V3.md` 已建立。
- [x] P0 `xllm_memory_get_diagnostics` 已实现并有 smoke。
- [x] P0 SQLite namespace schema/profile metadata 已实现。
- [x] P0 record/chunk concrete profile 落库和 list 暴露已实现。
- [x] P0 chunk content hash、byte range、prev/next adjacency 已实现。
- [x] P0 file/workspace ingest `bSkipUnchanged` 同内容跳过已实现。
- [x] P0 builtin sparse SQLite postings + BM25-like scoring 已实现。
- [x] P0 E5 embed profile 和 asset identity diagnostics 已实现。
- [x] P0 hybrid RRF 和 hit 级 retrieval diagnostics 已实现。
- [x] P0 bridge/extraction policy 生产默认已固化。
- [x] P0 `xllm_memory_remove_by_metadata` 已实现。
- [ ] P0 建立 memory public API 稳定性审查清单，标记哪些 API 可以冻结、哪些仍可调整。
- [ ] P0 补齐 memory error code / error message consistency 审查。
- [ ] P0 增加 memory long-run smoke：重复 ingest/search/delete/trim/reopen。
- [ ] P1 把 memory 大型单体实现拆分为更硬的内部边界。
- [ ] P1 建立 memory benchmark：ingest latency、search latency、DB size、reload time。
- [ ] P1 建立 memory retrieval eval：代码库、文档库、conversation memory 三类固定数据集。
- [ ] P2 评估 memory profile 版本升级策略和 migration rollback 策略。

验收标准：

- AI IDE / claw 能把 memory 作为默认本地 RAG 和长期记忆层集成。
- profile/schema 不匹配不会静默混用。
- memory 问题能通过 diagnostics 和 smoke report 快速定位。

## 4. Memory 内部模块拆分

目标：在不破坏 public API 的前提下，把 memory 内部从单体实现拆成可维护的机制层。

目标内部层：

- `chunk`: 文本切分、chunk metadata、stable chunk id。
- `embed`: embedding runtime/profile/cache。
- `lindex`: lexical postings、BM25、phrase/metadata boost。
- `vindex`: vector index、sqlite-vec、flat fallback、future HNSW。
- `store`: SQLite schema、migration、record/chunk/vector metadata。
- `pipeline`: ingest/search/apply 的业务编排。

任务：

- [~] P1 抽出 chunk 内部模块，当前已有 `src/xllm_chunk` 基础。
- [~] P1 抽出 embed 内部模块，当前已有 `src/xllm_embed` 基础。
- [ ] P0 定义 memory internal module boundary 文档。
- [ ] P0 梳理 `xllm_memory.c` 中 store 相关函数并迁移到 store 内部文件。
- [ ] P0 梳理 sparse postings / BM25 相关函数并迁移到 lindex 内部文件。
- [ ] P0 梳理 vector candidate / cosine / sqlite-vec 相关函数并迁移到 vindex 内部文件。
- [ ] P1 梳理 ingest/search/apply 编排函数，保留在 pipeline 层。
- [ ] P1 为拆分后的每层增加 focused smoke 或 compile-only 覆盖。
- [ ] P1 保持 `xllm-memory.c` 根入口和 singlehead 生成兼容。

验收标准：

- 拆分不改变 public API。
- `build.bat singlehead`、memory smoke subset、release gate 均通过。
- 单个检索机制可以独立维护，不需要频繁修改整个 `xllm_memory.c`。

## 5. Retrieval 质量与评测

目标：让 memory search 不只是“能搜到”，而是可量化、可回归、可调优。

任务：

- [x] P0 builtin sparse baseline 可用。
- [x] P0 E5 semantic retrieval 可用。
- [x] P0 hybrid RRF 可用。
- [x] P0 metadata/source/title/path boost 已接入 sparse scoring。
- [ ] P0 建立固定 eval 数据集：代码库检索、文档检索、conversation memory。
- [ ] P0 定义 eval 指标：top-k recall、MRR、precision@k、latency、context token cost。
- [ ] P0 增加 `run_memory_eval.ps1` 或等价评测脚本。
- [ ] P1 输出 eval report JSON/TXT，支持前后版本对比。
- [ ] P1 增加 query rewrite / expansion 是否应属于 `xllm` 的设计判断。
- [ ] P1 评估 hybrid weighted fusion 是否进入 v3 后续阶段。
- [ ] P2 评估 future HNSW / external vector DB adapter，但不作为默认依赖。

验收标准：

- 每次调 retrieval 参数都能看到指标变化。
- AI IDE / claw 的代码检索和长期记忆检索有稳定回归样例。

## 6. Conversation Memory 策略

目标：从 raw turn 记忆走向类型化、可控、可删除的长期记忆策略。

当前基线：

- `XLLM_MEMORY_EXTRACTION_POLICY_NONE` 可跳过长期写入。
- `XLLM_MEMORY_EXTRACTION_POLICY_TURN_RESPONSE` 可写入 typed `turn_response`。
- 写入 metadata 包含 `memory_type=conversation.turn_response.v1` 和 `extraction_policy=turn_response`。
- 可按 metadata search/list/chunk/remove。

任务：

- [x] P0 extraction policy enum 已引入。
- [x] P0 bridge 默认 search-before-chat 且不默认 post-chat ingest。
- [x] P0 typed `turn_response` metadata 已落地。
- [x] P0 `remove_by_metadata` 支持清理 typed memory。
- [ ] P0 设计 `summary` extraction policy。
- [ ] P0 实现 `summary` extraction policy 和 smoke。
- [ ] P0 设计 `task` memory 类型：open/done/canceled、owner、deadline、source turn。
- [ ] P1 实现 `task` extraction policy 和 lifecycle smoke。
- [ ] P1 设计 `fact` / `preference` 类型边界和冲突更新策略。
- [ ] P1 实现 `fact` / `preference` 的最小抽取或宿主显式写入路径。
- [ ] P1 增加 memory compaction：多条旧 conversation memory 合并为 summary。
- [ ] P2 增加 user-approved memory write flow 设计，供产品层选择是否确认写入。

验收标准：

- 默认不保存完整对话原文。
- 长期记忆类型可过滤、可枚举、可删除、可回滚。
- AI IDE / claw 能区分“用户偏好、项目事实、待办任务、工具状态、摘要”。

## 7. Workspace / File Memory

目标：支撑 AI IDE 的本地代码库和文档库索引，提供可增量更新的知识记忆。

当前基线：

- 支持 file/directory/workspace ingest。
- 支持 gitignore / ignore patterns / nested gitignore。
- 支持 sync file/files/workspace。
- 支持 file event queue、watcher bridge/pump/worker。
- 支持 content hash 跳过同内容重建。

任务：

- [x] P0 workspace ingest 可用。
- [x] P0 workspace ignore patterns / gitignore / nested gitignore 覆盖。
- [x] P0 sync file/files/workspace 可用。
- [x] P0 file event queue 和 watcher worker 可用。
- [x] P0 content hash skip unchanged 已实现。
- [ ] P0 增加大 workspace 长跑测试：新增、修改、删除、重命名、touch-only。
- [ ] P0 增加 watcher crash/restart/reopen DB 验证。
- [ ] P1 设计默认敏感文件排除规则：`.env`、key、token、secret、binary、large file。
- [ ] P1 增加 workspace index status API 或 diagnostics 扩展。
- [ ] P1 增加 batch ingest progress callback 设计。
- [ ] P2 评估语言感知 chunker：C/C++/Markdown/JSON 等结构化切分。

验收标准：

- AI IDE 可以对项目目录建立本地索引并持续增量更新。
- 文件变更不会造成无意义 churn。
- 敏感文件不会默认进入长期知识库。

## 8. Context Apply 与预算控制

目标：把检索结果安全、可控地注入 request/turn，并避免上下文爆炸。

当前基线：

- 支持 `xllm_memory_apply_search_to_request` / `turn`。
- 支持 `search_and_apply` 和 `from_turn` variants。
- 已有 budget、distinct、min_score smoke。

任务：

- [x] P0 search result apply 到 request/turn 可用。
- [x] P0 budget / distinct / min_score 覆盖。
- [x] P0 metadata/source/conversation filters 与 apply 组合可用。
- [ ] P0 定义 AI IDE 默认 context block 格式和引用格式。
- [ ] P0 增加 source citation / chunk id / byte range 的上下文注入模板。
- [ ] P1 增加 context packer eval：不同预算下召回损失和重复率。
- [ ] P1 设计多源上下文优先级：session summary、active file、retrieved memory、tool result。
- [ ] P2 支持宿主自定义 context block renderer。

验收标准：

- 模型能看到足够上下文，同时不会把低相关内容塞满窗口。
- 注入内容可追踪来源，便于 IDE 展示引用。

## 9. Diagnostics / Observability

目标：让生产问题可定位，包括 provider、session、memory、retrieval、release artifact。

任务：

- [x] P0 `xllm_memory_get_diagnostics` 可用。
- [x] P0 memory diagnostics 覆盖 scheme/profile/sqlite/vector/embedder 状态。
- [x] P0 release metadata/checksum/artifact verification 可用。
- [x] P0 trace callback / debug mode 基础可用。
- [ ] P0 增加 core/session diagnostics 设计。
- [ ] P0 增加 provider request id / response id / upstream status 统一暴露策略。
- [ ] P1 增加 retrieval debug dump：query terms、candidate ranks、fusion details。
- [ ] P1 增加 memory DB health check：schema、profile、orphan chunks、postings consistency。
- [ ] P1 增加 structured log event taxonomy，供 xwork/IDE 收集。
- [ ] P2 增加 telemetry-free guarantee 文档：默认不外发诊断。

验收标准：

- 用户报告“搜不到/答错/上下文不对/调用失败”时，可以通过 diagnostics 定位到 provider、session、retrieval 或 storage。

## 10. Production Hardening

目标：从本地 smoke 走向可长期运行的库。

任务：

- [x] P0 Windows release gate 可用。
- [x] P0 singlehead 生成可用。
- [x] P0 release bundle / checksum / metadata / zip extract verify 可用。
- [x] P0 GitHub Actions Windows smoke workflow 已建立。
- [x] P0 根目录构建/测试入口已收敛为 `build.bat`。
- [x] P0 smoke matrix 和 per-case build scripts 已收纳到 `tests/smoke/`。
- [x] P0 release/verify scripts 已收纳到 `tools/release/`。
- [x] P0 singlehead build script 已收纳到 `tools/single_head/`。
- [ ] P0 建立 full smoke 固定基线，并记录最新通过目录。
- [ ] P0 增加 long-run memory stress：循环写入、删除、trim、reload。
- [ ] P0 增加 SQLite WAL / busy timeout / transaction 策略审查。
- [ ] P1 增加 sanitizer 或静态分析入口。
- [ ] P1 增加资源泄漏审查：response/search/list/diagnostics/reset/free。
- [ ] P1 增加多线程场景测试：并发 search + ingest / watcher worker。
- [ ] P1 增加 crash consistency 设计：中断写入后 reopen。
- [ ] P2 增加 Linux/macOS 构建策略评估，当前仍以 Windows-first 为准。

验收标准：

- 长时间运行不会出现明显泄漏、DB 损坏或状态漂移。
- 发布包可以被下游项目直接验证和集成。

## 11. Security / Privacy

目标：满足 AI IDE / claw 对本地代码、密钥和用户对话的基本安全要求。

任务：

- [ ] P0 定义默认不入库路径和文件类型：`.env`、凭据、token、密钥、证书、二进制、大文件。
- [ ] P0 增加 ingest-time secret scanner 最小实现或 hook。
- [ ] P0 增加 metadata 标记：sensitivity、source_trust、user_scope。
- [ ] P1 设计 memory delete/export API 的用户数据治理边界。
- [ ] P1 评估 SQLite at-rest encryption 是否由 xllm 负责或交给宿主。
- [ ] P1 增加 prompt injection 风险说明：retrieved context 是不可信输入。
- [ ] P2 增加 per-project/per-user namespace 推荐实践。

验收标准：

- 默认配置不会轻易把敏感文件写入 memory。
- 宿主可以按用户/项目清理和导出长期记忆。

## 12. xwork / AI IDE / claw 集成样例

目标：提供足够清晰的集成样例，让上层 agent 产品可以直接复用。

任务：

- [ ] P0 新增 `examples/agent_loop`：最小 `xllm + xwork-like tool executor` 示例。
- [ ] P0 新增 `examples/ai_ide_memory`：workspace ingest + query + context apply 示例。
- [ ] P0 新增 `examples/conversation_memory`：search-before-chat + explicit ingest-after-chat 示例。
- [ ] P1 新增 `examples/task_memory`：长期任务状态写入、查询、完成、删除示例。
- [ ] P1 新增 xwork integration note：哪些 hook 由 xwork 实现，哪些由 xllm 提供。
- [ ] P1 增加 smoke 覆盖这些示例的可编译性和最小运行路径。

验收标准：

- 上层项目可以复制示例完成基础 agent 集成。
- 示例不会鼓励默认保存全部对话或敏感文件。

## 13. Documentation

目标：把当前“实现驱动”的知识整理成下游可消费文档。

任务：

- [x] P0 README 已包含 release gate、smoke subset、memory status notes。
- [x] P0 `MEMORY_DESIGN_V3.md` 已记录 memory v3 设计和阶段。
- [x] P0 `OLD_DESIGN_CLOSEOUT.md` 已记录旧设计收口。
- [x] P0 README 增加 `xllm as agent infrastructure` 概览和本 spec 链接。
- [ ] P0 增加 quickstart：core chat、session chat、memory RAG、conversation memory。
- [ ] P1 增加 API ownership 文档：core/session/memory/bridge。
- [ ] P1 增加 provider limitations 文档。
- [ ] P1 增加 memory troubleshooting 文档。
- [ ] P2 增加 release checklist 文档。

验收标准：

- 新接入者不需要阅读源码即可跑通最小调用、session、多轮 memory 和 workspace RAG。

## 14. Release / Versioning

目标：让 `xllm` 能作为基础库被 AI IDE / claw 固定版本依赖。

任务：

- [x] P0 `VERSION` / `RELEASE_NOTES.md` / header version 一致性验证可用。
- [x] P0 release bundle 生成可用。
- [x] P0 bundle-local verification 可用。
- [x] P0 checksum 和 metadata verification 可用。
- [ ] P0 定义 API freeze policy：哪些阶段允许破坏性变更。
- [ ] P0 定义 semantic versioning 规则。
- [ ] P1 增加 changelog 分类：core/session/memory/provider/release/security。
- [ ] P1 增加 downstream integration smoke：从 bundle 解压后编译最小 app。
- [ ] P2 增加 release artifact 签名策略评估。

验收标准：

- 下游可以锁定版本、验证包完整性、明确升级风险。

## 15. 当前推荐推进顺序

短期按以下顺序推进：

- [x] P0 更新 README，加入本 spec 链接和 agent infrastructure 定位。
- [ ] P0 写 AI IDE / claw 集成架构说明。
- [ ] P0 建立 memory API 稳定性审查清单。
- [ ] P0 设计并实现 conversation `summary` extraction policy。
- [ ] P0 增加 workspace 敏感文件默认排除策略。
- [ ] P0 建立 retrieval eval 数据集和脚本骨架。
- [ ] P1 开始 memory store/lindex/vindex 内部拆分。
- [ ] P1 新增最小 agent loop 示例。

## 16. 更新记录

- [x] 2026-04-21 创建本 spec，作为后续 `xllm` agent infrastructure 开发进度主跟踪文件。
