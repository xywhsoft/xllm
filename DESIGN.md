# xllm 设计文档 v1

## 1. 文档目的

本文档是 `xllm` v1 的正式设计基线。

这次重构的目标不是继续补丁式扩展，而是把已经讨论确认的设计重新组织成一套内部自洽、边界清晰、便于落地实现的整体方案。

本文档重点回答 5 个问题：

1. `xllm` 到底是什么，不是什么
2. 宿主程序如何最简单地使用它
3. 输入、输出、流式、工具调用、会话上下文如何统一建模
4. 不同平台和模型差异如何被能力系统吸收
5. `xrt` 如何成为 `xllm` 的运行时主线

## 2. 项目定位与边界

### 2.1 `xllm` 的定位

`xllm` 是一个独立的 C 语言 LLM 抽象库。

它的职责是：

- 向宿主提供统一的模型调用接口
- 统一不同 provider / protocol 的输入、输出、流式和错误语义
- 提供高层易用对象和低层无状态真相两套调用路径
- 为多轮会话提供可选的短期上下文管理能力

它不是：

- 某一家厂商的官方 SDK
- Agent 框架
- RAG 框架
- 文档处理系统
- 数据库存储层
- 配置文件系统

### 2.2 `xllm` 负责什么

`xllm` 负责：

- 统一公共 API
- provider / adapter 抽象
- profile 注册与模型绑定
- 能力模型与请求校验
- 输入消息构建与上下文块编译
- 统一输出对象与流式事件
- 会话级短期上下文管理
- 自动 / 手动上下文压缩
- 标准错误模型
- 同步 / 异步 / 协程调用入口

### 2.3 `xllm` 不负责什么

`xllm` 不负责：

- 配置文件格式设计与加载
- 环境变量解析
- 长期记忆、向量检索、RAG
- 工具的真实业务执行逻辑
- OCR、PDF 解析、DOCX 解析等文档预处理
- UI / CLI / Web 网关逻辑
- 数据库存储、会话持久化后端

### 2.4 纯库模式

`xllm` 采用纯库模式。

所有连接信息、鉴权信息、模型绑定、默认参数、会话策略，都由宿主程序通过 API 显式传入。

因此 v1 明确不提供：

- `xllm_load_config()`
- JSON / TOML / YAML 配置文件约定
- `${ENV}` 自动展开

## 3. 总体设计原则

### 3.1 低层无状态真相，高层易用封装

`xllm` 同时提供三层能力：

1. 低层无状态调用
2. 高层单对象易用调用
3. 可选的 `session` 会话增强层

它们的关系是：

- 低层无状态 API 是标准真相
- 高层 `xllm` 对象是易用封装
- `xllm_session` 是面向多轮会话的增强封装

### 3.2 对外统一，对内开放

`xllm` 对宿主暴露统一的请求、响应和事件模型。

在库内部，不同 adapter 可以按最合适的上游协议工作，例如：

- `openai_compat`
- `anthropic_native`
- `gemini_native`
- `ollama_native`

统一发生在公共语义层，不要求所有上游协议长得一样。

### 3.3 输入与输出对称

`xllm` 不能把输入建模成一个字符串，也不能把输出退化成一个 `text` 字段。

现代 LLM API 已经要求统一处理：

- 文本
- 图片
- 文件 / 附件
- JSON
- 工具调用
- 思考过程
- 拒绝 / 安全过滤
- 流式增量

因此，输入和输出都采用结构化模型。

### 3.4 流式与非流式共用一条内部路径

流式和非流式不能演化为两套核心逻辑。

统一规则是：

- adapter 先把上游流式或非流式结果归一化成标准事件
- 内部统一累积器根据事件组装最终 `xllm_response`
- 非流式也复用同一套最终装配逻辑

### 3.5 源码级 API 优先

v1 当前按源码级 API 维护，不承诺强 ABI 稳定性。

这意味着：

- 公共结构尽量强类型、语义清晰
- 升级库版本时，宿主默认重新编译
- 不为了“过早 ABI 封装”牺牲 C API 易用性

### 3.6 扩展能力通过 `xvalue` 保留

主路径优先使用强类型结构。

以下位置允许使用 `xvalue` 作为扩展槽位：

- 工具输入 schema
- `vendor_extra`
- `raw`
- provider 私有元数据

## 4. 运行时主线与 `xrt` 集成

### 4.1 `xrt` 是基础运行时

`xllm` 建立在 `xrt` 之上。

`xrt` 提供的关键能力包括：

- `xvalue`
- HTTP / TLS 基础设施
- `xfuture` / `xpromise` / `xtask`
- `xTaskRunThread` / `xTaskRunEngine` / `xTaskRunCo`
- 协程调度能力

### 4.2 异步主线

`xllm` 不自造平行异步模型，而是直接建立在：

- `task -> future -> coroutine`

这条主线上。

因此：

- 异步 API 返回 `xfuture*`
- 取消使用 `xfuture` 的取消语义
- 线程、engine、协程只是不同的投递入口

### 4.3 runtime hooks

`xllm_runtime` 的创建选项应显式支持：

- allocator hooks
- logger hooks
- trace hooks
- debug hooks

