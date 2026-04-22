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
- [x] P0 编写 AI IDE / claw 集成架构说明，明确 `xllm + xwork` 的调用关系。
- [x] P0 编写最小 agent loop 参考流程：`xwork task -> xllm session -> memory search/apply -> provider -> tool call -> xwork tool executor -> response commit`。
- [x] P1 为每个模块补充“负责/不负责”边界表，避免后续功能漂移。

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
- [x] P0 梳理 provider capability matrix 文档，明确每个 provider 支持/不支持的能力。
- [x] P0 将 accepted adapter limitations 固化成机器可读或表格化文档。
- [x] P1 为真实 provider probe 输出生成稳定汇总报告，便于发布前对比。
- [x] P1 补齐 provider 级超时、重试、限流建议文档。
- [x] P2 评估 provider adapter 插件化边界，避免 core 继续膨胀。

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
- [x] P0 定义 AI IDE 场景的默认 session policy：历史窗口、summary 触发、tool result 保留策略。
- [x] P0 补充 session + memory apply 的推荐调用示例。
- [x] P1 增加复杂工具链多轮回归：tool call -> tool result -> continuation -> compact。
- [x] P1 增加 summary 质量和 token budget 的基准样例。
- [x] P2 评估 session state 的版本化和前后兼容策略。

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
- [x] P0 建立 memory public API 稳定性审查清单，标记哪些 API 可以冻结、哪些仍可调整。
- [x] P0 补齐 memory error code / error message consistency 审查。
- [x] P0 增加 memory long-run smoke：重复 ingest/search/delete/trim/reopen。
- [x] P1 把 memory 大型单体实现拆分为更硬的内部边界。
- [x] P1 建立 memory benchmark：ingest latency、search latency、DB size、reload time。
- [x] P1 建立 memory retrieval eval：代码库、文档库、conversation memory 三类固定数据集。
- [x] P2 评估 memory profile 版本升级策略和 migration rollback 策略。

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

- [x] P1 抽出 chunk 内部模块：`src/xllm_chunk` 已承载 reusable generic text chunking mechanics。
- [x] P1 抽出 embed 内部模块：`src/xllm_embed` 已承载 embedder 调用/reset/cosine helper 与 builtin hash/E5 mechanics。
- [x] P0 定义 memory internal module boundary 文档。
- [x] P0 梳理 `xllm_memory.c` 中 store 相关函数并迁移到 store 内部文件。
- [x] P0 梳理 sparse postings / BM25 相关函数并迁移到 lindex 内部文件。
- [x] P0 梳理 vector candidate / cosine / sqlite-vec 相关函数并迁移到 vindex 内部文件。
- [x] P1 梳理 ingest/search/apply 编排函数，保留在 pipeline 层。
- [x] P1 为拆分后的每层增加 focused smoke 或 compile-only 覆盖。
- [x] P1 保持 `xllm-memory.c` 根入口和 singlehead 生成兼容。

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
- [x] P0 建立固定 eval 数据集：代码库检索、文档检索、conversation memory。
- [x] P0 定义 eval 指标：top-k recall、MRR、precision@k、latency、context token cost。
- [x] P0 增加 `run_memory_eval.ps1` 或等价评测脚本。
- [x] P1 输出 eval report JSON/TXT，支持前后版本对比。
- [x] P1 增加 query rewrite / expansion 是否应属于 `xllm` 的设计判断。
- [x] P1 评估 hybrid weighted fusion 是否进入 v3 后续阶段。
- [x] P2 评估 future HNSW / external vector DB adapter，但不作为默认依赖。

验收标准：

- 每次调 retrieval 参数都能看到指标变化。
- AI IDE / claw 的代码检索和长期记忆检索有稳定回归样例。

## 6. Conversation Memory 策略

目标：从 raw turn 记忆走向类型化、可控、可删除的长期记忆策略。

当前基线：

- `XLLM_MEMORY_EXTRACTION_POLICY_NONE` 可跳过长期写入。
- `XLLM_MEMORY_EXTRACTION_POLICY_TURN_RESPONSE` 可写入 typed `turn_response`。
- `XLLM_MEMORY_EXTRACTION_POLICY_SUMMARY` 可写入 typed `summary`，优先使用宿主提供的 `sSummaryText`，未提供时回退到 response visible text。
- 写入 metadata 包含 `memory_type=conversation.turn_response.v1|conversation.summary.v1` 和对应 `extraction_policy`。
- 可按 metadata search/list/chunk/remove。

