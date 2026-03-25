# xllm 旧设计收尾清单

本文档用于在切换到基于 [MEMORY_DESIGN.md](/D:/Git/xllm/MEMORY_DESIGN.md) 的下一轮整体设计前，
快速确认当前这轮“旧设计”开发的完成状态、已接受限制，以及后续仅保留的验证工作。

## 1. 当前状态

当前 `xllm` 旧设计主线已经具备以下能力：

- 三层入口可用：`xllm_runtime`、高层 `xllm`、`xllm_session`
- 单头文件分发可生成：[singlehead/xllm.h](/D:/Git/xllm/singlehead/xllm.h)
- 三个 adapter 主线已打通：
  - `openai_compat`
  - `anthropic_native`
  - `ollama_native`
- 统一输入/输出/流式事件可用
- 自动工具循环、session 压缩/摘要、trace/log、代理、真实 probe 工具链均已有实现

## 2. 本地回归入口

旧设计这一轮的本地回归，统一以这两个入口为准：

- 本地 smoke matrix：
  - [run_smoke_matrix.ps1](/D:/Git/xllm/run_smoke_matrix.ps1)
  - [run_smoke_matrix.bat](/D:/Git/xllm/run_smoke_matrix.bat)
- 真实联调 matrix：
  - [run_real_provider_probe_matrix.ps1](/D:/Git/xllm/run_real_provider_probe_matrix.ps1)
  - [run_real_provider_probe_matrix.bat](/D:/Git/xllm/run_real_provider_probe_matrix.bat)

当前本地 smoke matrix 已全量通过，报告默认输出到：

- [smoke_matrix_report.json](/D:/Git/xllm/build/smoke_runs/smoke_matrix_report.json)
- [smoke_matrix_report.txt](/D:/Git/xllm/build/smoke_runs/smoke_matrix_report.txt)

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
  - [xllm_adapter.c](/D:/Git/xllm/src/xllm_adapter/xllm_adapter.c#L8065)
- Anthropic 文档输入当前主力只支持 PDF
  - [xllm_adapter.c](/D:/Git/xllm/src/xllm_adapter/xllm_adapter.c#L7232)
  - [xllm_adapter.c](/D:/Git/xllm/src/xllm_adapter/xllm_adapter.c#L7270)
- Ollama 图片 `provider_file_id` 不支持，这是当前 REST chat API 限制
  - [xllm_adapter.c](/D:/Git/xllm/src/xllm_adapter/xllm_adapter.c#L10276)
- Ollama 仅支持 `tool_choice=auto/none`
  - [xllm_adapter.c](/D:/Git/xllm/src/xllm_adapter/xllm_adapter.c#L10616)
- Ollama 结构化输出当前仍为 `best-effort`
  - [xllm_adapter.c](/D:/Git/xllm/src/xllm_adapter/xllm_adapter.c#L10719)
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

- [azure_openai_stateless.c](/D:/Git/xllm/examples/openai/azure_openai/azure_openai_stateless.c)
- [azure_openai_session.c](/D:/Git/xllm/examples/openai/azure_openai/azure_openai_session.c)
- [azure_openai_stream.c](/D:/Git/xllm/examples/openai/azure_openai/azure_openai_stream.c)
- [azure_openai_json_schema.c](/D:/Git/xllm/examples/openai/azure_openai/azure_openai_json_schema.c)
- [azure_openai_tool_loop.c](/D:/Git/xllm/examples/openai/azure_openai/azure_openai_tool_loop.c)
- [azure_openai_multimodal.c](/D:/Git/xllm/examples/openai/azure_openai/azure_openai_multimodal.c)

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

## 7. 建议的切换点

满足以下条件后，可以视为旧设计阶段完成，开始进入下一轮整体设计与开发：

- 本地 smoke matrix 通过
- OpenAI 真实联调至少完成一轮基础验证
- 当前已接受限制已明确记录
- 新一轮设计以 [MEMORY_DESIGN.md](/D:/Git/xllm/MEMORY_DESIGN.md) 为主线重新展开