约束如下：

- allocator 默认使用 `xrt` 的分配器
- allocator 是 create-time immutable
- `runtime` 创建完成后不可再修改 allocator
- logger / trace / debug mode 可允许有限运行时调整

这样可以避免申请与释放走不同分配器的错误。

## 5. 三层调用模型

### 5.1 第一层：低层无状态 API

低层无状态 API 面向专业宿主和精确控制场景。

它的特点是：

- 每次请求都显式给出完整输入
- 不隐式保留历史
- 不隐式执行工具
- 不隐式压缩上下文

这层 API 是 `xllm` 的标准真相。

### 5.2 第二层：高层 `xllm` 对象

高层 `xllm` 对象面向“最简单使用流”。

它内部持有：

- `runtime`
- 当前绑定的 profile
- 默认系统提示词
- 默认调用选项
- 可选工具执行器

高层对象让宿主可以按下面的方式工作：

1. 创建 `xllm`
2. 绑定或切换 profile
3. 设置默认系统提示词
4. 构建本轮 `xllm_turn`
5. 同步或异步发送
6. 读取统一响应

### 5.3 第三层：`xllm_session`

`xllm_session` 是可选增强层，用于多轮对话。

它负责：

- 近期历史维护
- 滚动摘要
- 活跃工具链维护
- token 预算控制
- 自动 / 手动压缩
- 提交式写回

它不负责：

- 长期记忆
- 数据库存储
- 向量检索
- 跨会话业务状态

## 6. 核心对象

### 6.1 `xllm_runtime`

`xllm_runtime` 是库运行时实例，负责：

- adapter 注册表
- profile 注册表
- 内建模型能力注册表
- 全局运行时 hooks

`xllm` 不依赖全局单例，采用多实例 `runtime` 模型。

### 6.2 provider 与 adapter

`provider` 回答“谁提供能力”，例如：

- `openai`
- `anthropic`
- `google`
- `moonshot`
- `deepseek`
- `ollama`

`adapter` 回答“如何连接和映射协议”，例如：

- `openai_compat`
- `anthropic_native`
- `gemini_native`
- `ollama_native`

### 6.3 `xllm_profile`

`profile` 是宿主注册进 `xllm` 的连接描述，也是用户层最小切换单位。

一个 profile 至少包含：

- `id`
- `name`
- `provider`
- `adapter`
- `base_url`
- `auth`
- `models`
- `defaults`
- `vendor_extra`

附加约束：

- `auth` 采用“通用认证结构 + extra headers”
- adapter 可以自动补齐平台必需默认头
- profile 可以覆盖这些默认头
- provider 常见字段允许少量结构化暴露
- transport 选项采用“runtime 默认 + profile 覆盖”
- 代理能力只作为预留设计，不进入 v1 主实现

### 6.4 model binding

profile 中的模型绑定不是裸模型名，而是带能力与限制声明的绑定对象。

建议至少区分两个槽位：

- `text`
- `multimodal`

使用 `multimodal` 而不是 `vision`，因为 v1 需要支持的不只是图片，还包括文件、附件及其他多模态输入。

### 6.5 `xllm`

高层 `xllm` 对象是面向业务代码的主入口。

它对宿主暴露：

- profile 切换
- 默认系统提示词
- 默认调用选项
- 可选自动工具循环

### 6.6 `xllm_session`

`xllm_session` 是建立在无状态调用之上的会话对象。

它的公共语义始终基于本地 session 状态。

provider 远端 conversation state 一类能力：

- 只能作为 adapter 内部优化
- 可以通过 `raw` / `vendor_extra` 保留
- 不能成为 `xllm` 的核心公共语义

## 7. 模型与能力系统

### 7.1 内建模型注册表 + 宿主覆盖

“模型支持什么能力”不能只靠库内硬编码，也不能完全交给宿主猜。

`xllm` 采用混合方案：

- 库内维护常见模型能力注册表
- 宿主可在 profile 里声明、修正或覆盖实际部署能力

### 7.2 未知模型策略

对完全未知模型，采用保守策略：

- 默认只认为支持 `TEXT_IN`
- 默认只认为支持 `TEXT_OUT`

图片、文件、JSON 输出、工具调用、流式、思考显示等能力，都需要宿主显式声明。

### 7.3 能力合成模式

建议支持：

- `AUTO`
- `MERGE`
- `EXACT`

含义：

- `AUTO`：优先用库内已知能力；未知时保守处理
- `MERGE`：库内能力与宿主覆盖合并
- `EXACT`：完全信任宿主声明

### 7.4 能力分层

能力至少分三层：

1. 语义能力
2. 传输能力
3. 限制参数

#### 语义能力

建议至少覆盖：

- `TEXT_IN`
- `IMAGE_IN`
- `FILE_IN`
- `AUDIO_IN`
- `VIDEO_IN`
- `TOOL_RESULT_IN`
- `TEXT_OUT`
- `IMAGE_OUT`
- `FILE_OUT`
- `AUDIO_OUT`
- `VIDEO_OUT`
- `JSON_OUT`
- `TOOL_CALL_OUT`
- `THINKING_SUMMARY_OUT`
- `THINKING_FULL_OUT`
- `STREAM`
- `REASONING_CONTROL`
- `PARALLEL_TOOL_CALL`
- `CITATION_OUT`