任务：

- [x] P0 extraction policy enum 已引入。
- [x] P0 bridge 默认 search-before-chat 且不默认 post-chat ingest。
- [x] P0 typed `turn_response` metadata 已落地。
- [x] P0 `remove_by_metadata` 支持清理 typed memory。
- [x] P0 设计 `summary` extraction policy。
- [x] P0 实现 `summary` extraction policy 和 smoke。
- [x] P0 设计 `task` memory 类型：open/done/canceled、owner、deadline、source turn。
- [x] P1 实现 `task` extraction policy 和 lifecycle smoke。
- [x] P1 设计 `fact` / `preference` 类型边界和冲突更新策略。
- [x] P1 实现 `fact` / `preference` 的最小抽取或宿主显式写入路径。
- [x] P1 增加 memory compaction：多条旧 conversation memory 合并为 summary。
- [x] P2 增加 user-approved memory write flow 设计，供产品层选择是否确认写入。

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
- workspace 默认排除 `.env*`、token/secret/credential 命名文件、私钥文件名和证书/密钥扩展。

任务：

- [x] P0 workspace ingest 可用。
- [x] P0 workspace ignore patterns / gitignore / nested gitignore 覆盖。
- [x] P0 sync file/files/workspace 可用。
- [x] P0 file event queue 和 watcher worker 可用。
- [x] P0 content hash skip unchanged 已实现。
- [x] P0 增加大 workspace 长跑测试：新增、修改、删除、重命名、touch-only。
- [x] P0 增加 watcher crash/restart/reopen DB 验证。
- [x] P1 设计默认敏感文件排除规则：`.env`、key、token、secret、binary、large file。
- [x] P1 增加 workspace index status API 或 diagnostics 扩展。
- [x] P1 增加 batch ingest progress callback 设计。
- [x] P2 评估语言感知 chunker：C/C++/Markdown/JSON 等结构化切分，结论见 `docs/LANGUAGE_AWARE_CHUNKING.md`；默认 generic chunker 保持生产兼容，语言感知模式进入 profile-gated 后续实现。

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
- [x] P0 定义 AI IDE 默认 context block 格式和引用格式。
- [x] P0 增加 source citation / chunk id / byte range 的上下文注入模板。
- [x] P1 增加 context packer eval：不同预算下召回损失和重复率。
- [x] P1 设计多源上下文优先级：session summary、active file、retrieved memory、tool result。
- [x] P2 支持宿主自定义 context block renderer。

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
- [x] P0 增加 core/session diagnostics 设计。
- [x] P0 增加 provider request id / response id / upstream status 统一暴露策略。
- [x] P1 增加 retrieval debug dump：query terms、candidate ranks、fusion details。
- [x] P1 增加 memory DB health check：schema、profile、orphan chunks、postings consistency。
- [x] P1 增加 structured log event taxonomy，供 xwork/IDE 收集。
- [x] P2 增加 telemetry-free guarantee 文档：默认不外发诊断。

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
- [x] P0 建立 full smoke 固定基线，并记录最新通过目录。
- [x] P0 增加 long-run memory stress：循环写入、删除、trim、reload。
- [x] P0 增加 SQLite WAL / busy timeout / transaction 策略审查。
- [x] P1 增加 sanitizer 或静态分析入口。
- [x] P1 增加资源泄漏审查：response/search/list/diagnostics/reset/free。
- [x] P1 增加多线程场景测试：并发 search + ingest / watcher worker。
- [x] P1 增加 crash consistency 设计：中断写入后 reopen。
- [x] P2 增加 Linux/macOS 构建策略评估，当前仍以 Windows-first 为准。

验收标准：

- 长时间运行不会出现明显泄漏、DB 损坏或状态漂移。
- 发布包可以被下游项目直接验证和集成。

## 11. Security / Privacy

目标：满足 AI IDE / claw 对本地代码、密钥和用户对话的基本安全要求。

任务：

- [x] P0 定义默认不入库路径和文件类型：`.env`、凭据、token、密钥、证书、二进制、大文件。
- [x] P0 增加 ingest-time secret scanner 最小实现或 hook。
- [x] P0 增加 metadata 标记：sensitivity、source_trust、user_scope。
- [x] P1 设计 memory delete/export API 的用户数据治理边界。
- [x] P1 评估 SQLite at-rest encryption 是否由 xllm 负责或交给宿主。
- [x] P1 增加 prompt injection 风险说明：retrieved context 是不可信输入。
- [x] P2 增加 per-project/per-user namespace 推荐实践。

验收标准：

- 默认配置不会轻易把敏感文件写入 memory。
- 宿主可以按用户/项目清理和导出长期记忆。

## 12. xwork / AI IDE / claw 集成样例

目标：提供足够清晰的集成样例，让上层 agent 产品可以直接复用。

任务：

- [x] P0 新增 `examples/agent_loop`：最小 `xllm + xwork-like tool executor` 示例。
- [x] P0 新增 `examples/ai_ide_memory`：workspace ingest + query + context apply 示例。
- [x] P0 新增 `examples/conversation_memory`：search-before-chat + explicit ingest-after-chat 示例。
- [x] P1 新增 `examples/task_memory`：长期任务状态写入、查询、完成、删除示例。
- [x] P1 新增 xwork integration note：哪些 hook 由 xwork 实现，哪些由 xllm 提供。
- [x] P1 增加 smoke 覆盖这些示例的可编译性和最小运行路径。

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
- [x] P0 增加 quickstart：core chat、session chat、memory RAG、conversation memory。
- [x] P1 增加 API ownership 文档：core/session/memory/bridge。
- [x] P1 增加 provider limitations 文档。
- [x] P1 增加 memory troubleshooting 文档。
- [x] P2 增加 release checklist 文档。

验收标准：

- 新接入者不需要阅读源码即可跑通最小调用、session、多轮 memory 和 workspace RAG。

## 14. Release / Versioning

目标：让 `xllm` 能作为基础库被 AI IDE / claw 固定版本依赖。

任务：

- [x] P0 `VERSION` / `RELEASE_NOTES.md` / header version 一致性验证可用。
- [x] P0 release bundle 生成可用。
- [x] P0 bundle-local verification 可用。
- [x] P0 checksum 和 metadata verification 可用。
- [x] P0 定义 API freeze policy：哪些阶段允许破坏性变更。
- [x] P0 定义 semantic versioning 规则。
- [x] P1 增加 changelog 分类：core/session/memory/provider/release/security。
- [x] P1 增加 downstream integration smoke：从 bundle 解压后编译最小 app。
- [x] P2 增加 release artifact 签名策略评估。

验收标准：

- 下游可以锁定版本、验证包完整性、明确升级风险。

## 15. 当前推荐推进顺序

短期按以下顺序推进：

- [x] P0 更新 README，加入本 spec 链接和 agent infrastructure 定位。
- [x] P0 写 AI IDE / claw 集成架构说明。
- [x] P0 建立 memory API 稳定性审查清单。
- [x] P0 设计并实现 conversation `summary` extraction policy。
- [x] P0 增加 workspace 敏感文件默认排除策略。
- [x] P0 建立 retrieval eval 数据集和脚本骨架。
- [x] P1 开始 memory store/lindex/vindex 内部拆分。
- [x] P1 新增最小 agent loop 示例。

## 16. 更新记录