#### 传输能力

建议至少覆盖：

- `INLINE_TEXT`
- `INLINE_BYTES`
- `URL`
- `PROVIDER_FILE_ID`
- `STREAMING_RESPONSE`
- `ARTIFACT_STREAM`

#### 限制参数

建议至少覆盖：

- 支持的 MIME 类型
- 单 part 最大大小
- 最大图片数量
- 最大文件数量
- 最大 part 数量
- 最大上下文窗口
- 最大输出 tokens

### 7.5 窗口模型与 token 预算

为了支持 `session` 自动压缩，模型绑定除了能力位之外，还需要窗口预算元数据，例如：

- `window_mode`
- `max_context_tokens`
- `max_input_tokens`
- `max_output_tokens`
- `recommended_output_reserve`
- `tokenizer_id`

### 7.6 token 计数策略

上下文压缩不能只靠字符数，必须依赖 token 预算。

`xllm` 采用混合计数策略：

- 优先使用 provider 官方计数能力
- 不可用时退化为本地估算
- 自动压缩时保留安全余量
- 请求结束后使用实际 usage 做校准

## 8. 输入模型

### 8.1 输入真相：消息 + 内容分片

输入不能设计成平铺字段，例如：

- `system_prompt`
- `prompt`
- `images[]`
- `files[]`

正确的权威输入模型是：

- `messages[]`
- 每条消息有 `role`
- 每条消息有有序的 `parts[]`

### 8.2 角色模型

建议至少支持：

- `system`
- `user`
- `assistant`
- `tool`

说明：

- 系统提示词用 `system` 消息表示
- 用户输入用 `user` 消息表示
- 历史助手回复用 `assistant` 消息表示
- 工具结果回灌用 `tool` 消息表示

### 8.3 内容分片模型

建议的 part 类型至少包括：

- `text`
- `image`
- `file`
- `audio`
- `video`
- `json`

其中：

- `json` 可用于结构化工具结果或其他结构化内容

### 8.4 数据来源模型

每个 part 的数据来源独立建模，至少支持：

- `inline_text`
- `inline_bytes`
- `url`
- `provider_file_id`

低层消息模型的真相是：

- `part.kind + source.kind`

### 8.5 本地文件 helper

本地文件路径不应成为低层协议真相。

但高层 API 应提供便利 helper，例如：

- `xllm_turn_add_image_file()`
- `xllm_turn_add_file()`

对于高层收到的本地文件路径，默认采用：

- `AUTO`

策略。

也就是由 `xllm` 根据 adapter 能力和平台最佳方式自动决定：

- 直接内联 bytes
- 预上传并使用 `file_id` / `file_uri`
- 或直接报不支持

### 8.6 系统提示词的继承模型

系统提示词不应只存在于构造时，也不应只能放在每轮请求里。

建议采用三层继承：

- `xllm` 对象默认系统提示词
- `xllm_session` 会话级系统提示词
- 本轮 `turn/request` 临时系统提示词

并支持三种模式：

- `INHERIT`
- `REPLACE`
- `APPEND`

### 8.7 工具定义与工具策略

工具调用不是普通内容分片，而是模型交互协议的一部分。

因此，输入模型应单独包含：

- `tools[]`
- `tool_policy`

建议工具定义至少包含：

- `tool_id`
- `wire_name`
- `description`
- `input_schema`
- `vendor_extra`

约束如下：

- `tool_id` 用于宿主内部唯一标识与执行器查找
- `wire_name` 用于真正发给模型的工具名
- 若宿主未提供 `wire_name`，库可从 `tool_id` 生成稳定合法名称
- `tool_id` 建议采用命名空间风格，例如 `app.weather.get_current`

工具策略至少包含：

- `auto`
- `none`
- `required`
- `named`

并支持：

- 是否允许并行工具调用

另外建议区分两类工具：

- `CLIENT`
- `PROVIDER`

前者由宿主执行器负责，后者由 adapter 透传 provider 原生工具能力。

### 8.8 工具相关消息

消息模型还必须支持两类工具历史：

1. assistant 发起的 `tool_calls`
2. tool 返回的 `tool result`

规则：

- `assistant` 消息可携带 `tool_calls[]`
- `tool` 消息应带 `tool_call_id`
- `tool` 消息内容继续复用统一 `parts[]`

因此工具结果不仅可以是文本，也可以是 JSON、图片或文件。

### 8.9 上下文块

宿主不应总是手工拼最终消息序列。

`xllm` 应接受更高层的 `context_blocks`，例如：

- `system`
- `session_summary`
- `history`
- `memory`
- `knowledge`
- `user`
- `tool_result`

然后由 composer 负责：

1. 排序
2. 裁剪
3. 编译为标准 `messages[]`

因此：

- `context_blocks` 是高层输入
- `messages[]` 是 adapter 的最终标准输入

### 8.10 模型槽位路由

如果请求只包含文本，则默认使用：

- `text`

如果出现以下任一情况，则默认需要：

- `multimodal`

触发条件包括：

- 图片输入
- 文件 / 附件输入
- 音频输入
- 视频输入

如果宿主显式强制 `slot=text`，但请求中出现多模态输入，应直接报错。

## 9. 输出模型

### 9.1 输出真相：`outputs[]`

现代 LLM 输出不能退化为单个字符串。

`xllm_response` 的权威真相应是：

- `outputs[]`

### 9.2 输出项类型

建议至少支持以下输出项：

- `message`
- `thinking`
- `tool_call`
- `refusal`

说明：

- `message` 表示正式回复
- `thinking` 表示思考摘要或思考文本
- `tool_call` 表示模型发起的工具调用
- `refusal` 表示模型拒答或安全拒绝

### 9.3 正式回复

`message` 输出继续复用与输入一致的 `parts[]` 模型。

这意味着正式回复可以统一承载：

- 文本
- JSON
- 图片
- 文件
- 音频
- 视频

### 9.4 思考过程

思考过程不应与正式文本混在一起。

建议独立建模，并至少区分：

- 不可见
- 仅摘要可见
- 全量可见

### 9.5 工具调用输出

工具调用应独立建模，不应伪装成普通文本。

至少包含：

- `call_id`
- `tool_id`
- `tool_name`
- `arguments_json`
- continuation metadata
- `vendor_extra`

### 9.6 便利视图与 helper API

虽然 `outputs[]` 是真相，但 `xllm_response` 仍应提供轻量便利视图，例如：

- `visible_text`
- `status`
- `usage`
- `finish_reason`
- `effective_params`
- `refusal_info`
- `safety_info`

同时建议提供 helper API，例如：

- `xllm_response_get_text()`
- `xllm_response_get_tool_call_count()`
- `xllm_response_get_tool_call()`
- `xllm_response_get_json()`

这些 helper 只为易用性服务，不改变 `outputs[]` 才是权威数据的事实。

### 9.7 artifact 输出与落地策略

图片、文件等输出可能很大，因此不能默认都完整塞进内存。

建议支持以下 artifact materialization policy：

- `reference_only`
- `inline_small`
- `stream_to_sink`

v1 默认策略为：

- `inline_small`

并明确：

- 大对象优先通过 `artifact_sink` 落地
- 即使 artifact 通过 sink 或引用形式输出，`xllm_response.outputs[]` 仍要保留 artifact 元信息
- 阈值可由 runtime 默认、profile 默认和本轮 `call_options` 逐层覆盖

## 10. 流式事件模型

### 10.1 流式是一等能力

现代 LLM API 的核心体验之一就是流式响应。

`xllm` 必须把流式视为一等能力，而不是附加特性。

### 10.2 事件模型采用 typed event

`xllm_event` 应采用 typed event 设计，而不是抽象路径补丁协议。

这样更适合：

- UI 实时回显
- 工具调用增量组装
- artifact 流式处理
- 不同 provider SSE 差异归一化

### 10.3 标准事件类型

建议至少包括：

- `START`
- `OUTPUT_BEGIN`
- `TEXT_DELTA`
- `THINKING_DELTA`
- `TOOL_CALL_DELTA`
- `TOOL_CALL_READY`
- `ARTIFACT_BEGIN`
- `ARTIFACT_CHUNK`
- `ARTIFACT_READY`
- `REFUSAL`
- `USAGE`
- `OUTPUT_END`
- `ERROR`
- `END`

### 10.4 流式与非流式兼容

同步 / 异步，与流式 / 非流式，是两条正交维度。

规则如下：

- 支持真实流式的上游，在允许流式时按增量事件推送
- 不支持真实流式的上游，在允许 fallback 时可合成最终事件序列
- 若调用方要求 `REQUIRE_STREAM`，但模型或 adapter 不支持真实流式，则直接报错

建议事件带：

- `synthetic`

标记，用于标识该事件是否为库合成。

## 11. API 总体设计

### 11.1 低层无状态 API

低层 API 面向精确控制场景。

建议形式：

```c
typedef struct xllm_runtime xllm_runtime;

int xllm_runtime_create(const xllm_runtime_options *opt, xllm_runtime **out);
void xllm_runtime_destroy(xllm_runtime *rt);

int xllm_register_adapter(xllm_runtime *rt, const xllm_adapter *adapter);
int xllm_register_profile(xllm_runtime *rt, const xllm_profile *profile);

int xllm_validate_request(
    xllm_runtime *rt,
    const xllm_request *req,
    const xllm_call_options *opt,
    xllm_error *err
);

int xllm_chat(
    xllm_runtime *rt,
    const xllm_request *req,
    const xllm_call_options *opt,
    xllm_response **out_resp
);
```

### 11.2 异步 API

异步 API 不自造新的句柄类型，直接使用 `xfuture*`。

建议提供：

```c
xfuture* xllm_chat_async_thread(
    xllm_runtime *rt,
    const xllm_request *req,
    const xllm_call_options *opt
);

xfuture* xllm_chat_async_engine(
    xllm_runtime *rt,
    xnetengine *engine,
    uint32 affinity_key,
    const xllm_request *req,
    const xllm_call_options *opt
);

xfuture* xllm_chat_async_co(
    xllm_runtime *rt,
    xcosched *sched,
    const xllm_request *req,
    const xllm_call_options *opt,
    size_t stack_size
);
```