- [x] 2026-04-21 创建本 spec，作为后续 `xllm` agent infrastructure 开发进度主跟踪文件。
- [x] 2026-04-21 新增 `docs/AGENT_INFRA_ARCHITECTURE.md`，固化 `xllm + xwork + AI IDE / claw` 集成边界、最小 agent loop、session/memory policy 和 tool 责任划分。
- [x] 2026-04-21 新增 `docs/MEMORY_API_STABILITY.md`，标记 memory public API 的 Stable/Provisional/Experimental 分层和 0.x 阶段 freeze policy。
- [x] 2026-04-21 新增 `memory_long_run` smoke，覆盖 SQLite-backed memory 的重复 ingest/search/delete/trim/reopen 长跑路径。
- [x] 2026-04-21 新增 `memory_error_consistency` smoke，固化代表性 memory invalid-request 路径的 error code/message 行为。
- [x] 2026-04-21 新增 `docs/PROVIDER_CAPABILITY_MATRIX.md` 和 `docs/provider_capabilities.json`，固化 provider capability matrix 与 accepted unsupported baselines。
- [x] 2026-04-21 新增 `docs/MEMORY_INTERNAL_MODULE_BOUNDARY.md`，定义 memory store/lindex/vindex/pipeline/chunk/embed 的内部依赖方向、职责边界和拆分验证门禁。
- [x] 2026-04-21 开始 store 拆分：将 SQLite vector table 命名 helper 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，后续继续迁移 schema/load/save/list/delete 周边 helpers。
- [x] 2026-04-21 store 拆分继续：将 locked record removal helper 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，让 SQLite 删除和内存数组移除保持在 store 区域附近。
- [x] 2026-04-21 store 拆分继续：将 record/chunk filter helper 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，统一删除、检索、list 的 store-side 过滤语义。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_record_count` / `xllm_memory_chunk_count` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，把 store state getter 收拢到 store 区域。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_get_scheme` / `xllm_memory_get_profile_id` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，继续收拢 store state getter。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_get_diagnostics` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，把 store/embed/index 状态诊断读取收拢到 store 区域。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_diagnostics_init` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，让 diagnostics init/read 成对归位。
- [x] 2026-04-21 store 拆分继续：将 memory list 的 updated_at 排序、nullable key 比较、record/chunk list 裁剪 helper 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，为后续迁移 list records/chunks 入口做依赖前置。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_list_records` / `xllm_memory_list_chunks` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，把 memory store list 入口收拢到 sqlite store 模块。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_remove*`、`xllm_memory_trim_conversation` 及其排序候选 helper 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，把 store 删除/裁剪入口收拢到 sqlite store 模块。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_search` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，让检索入口贴近 SQLite vector query 与 store-side record/chunk 扫描。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_create` / `xllm_memory_destroy` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，让 memory lifecycle 入口贴近 SQLite open/load/close。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_ingest_text` 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，让核心 record/chunk 写入入口贴近 SQLite persist helper。
- [x] 2026-04-21 store 拆分继续：将 `xllm_memory_search_result_reset`、record/chunk list result reset 迁移到 `src/xllm_memory/xllm_memory_sqlite.c`，消除 search/list 入口对主文件尾部 reset API 的依赖。
- [x] 2026-04-21 store 拆分 P0 收口：`xllm_memory_sqlite.c` 已承载 memory lifecycle、SQLite open/load/persist、ingest_text、list/remove/search、diagnostics 与 store state getter；`xllm_memory.c` 保留 options、workspace/file sync、conversation/task extraction 和编排层逻辑。
- [x] 2026-04-21 新增 conversation `summary` extraction policy 和 `memory_ingest_summary` smoke，覆盖显式 summary、response visible text fallback、typed metadata 和检索路径。
- [x] 2026-04-21 新增 workspace 敏感文件默认排除策略和 `memory_workspace_sensitive_defaults` smoke，覆盖 `.env*`、token/secret/credential 命名文件、key/cert 扩展跳过，以及 file metadata 的 `sensitivity/source_trust/user_scope` 标记。
- [x] 2026-04-21 新增 `tests/eval/memory` retrieval eval 骨架和 `build.bat memory-eval` 入口，固定覆盖 code/docs/conversation 三类数据集并输出 recall@k、MRR、precision@k、latency、context chars 报告。
- [x] 2026-04-21 新增 `src/xllm_memory/xllm_memory_lindex.c`，迁移 sparse tokenization、BM25-like scoring、lexical rank 和 SQLite sparse posting maintenance；已通过 `singlehead`、`memory_builtin_sparse`、`memory_hybrid_rrf` 和 `memory-eval` 验证。
- [x] 2026-04-21 新增 `src/xllm_memory/xllm_memory_vindex.c` 与 `src/xllm_memory/xllm_memory_vindex_sqlite.c`，迁移 vector score/rank fallback、sqlite-vec table/query/upsert/delete/load-extension helper；已通过 `singlehead`、`memory_hybrid_rrf`、`memory_scheme_mode_custom`、`sqlite_vec_probe` 和 `memory-eval` 验证。
- [x] 2026-04-21 新增 `src/xllm_memory/xllm_memory_pipeline.c` 与 `src/xllm_memory/xllm_memory_pipeline_sqlite.c`，迁移 search scoring fusion、hit clone、sorted result insert、record/chunk filter、search result reset、context block 构造、search/apply/search-and-apply public 入口等检索编排 helper；已通过 `singlehead`、`memory_builtin_sparse`、`memory_hybrid_rrf`、`memory_list_filters`、`memory_metadata_filters`、`memory_search_apply_budget`、`memory_search_apply_from_turn`、`memory_search_apply_distinct` 和 `memory-eval` 验证。
- [x] 2026-04-21 新增 `examples/conversation_memory` 和 `conversation_memory_example` smoke，覆盖 search-before-chat context apply 与 explicit ingest-after-chat 的最小 conversation memory 集成路径。
- [x] 2026-04-21 新增 `examples/ai_ide_memory` 和 `ai_ide_memory_example` smoke，覆盖 workspace ingest、AI IDE query、context apply、source/chunk/byte citation 注入与敏感默认跳过路径。
- [x] 2026-04-21 增加 ingest-time secret scanner：文件、目录、workspace/sync_file 路径默认检测明显 API key / private key / token / password 片段，目录类 ingest 以 `XLLM_MEMORY_SKIP_SECRET_DETECTED` 记录跳过；`memory_workspace_sensitive_defaults` 已覆盖普通源码文件内嵌密钥不会入库。
- [x] 2026-04-21 新增 `examples/agent_loop` 和 `agent_loop_example` smoke，覆盖 `memory search/apply -> session -> provider tool call -> xwork-like executor -> tool result continuation -> explicit summary memory write` 的最小闭环。
- [x] 2026-04-22 新增 `docs/LANGUAGE_AWARE_CHUNKING.md`，完成语言感知 chunker 评估：默认 generic chunker 保持生产兼容，Markdown/C-family/JSON 等语言感知模式作为 profile-gated 后续实现。
- [x] 2026-04-22 更新 `docs/MEMORY_INTERNAL_MODULE_BOUNDARY.md` 当前基线，确认 chunk/embed/store/lindex/vindex/pipeline 基础层已存在，剩余工作聚焦继续瘦身 `xllm_memory.c` facade/pipeline 表面积。
- [x] 2026-04-22 新增 `src/xllm_memory/xllm_memory_facade.c`，迁移 public memory option init、result init/reset、change-set reset 等 facade glue；已通过 `singlehead` 和 `memory_search_apply_turn,memory_ingest_workspace,memory_sync_workspace,memory_watcher_worker_state` focused smoke。
- [x] 2026-04-22 新增 `src/xllm_memory/xllm_memory_typed.c`，迁移 `xllm_memory_ingest_turn_response` typed memory public 编排入口；已通过 `singlehead` 和 `memory_ingest_turn_response,memory_ingest_summary,memory_extraction_policy,memory_conversation_filters` focused smoke。
- [x] 2026-04-22 继续 typed memory 拆分：将 `xllm_memory_ingest_task` 迁移到 `src/xllm_memory/xllm_memory_typed.c`；已通过 `singlehead` 和 `memory_task_type,task_memory_example` focused smoke。
- [x] 2026-04-22 完成 typed memory public 编排拆分：将 `xllm_memory_ingest_fact`、`xllm_memory_ingest_preference`、`xllm_memory_compact_conversation` 迁移到 `src/xllm_memory/xllm_memory_typed.c`；已通过 `singlehead` 和 `memory_fact_preference_type,memory_compact_conversation` focused smoke。
- [x] 2026-04-22 新增 `src/xllm_memory/xllm_memory_files.c`，迁移 `xllm_memory_ingest_file`、`xllm_memory_ingest_directory`、`xllm_memory_ingest_workspace` 文件/目录/workspace ingest 编排；已通过 `singlehead`、`memory_ingest_workspace,memory_ingest_progress,memory_workspace_sensitive_defaults` 和 `memory_sync_file` focused smoke。
- [x] 2026-04-22 继续 files/workspace 拆分：将 `xllm_memory_sync_workspace` 迁移到 `src/xllm_memory/xllm_memory_files.c`；已通过 `singlehead` 和 `memory_sync_workspace,memory_workspace_incremental,memory_workspace_long_run` focused smoke。
- [x] 2026-04-22 继续 files sync 拆分：将 `xllm_memory_sync_files` 和 `xllm_memory_sync_file_events` 迁移到 `src/xllm_memory/xllm_memory_files.c`；已通过 `singlehead` 和 `memory_sync_files,memory_sync_file_events,memory_file_event_queue` focused smoke。
- [x] 2026-04-22 新增 `src/xllm_memory/xllm_memory_watcher.c`，迁移 file event queue lifecycle、coalescing、push helpers 和 drain 编排；已通过 `singlehead` 和 `memory_file_event_queue,memory_watcher_compact_pending,memory_watcher_bridge,memory_watcher_pump` focused smoke。
- [x] 2026-04-22 继续 watcher 拆分：将 watcher bridge create/destroy/push/flush 等 public flow 迁移到 `src/xllm_memory/xllm_memory_watcher.c`；已通过 `singlehead` 和 `memory_watcher_bridge,memory_watcher_pump,memory_watcher_compact_pending` focused smoke。
- [x] 2026-04-22 继续 watcher 拆分：将 watcher pump create/destroy/push/flush 和 auto-flush helper 迁移到 `src/xllm_memory/xllm_memory_watcher.c`；已通过 `singlehead` 和 `memory_watcher_pump,memory_watcher_worker_state,memory_watcher_worker` focused smoke。
- [x] 2026-04-22 继续 watcher worker 拆分：将 worker after_push/after_flush/timing helper 迁移到 `src/xllm_memory/xllm_memory_watcher.c`；已通过 `singlehead` 和 `memory_watcher_worker_state,memory_watcher_worker_run_ready` focused smoke。
- [x] 2026-04-22 完成 watcher worker public flow 拆分：将 worker create/destroy/clear/state/push/poll/flush/run_ready/run_loop 迁移到 `src/xllm_memory/xllm_memory_watcher.c`；已通过 `singlehead` 和 `memory_watcher_worker_state,memory_watcher_worker,memory_watcher_worker_run_ready,memory_watcher_worker_run_loop` focused smoke。
- [x] 2026-04-22 完成 files sync core 拆分：将 `xllm_memory_sync_file` 迁移到 `src/xllm_memory/xllm_memory_files.c`，files 模块现在承载 file/directory/workspace ingest 与 sync file/files/workspace/file-events public flow；已通过 `singlehead` 和 `memory_sync_file,memory_sync_files,memory_sync_file_events,memory_sync_workspace,memory_workspace_incremental` focused smoke。
- [x] 2026-04-22 完成 memory public entrypoint 硬边界收口：将 `xllm_memory_make_change_set_from_ingest/sync` 迁移到 `src/xllm_memory/xllm_memory_files.c`，将 memory embedder facade API 迁移到 `src/xllm_memory/xllm_memory_facade.c`；`src/xllm_memory/xllm_memory.c` 不再直接定义 `XLLM_API` memory 入口，已通过 `singlehead`、`memory_change_set,memory_sync_file,memory_sync_files,memory_sync_file_events` 和 `memory_builtin_sparse,memory_builtin_e5,memory_diagnostics` focused smoke。
- [x] 2026-04-22 为 memory internal boundary 增加 static-analysis 防回归检查：`build.bat static-analysis -SkipCompile` 会验证 `src/xllm_memory/xllm_memory.c` 不再直接定义 public `XLLM_API` memory 入口。
- [x] 2026-04-22 完整运行 `build.bat static-analysis`，通过 `git diff --check`、memory internal boundary、smoke case enumeration，以及 memory/session/eval 关键示例的 `gcc -fsyntax-only` 编译门禁。
- [x] 2026-04-22 完成 memory boundary split 后 release-gate 验证：`build.bat release-gate -SkipSQLiteVec -SkipZip -OutputDir build\release_gate_memory_boundary` 通过版本、singlehead bundle、compile verification、checksums、metadata 和 artifact verification。
- [x] 2026-04-22 完成 memory boundary split 后 downstream integration smoke：`build.bat downstream-smoke -OutputDir build\downstream_smoke_memory_boundary` 通过 release zip 生成、解包、最小下游 app 编译运行和 memory ingest/search。
- [x] 2026-04-22 release-gate 增加 `-RunDownstream` 可选门禁，复用 release-gate 生成的 zip 执行 downstream integration smoke，并在 release gate report 中记录 downstream report 路径。
- [x] 2026-04-22 验证 `release-gate -RunDownstream` 编排：`build.bat release-gate -SkipSQLiteVec -RunDownstream -OutputDir build\release_gate_downstream_memory_boundary -DownstreamOutputDir build\release_gate_downstream_memory_boundary_downstream` 通过 release artifact verification、zip extract verification 和 downstream integration smoke。
- [x] 2026-04-22 加固 `release-gate -RunDownstream` 参数保护：禁止与 `-SkipZip` 同用，并禁止 `DownstreamOutputDir` 与 release `OutputDir` 任意重叠，避免 downstream smoke 清理目录或写入目录时误删/污染 release 产物；已验证同目录/父目录/子目录负向失败路径和 `build.bat release-gate -SkipSQLiteVec -RunDownstream -OutputDir build\release_gate_downstream_nonoverlap -DownstreamOutputDir build\downstream_for_release_gate_nonoverlap` 正向路径。
- [x] 2026-04-22 新增 `build.bat release-gate-options-test`，自动覆盖 `release-gate -RunDownstream` 的 `-SkipZip`、同目录、父目录、子目录四个负向参数保护路径。
- [x] 2026-04-22 将 `release-gate-options-test` 纳入 `build.bat static-analysis` 默认门禁，保留 `-SkipReleaseOptionTests` 逃生开关。
- [x] 2026-04-22 `release-gate-options-test` 增加 JSON/TXT 报告输出，最新报告为 `build\release_gate_option_tests\release_gate_option_tests_report.txt`。
- [x] 2026-04-21 新增 `docs/MEMORY_SQLITE_POLICY.md` 与 `memory_sqlite_policy` smoke；文件型 SQLite memory 默认 WAL、`synchronous=NORMAL`、可配置 busy timeout，并继续使用 `BEGIN IMMEDIATE` 写事务。
- [x] 2026-04-21 新增 `memory_workspace_long_run` smoke，覆盖 SQLite-backed workspace sync 的新增、修改、删除、重命名、touch-only skip 与 reopen 检索。
- [x] 2026-04-21 新增 `memory_watcher_reopen` smoke，覆盖 watcher pending crash/restart 后通过 workspace sync 恢复遗漏文件，并验证 SQLite DB reopen 后记录可检索。
- [x] 2026-04-21 新增 `docs/MEMORY_TASK_TYPE.md`、`xllm_memory_ingest_task` 与 `memory_task_type` smoke；`task.v1` typed memory 覆盖 open/done/canceled、owner、deadline、source conversation/turn metadata。
- [x] 2026-04-21 新增 `docs/MEMORY_FACT_PREFERENCE_TYPE.md`、`xllm_memory_ingest_fact`、`xllm_memory_ingest_preference` 与 `memory_fact_preference_type` smoke；`fact.v1` / `preference.v1` 仅支持宿主显式写入，冲突确认和抽取策略由 xwork/host 负责。
- [x] 2026-04-21 新增 `docs/DIAGNOSTICS_DESIGN.md`，固化 core/session diagnostics 与 trace payload 稳定字段。
- [x] 2026-04-21 新增 `docs/PROVIDER_OBSERVABILITY.md`，定义 provider request id、response id、HTTP/upstream status、retry attempt 暴露策略。
- [x] 2026-04-21 新增 `docs/QUICKSTART.md`，覆盖 core chat、session chat、memory RAG、conversation memory 与 task memory 入口。
- [x] 2026-04-21 新增 `docs/VERSIONING.md`，定义 0.x 与 1.0 semantic versioning、public API 兼容和 release checklist 规则。
- [x] 2026-04-21 新增 `docs/SMOKE_BASELINE.md`，记录最新 full smoke pass `build\smoke_runs_fresh_140`、当前新增用例 focused delta reports 和刷新命令。
- [x] 2026-04-21 新增 `examples/task_memory` 与 `task_memory_example` smoke，覆盖 `task.v1` 长期任务记忆的 open 写入、检索注入、done 更新和按 source URI 删除。
- [x] 2026-04-21 新增 `docs/API_OWNERSHIP.md`，明确 core/session/memory/bridge 与 xwork/host 的 API ownership 边界。
- [x] 2026-04-21 新增 `docs/PROVIDER_LIMITATIONS.md`，补齐 provider limitations、timeout、retry、rate limit 和 capability handling 指南。
- [x] 2026-04-21 新增 `docs/MEMORY_TROUBLESHOOTING.md`，整理 memory create/search/workspace ingest/SQLite/profile/context apply/resource cleanup 排障路径。
- [x] 2026-04-21 新增 `build.bat static-analysis` 与 `tools/static_analysis/run_static_analysis.ps1`，默认执行 `git diff --check`、smoke-list 枚举和关键 memory 示例的 `gcc -fsyntax-only`。
- [x] 2026-04-21 完善 `build.bat memory-eval`，在固定 JSON/TXT eval report 基础上支持 `-BaselineReport` 前后版本对比，并输出 `memory_eval_compare.json/txt`。
- [x] 2026-04-21 新增 `docs/MEMORY_RETRIEVAL_EVOLUTION.md`，明确 query rewrite/expansion 默认由 host/xwork 控制，xllm 仅保留可诊断的可选原语；hybrid weighted fusion 进入 v3-later experimental gate，默认继续使用 RRF。
- [x] 2026-04-21 新增 `xllm_memory_check_health` 与 `memory_health_check` smoke，覆盖 SQLite schema/profile、内存/DB count parity、orphan chunk 和 sparse postings consistency 检查。
- [x] 2026-04-21 新增 `xllm_memory_search_debug` 与 `memory_retrieval_debug` smoke，暴露 query terms、document frequency、scored candidates、lexical/vector/RRF score、rank 和 final top-k inclusion。
- [x] 2026-04-21 新增 `xllm_memory_get_workspace_status` 与 `memory_workspace_status` smoke，支持按 workspace root/source URI prefix 汇总 indexed record/chunk、file bytes、mtime range、sensitivity/source trust 和 missing path 计数。
- [x] 2026-04-21 新增 `xllm_memory_ingest_progress_fn` 与 `memory_ingest_progress` smoke，目录/workspace ingest 可按文件报告 visited/ingested/skipped/failed 累计进度，并支持回调返回非 0 中止扫描。
- [x] 2026-04-21 新增 structured log event taxonomy：`xllm_log_event_name`、`xllm_log_level_name`、`xllm_trace_kind_name` 提供稳定事件/级别/trace 名称，`docs/DIAGNOSTICS_DESIGN.md` 固化 host structured row 字段，`log_event_taxonomy` smoke 覆盖名称稳定性。
- [x] 2026-04-21 为真实 provider probe matrix 新增 `real_provider_probe_stable_summary.txt/json`，剔除路径、时间戳、duration、request/response id、visible output 等易变字段，保留 case outcome/status/error/finish/capability 维度，便于发布前 diff。
- [x] 2026-04-21 新增 `session_tool_compact_regression` smoke，覆盖同一 session 内 `tool call -> tool result -> continuation -> summarize compact`，并断言 tool-loop trace 与 compact trace 均被触发。
- [x] 2026-04-21 新增 `tests/eval/session` session summary benchmark 和 `build.bat session-summary-bench` 入口，输出 JSON/TXT，覆盖 keyword retention、token budget change、summary size 和 latency。
- [x] 2026-04-21 新增 `tests/eval/memory/memory_benchmark.c` 和 `build.bat memory-bench` 入口，输出 JSON/TXT，覆盖 ingest latency、search latency p50/p95、SQLite bytes、record/chunk counts 和 reload time。
- [x] 2026-04-21 新增 `memory_concurrent_ingest_search` smoke，同一 memory 实例下并发执行 direct ingest、search，并同时通过 watcher worker 批量写入文件变更，覆盖 memory mutex / SQLite FULLMUTEX / watcher queue 基础并发路径。
- [x] 2026-04-21 新增 `docs/SECURITY_PRIVACY.md`，固化 memory delete/export 用户数据治理边界、SQLite at-rest encryption 由 host 负责、retrieved context 不可信、默认不外发 telemetry，以及 per-project/per-user namespace 推荐实践。
- [x] 2026-04-22 新增 `build.bat downstream-smoke` 与 `tools/release/run_downstream_integration_smoke.ps1`，生成 release zip、解压 bundle、编译并运行最小下游 app，覆盖 extracted bundle 的 include/source/lib 布局。
- [x] 2026-04-22 新增 `docs/RELEASE_CHECKLIST.md`，固定 release checklist、changelog 分类 `core/session/memory/provider/release/security` 和 downstream integration smoke 门禁。
- [x] 2026-04-22 对齐 Memory v3 总体进度：`tests/eval/memory` 已固定覆盖 code/docs/conversation 三类数据集，Memory v3 章节的 retrieval eval 任务同步标记完成。
- [x] 2026-04-22 新增 `xllm_memory_compact_conversation`、`docs/MEMORY_COMPACTION.md` 与 `memory_compact_conversation` smoke；host/xwork 提供 summary 文本，xllm 负责将 `conversation.turn_response.v1` 合并为 `conversation.summary.v1` 并可删除源 turn records。
- [x] 2026-04-22 新增 `tests/eval/context`、`build.bat context-packer-eval` 与 `docs/CONTEXT_PACKING.md`，固定评测 context apply 的预算裁切、distinct-by-record、min-score 过滤和多源上下文优先级设计。
- [x] 2026-04-22 新增 `docs/RESOURCE_OWNERSHIP.md` 与 `resource_cleanup` smoke，固定 public init/reset/free/destroy 所有权合约，并覆盖 request/turn/error/tool result、memory search/list/debug/diagnostics/context apply 的重复清理路径。
- [x] 2026-04-22 新增 `docs/CRASH_CONSISTENCY.md` 与 `memory_crash_consistency` smoke，模拟 SQLite 未提交写事务中断后 reopen，验证只保留已提交记录且 health check 无 orphan/count drift。