### 11.3 高层易用 API

高层 API 是“最简单使用流”的正式入口。

建议形式：

```c
typedef struct xllm xllm;
typedef struct xllm_turn xllm_turn;

xllm* xllm_create(xllm_runtime *rt, const xllm_create_options *opt);
void xllm_destroy(xllm *llm);

int xllm_bind_profile(xllm *llm, const char *profile_id);
int xllm_set_system_prompt(xllm *llm, const char *text);
int xllm_set_tool_executor(xllm *llm, const xllm_tool_executor *exec);
int xllm_set_tool_executor_async(xllm *llm, const xllm_tool_executor_async *exec);

void xllm_turn_init(xllm_turn *turn);
void xllm_turn_reset(xllm_turn *turn);

int xllm_turn_set_system_prompt(xllm_turn *turn, const char *text);
int xllm_turn_set_system_mode(xllm_turn *turn, xllm_system_mode mode);
int xllm_turn_add_user_text(xllm_turn *turn, const char *text);
int xllm_turn_add_image_file(xllm_turn *turn, const char *path, const char *mime_type);
int xllm_turn_add_file(xllm_turn *turn, const char *path, const char *mime_type);
int xllm_turn_add_tool(xllm_turn *turn, const xllm_tool_def *tool);

int xllm_send(
    xllm *llm,
    const xllm_turn *turn,
    const xllm_call_options *opt,
    xllm_response **out_resp
);

xfuture* xllm_send_async_thread(
    xllm *llm,
    const xllm_turn *turn,
    const xllm_call_options *opt
);
```

### 11.4 `session` API

会话 API 面向多轮对话。

建议形式：

```c
typedef struct xllm_session xllm_session;

int xllm_session_create(
    xllm_runtime *rt,
    const xllm_session_options *opt,
    xllm_session **out
);

void xllm_session_destroy(xllm_session *sess);

int xllm_session_set_system_prompt(xllm_session *sess, const char *text);
int xllm_session_clear_history(xllm_session *sess);
int xllm_session_compact(
    xllm_session *sess,
    const xllm_compact_options *opt,
    xllm_compact_result *out
);

int xllm_session_chat(
    xllm_session *sess,
    const xllm_turn_request *turn,
    const xllm_call_options *opt,
    xllm_response **out_resp
);

xfuture* xllm_session_chat_async_thread(
    xllm_session *sess,
    const xllm_turn_request *turn,
    const xllm_call_options *opt
);

int xllm_session_export_state(
    xllm_session *sess,
    xllm_session_state **out_state
);

int xllm_session_import_state(
    xllm_runtime *rt,
    const xllm_session_state *state,
    xllm_session **out_sess
);
```

### 11.5 回调合同

建议定义：

```c
typedef bool (*xllm_event_callback)(const xllm_event *ev, void *ud);
```

规则：

- 返回 `true` 表示继续
- 返回 `false` 表示请求取消

### 11.6 回调执行线程

必须明确：

- `xllm_chat()` 的回调运行在调用线程
- `xllm_chat_async_thread()` 的回调运行在线程任务线程
- `xllm_chat_async_engine()` 的回调运行在 engine worker
- `xllm_chat_async_co()` 的回调运行在对应 scheduler owner thread

## 12. 请求对象与调用选项

### 12.1 `xllm_request`

`xllm_request` 负责描述“向模型请求什么”。

建议至少包含：

- `profile_id`
- `slot`
- `messages`
- `context_blocks`
- `tools`
- `tool_policy`
- `temperature`
- `top_p`
- `max_output_tokens`
- `stop[]`
- `seed`
- `response_format`
- `reasoning`
- `vendor_extra`

### 12.2 公共生成参数边界

公共参数只保留跨平台语义稳定的核心字段。

像这些参数优先进入公共模型：

- `temperature`
- `top_p`
- `max_output_tokens`
- `stop[]`
- `seed`
- `reasoning`
- `response_format`

以下容易漂移的参数可先走扩展口：

- `presence_penalty`
- `frequency_penalty`
- `verbosity`
- provider beta 参数

### 12.3 `xllm_call_options`

`xllm_call_options` 负责描述“怎么调用”。

建议至少包含：

- `stream_mode`
- `timeout_ms`
- `cancel_token`
- `on_event`
- `userdata`
- `artifact_policy`
- `artifact_sink`
- `max_retries`
- `retry_backoff_base_ms`
- `retry_backoff_max_ms`
- `retry_jitter`
- `best_effort_structured_output`
- `local_file_policy`

默认规则：

- `best_effort_structured_output` 默认关闭
- `local_file_policy` 默认 `AUTO`

### 12.4 流式模式

建议支持：

- `AUTO`
- `OFF`
- `PREFER`
- `REQUIRE`

### 12.5 参数归一化与 `effective_params`

用户请求参数不一定等于最终生效参数。

建议在请求发出前按以下顺序解析：

1. 库默认值
2. `profile.defaults`
3. `request` 显式参数
4. model / profile 参数约束归一化

参数约束建议支持：

- `UNSUPPORTED`
- `FIXED`
- `RANGE`
- `PASSTHROUGH`

这意味着某些模型可以：

- 不允许自定义 `temperature`
- 固定 `top_p`
- 强制裁剪 `max_output_tokens`

默认策略应是：

- 继续执行
- 但必须把最终 `effective_params` 暴露给宿主

## 13. 结构化输出、拒绝与安全过滤

### 13.1 结构化输出

`xllm` 应提供统一结构化输出抽象。

请求侧建议支持：

- `TEXT`
- `JSON`
- `JSON_SCHEMA`

响应侧建议：

- 结构化内容落在 `message.parts[]` 的 `json` part
- 同时提供 `xllm_response_get_json()` helper

### 13.2 严格模式与降级模式

默认策略是严格模式：

- 如果模型不支持原生 JSON / schema 输出，则直接报错

如果宿主显式开启：

- `best_effort_structured_output`

则 adapter 可以退化到文本约束解析。

### 13.3 拒绝与安全过滤

拒绝和安全过滤不是普通 transport error，也不能只靠 `finish_reason` 表示。

应作为独立终态建模。

建议 `xllm_response.status` 至少支持：

- `completed`
- `incomplete`
- `tool_call_required`
- `refused`
- `content_filtered`
- `cancelled`
- `errored`

### 13.4 partial output 规则

某些平台可能先流出一部分内容，最后才进入拒绝或安全过滤。

默认策略建议为：

- 保留 partial output 到本次 `xllm_response`
- 但整体 `status` 仍为 `refused` 或 `content_filtered`

## 14. `xllm_session` 与上下文管理

### 14.1 为什么 `xllm` 要支持 session

LLM 自身不会天然记住历史。

上下文的本质是“本轮真正送进模型窗口的内容”，通常包括：

- 系统提示词
- 近期对话
- 当前输入
- 工具定义
- 工具结果
- 检索结果
- 旧历史摘要

因此，`xllm` 需要支持无状态调用，也需要提供可选 session 增强层。

### 14.2 `session` 的职责

`xllm_session` 负责：

- 默认系统提示词继承
- 近期历史维护
- 活跃工具链维护
- 滚动摘要
- token 预算控制
- 自动 / 手动压缩
- 提交式写回

### 14.3 自动压缩

`session` 默认启用自动压缩。

无状态 API 不做任何隐式压缩。

自动压缩建议采用：

- 按轮数 + token 双阈值触发

关键参数包括：

- `enable_auto_compact`
- `compact_trigger_ratio`
- `compact_trigger_turns`
- `reserve_output_tokens`
- `keep_recent_turns`
- `keep_active_tool_chain`

### 14.4 自动压缩顺序

推荐压缩顺序如下：

1. 永远保留系统提示词
2. 永远保留当前输入
3. 优先保留最近若干轮完整历史
4. 保留未完成的工具调用链
5. 先做安全截断
6. 再把更旧历史压缩为 `session_summary`
7. 对低优先级上下文做裁剪或降级

### 14.5 多模态历史压缩

图片、文件、音频等大对象不应无限保留为原始内容。

规则建议为：

- 最近一轮或活跃关联资源可保留原始引用
- 更旧多模态输入应优先变为摘要、提取信息或资源引用
- `xllm_session` 不应为了压缩再次自动 OCR 或重解析文件

### 14.6 手动压缩

`session` 还应支持手动压缩，典型用途包括：

- 长会话主动瘦身
- 切换到更小模型前先压缩
- 持久化前先生成摘要
- 工具阶段结束后合并旧历史

建议支持：

- `TO_FIT_CURRENT_MODEL`
- `TO_TARGET_INPUT_TOKENS`
- `SUMMARIZE_OLDER_THAN_TURN`
- `TRUNCATE_ONLY`

### 14.7 摘要生成

摘要策略建议支持：

- 使用当前会话模型
- 使用独立 `summarizer_profile`

v1 默认：

- 使用当前会话模型
- 可单独配置 `summarizer_profile`
- 使用单条滚动摘要
- 采用增量更新

摘要失败默认回退到：

- `TRUNCATE`

### 14.8 `session_summary`

`session_summary` 应是正式上下文块，而不是隐藏私有字符串。

它的职责是承载：

- 旧历史中的稳定事实
- 长期有效的约束
- 未完成事项的摘要
- 工具链稳定状态的概括

### 14.9 提交式写回

`xllm_session` 不应在流式过程中把半成品直接写入正式历史。

建议采用提交式写回：

1. 本轮输入进入 pending turn
2. 流式输出进入 pending output
3. 请求成功完成后，再提交到正式历史
4. 请求失败或取消时，默认丢弃 pending output

### 14.10 导入 / 导出

`xllm_session` 应支持状态导入 / 导出，但不内建持久化后端。

建议：

- 支持 `xllm_session_export_state()`
- 支持 `xllm_session_import_state()`
- 默认只导出 committed state

### 14.11 失败边界

以下情况仍应直接报错：

- 当前输入本身就超过模型预算
- 系统提示词加当前输入仍无法放入窗口
- 活跃工具链无法安全裁剪
- 宿主强制保留的上下文超出预算

## 15. 工具调用循环

### 15.1 低层显式工具循环

低层 API 的默认语义应是显式工具循环。

也就是：

1. 宿主传入 `tools[]`
2. 模型输出 `tool_call`
3. 宿主执行工具
4. 宿主把结果作为 `tool` 消息回灌
5. 模型继续生成回复

### 15.2 高层自动工具循环

高层 `xllm` 对象应支持可选的自动工具循环。

如果宿主注册了工具执行器，则：

- `xllm_send()` / `xllm_send_async_*()` 可以在收到 `tool_call` 后自动继续

默认策略为：

- `AUTO_CONTINUE`

停止条件包括：

- 拿到最终回复
- 达到 `max_tool_rounds`
- 出现错误
- 被取消

### 15.3 工具执行器模型

建议同时支持：

- 同步工具执行器
- 异步工具执行器

规则如下：

- 同步发送优先调用同步执行器
- 异步发送优先调用异步执行器
- 若只提供同步执行器，异步路径可由 `xrt task` 包装执行

工具执行结果继续复用统一 `parts[]` 模型，而不是只允许纯文本。

## 16. 请求校验与能力过滤

### 16.1 请求前预校验是强制步骤

在发出网络请求前，必须完成标准预校验。

建议流程：

1. 扫描 `messages[].parts[]`
2. 推导本次请求所需能力集合
3. 根据内容自动选择 `text` 或 `multimodal`
4. 解析最终模型能力
5. 与 adapter 传输能力求交集
6. 校验 MIME、大小、数量、输出要求、工具策略

### 16.2 必须本地拦截的典型场景

以下场景必须在本地直接拦截：

- 文本模型收到图片输入
- 模型不支持文件输入却收到附件
- 请求要求 JSON 输出，但模型不支持结构化输出
- 请求传入 `tools[]`，但模型不支持工具调用
- 请求要求并行工具调用，但模型不支持
- 请求要求真实流式，但 adapter 或模型不支持

## 17. 取消、超时与重试

### 17.1 统一取消状态机

取消与超时必须是库级语义，而不是上游异常后的补丁。

统一取消来源包括：

- `timeout`
- `cancel_token`
- `xfuture` 取消
- event callback 主动中止

默认规则：

- 保留本次响应中的 partial output
- 但最终 `status` 为 `cancelled`
- `session` 不提交 pending output
- 自动工具循环立即停止

### 17.2 保守自动重试

`xllm` 可以支持保守自动重试，但不能对已经开始输出的请求做激进重放。

规则如下：

- 宿主可配置重试参数
- 只有在尚未收到任何 output event 前，才允许自动重试
- 一旦收到任意 output event，就视为请求已开始，不再自动重试

默认可自动重试的错误只应限于：

- `network`
- `timeout`
- `rate_limit`
- `upstream_5xx`
- 明确可重试的 overload / transient failure

以下情况不应自动重试：

- `auth`
- `invalid_request`
- `unsupported_capability`
- `model_not_found`
- 已开始输出的请求

## 18. 错误模型

### 18.1 标准错误码

建议至少保留以下错误码：

- `auth`
- `quota`
- `rate_limit`
- `timeout`
- `network`
- `cancelled`
- `invalid_request`
- `unsupported_capability`
- `unsupported_input_type`
- `unsupported_mime_type`
- `input_too_large`
- `too_many_input_parts`
- `missing_multimodal_model`
- `model_not_found`
- `upstream_4xx`
- `upstream_5xx`
- `parse_error`
- `internal_error`
- `session_context_overflow`
- `session_compact_failed`
- `session_summary_failed`
- `session_requires_model_limits`

### 18.2 错误详情

标准错误对象还应尽量携带：

- `http_status`
- `provider_code`
- `provider_message`
- `request_id`
- `message_index`
- `part_index`
- `required_capability`
- `selected_model`
- `mime_type`

## 19. 内存与线程模型

### 19.1 内存所有权

规则如下：

- 请求对象中的输入内存由宿主持有
- 调用期间必须保持有效
- `xllm_response*` 由库分配
- 调用方通过 `xllm_response_free()` 释放
- `xllm_event` 中的 delta / chunk / 临时字符串只在回调期间有效

### 19.2 线程安全

规则如下：

- `xllm_runtime` 应支持多请求并发
- 单次请求的可变状态必须完全隔离
- adapter 不得共享请求级可变数据，除非明确同步
- `xllm_session` 默认不是并发可写对象

## 20. adapter 边界与内部流水线

### 20.1 adapter 负责什么

adapter 负责：

1. 将标准请求映射到上游协议
2. 将上游增量块映射为标准事件
3. 将最终结果装配为标准响应
4. 将上游错误映射为标准错误

### 20.2 adapter 不负责什么

adapter 不负责：

- memory / RAG 检索
- 上下文策略
- 工具业务执行
- 会话持久化
- UI 输出

### 20.3 内部执行流水线

一次 chat 执行建议遵循以下流水线：

1. 读取 profile 与模型绑定
2. 解析最终能力模型
3. 归一化生成参数并得到 `effective_params`
4. 编译 `context_blocks` 为标准 `messages[]`
5. 校验输入能力、输出要求、工具策略、流式策略
6. 将标准请求交给 adapter
7. 将上游结果归一化为 `xllm_event`
8. 通过统一累积器组装 `xllm_response`
9. 返回最终结果或错误

`xllm_session_chat()` 在此之前再增加一层 session 前置流水线：

1. 读取 session 状态
2. 合并默认系统提示词、摘要、近期历史和本轮输入
3. 计算 token 预算
4. 必要时执行自动压缩
5. 生成最终无状态请求
6. 调用底层 chat
7. 将本轮输入 / 输出先放入 pending
8. 成功后提交到正式历史
9. 更新摘要或活跃工具链状态

## 21. `vendor_extra` 与 `raw`

“支持现代 LLM API 的所有能力”在工程上的真实含义不是“所有平台完全同构”，而是：

- 常见能力有统一模型
- 非统一能力仍可透传和保留

因此：

- `vendor_extra` 是请求侧逃生口
- `raw` 是响应侧保留与诊断字段

它们还可用于保留：

- provider 远端会话状态元数据
- provider 专有 thinking / safety / citation 细节
- provider 专有文件或 artifact 引用信息

但宿主不应把 `raw` 作为稳定业务逻辑依赖。

## 22. 开发与分发结构

### 22.1 开发目录布局

`xllm` 的开发方式参考 `xrt`：

- 根目录保留 `xllm.h` 与 `xllm.c` 作为公共入口
- `src/` 下按子库拆分内部实现
- 各子库只依赖 `xrt`

建议的内部子库至少包括：

- `src/xllm_base`
- `src/xllm_runtime`
- `src/xllm_request`
- `src/xllm_response`
- `src/xllm_session`
- `src/xllm_adapter`

开发期规则：

- `xllm.h` 是唯一公共头
- `xllm.c` 是公共编译入口
- `src/xllm_all.c` 作为内部聚合编译单元
- `src/*` 不直接面向宿主暴露

### 22.2 单头文件分发

`xllm` 应支持生成单头文件分发包，方便集成与分发。

但规则必须明确：

- 单头文件只聚合 `xllm` 自己的代码
- 不允许把 `xrt` 内联进生成结果
- 分发时必须和 `xrt` 一起提供

也就是说，生成出来的 `singlehead/xllm.h` 应继续保留：

- `#include "xrt.h"`

而不是把 `xrt.h` 展开进 `xllm.h`。

### 22.3 根入口与单头文件入口的关系

开发期：

- 根 `xllm.h` / `xllm.c` 面向源码构建

分发期：

- `singlehead/xllm.h` 面向便携分发

两者应共享同一套公共 API 语义。

后续若需要 header-only 风格分发，可继续沿用：

- `#define XLLM_IMPLEMENTATION`

模式，但无论如何都不应把 `xrt` 一并嵌入。

## 23. v1 范围与实施顺序

### 23.1 v1 范围

`xllm` v1 聚焦一个核心能力：

- `chat`

它应覆盖：

- 文本生成
- 多轮对话
- 系统提示词
- 图片输入
- 文件 / 附件输入
- 工具调用
- 结构化输出
- 思考过程
- 流式输出
- 会话级短期上下文管理

以下能力不在 v1 正式 API 范围内，但应预留扩展空间：

- embeddings
- rerank
- stt
- tts
- 图像生成
- 音频生成
- 视频生成
- realtime audio / video

### 23.2 建议实施顺序

建议按最小闭环推进：

1. 定义 `runtime / profile / request / response / event / error`
2. 完成 profile 注册与请求校验
3. 完成能力模型、模型绑定与 token 计数
4. 完成输入过滤、参数归一化与输出要求校验
5. 完成 OpenAI-compatible adapter
6. 完成 SSE / chunk 归一化与统一响应累积器
7. 完成高层 `xllm` 对象
8. 完成显式工具循环建模
9. 完成高层自动工具循环
10. 完成 `xllm_session`、自动 / 手动压缩与导入导出
11. 再补 Anthropic native 与 Ollama native adapter

## 24. 定稿结论

`xllm` v1 的最终定稿方向可以概括为：

- 纯库模式，无配置文件
- 以 `xrt` 为基础运行时
- 多实例 `runtime`
- profile 由宿主注册
- 模型能力采用“内建注册表 + 宿主覆盖”
- 输入采用“消息 + 内容分片 + 工具定义”模型
- 输出采用“`outputs[]` + 轻量便利视图”模型
- 流式与非流式共用一条内部装配路径
- 低层 API 无状态且显式
- 高层 `xllm` 提供最简单使用流
- `xllm_session` 提供短期上下文与压缩能力
- 低层显式工具循环，高层可选自动工具循环
- 结构化输出、拒绝 / 过滤终态、artifact 输出都是正式能力
- 模型可以强制覆盖用户生成参数，但必须暴露 `effective_params`

本文档应作为后续 `xllm.h` 与实现拆分的统一基线。
