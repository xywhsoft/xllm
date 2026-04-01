# xllm Memory 设计草案 v2

## 1. 文档目的

本文档用于定义 `xllm` 后续 `memory` 能力的默认设计方向。

它不是最终 ABI，也不是最终实现承诺。

本文档的目标是把当前已经明确的边界、可切换方案和默认工程判断固定下来，避免后续实现继续围绕过时前提摇摆。

本文档重点回答以下问题：

1. `core`、`session`、`memory` 三层如何分工
2. 为什么对外按应用边界拆分，对内按机制模块拆分
3. `memory` 的用途到底是什么
4. 为什么 `memory` 现在要支持多方案可切换，而不是只保留单一 embedding 主线
5. 无外部模型依赖方案、`ONNX Runtime + multilingual-e5-small` 方案、以及自定义方案分别如何定位
6. 默认实现顺序、依赖策略和版本边界是什么

## 2. 当前对齐结论

当前默认架构按应用边界分为 3 层：

- `xllm core`
- `xllm session`
- `xllm memory`

其中：

- `core` 负责统一多 provider / 多模型调用
- `session` 负责短期上下文和会话增强
- `memory` 负责长期记忆、知识块入库、切分、索引、检索与召回

同时，`memory` 内部按机制模块拆分为：

- `embed`
- `chunk`
- `lindex`
- `vindex`

这几个机制模块首先作为内部实现子模块存在，不默认视为与 `core` / `session` / `memory` 同级的对外一级产品库。

当前默认技术前提已经改为：

- 不再保留 `fastText` 路线
- `memory` 不再强制绑定单一 embedding 运行时
- `memory` 支持多方案可切换
- 多方案切换首先通过单一编译期模式宏完成裁剪
- 方案至少包括：
  - `builtin_sparse`
  - `onnx_e5`
  - `custom`
- `builtin_sparse` 是无外部模型依赖的纯代码方案
- `onnx_e5` 是外部依赖更重但检索质量更高的推荐方案
- `custom` 用于宿主接入自定义切分、向量化、索引或检索逻辑

这样拆分和收敛的原因是：

- 对外 API 应优先体现应用边界，而不是内部实现细节
- `memory` 的价值不应被单一 embedding 方案绑死
- 无外部依赖方案对 bootstrap、离线部署、极简发行包和可移植性都很重要
- `ONNX Runtime + multilingual-e5-small` 仍然是高质量语义检索的重要主线
- 通过 profile / scheme 隔离，可以在不破坏上层 API 的前提下切换实现
- 通过单一模式宏裁剪，可以避免未选方案的实现代码被一并编入 `xllm-memory`

## 3. `memory` 的用途

`memory` 是 `xllm` 中负责长期记忆和知识检索的层。

它不负责 provider 协议适配，也不负责短期会话历史维护；它负责把值得长期保留的内容转成可索引、可召回、可重新拼装为上下文块的长期资产。

一句话概括：

- `memory` 是“长期记忆 / 知识入库 + 检索召回”的编排层

它负责的不是简单保存聊天日志，而是：

- 从文档、文件、对话事件、业务状态中提取可持久化内容
- 把内容切分成可索引的 chunk
- 根据选定方案执行 lexical 索引、向量化、向量索引或混合检索准备
- 在查询时执行召回、过滤、去重、融合和上下文重组

## 4. 分层与边界

### 4.1 `xllm core`

职责：

- 统一模型调用 API
- 统一 request / response / stream / tool / error 语义
- 统一 provider adapter 与 profile
- 提供低层无状态 API

不负责：

- 长期记忆
- 知识索引
- 文本切分
- memory 检索

### 4.2 `xllm session`

职责：

- 短期上下文管理
- 近期历史维护
- 自动 / 手动压缩
- 滚动摘要
- pending / commit 写回

不负责：

- 长期 memory 持久化
- knowledge base 入库
- memory 检索索引

默认边界：

- `session` 不硬依赖 `memory`
- `session` 如需使用 `memory`，优先通过宿主编排或单独 bridge 层接入，而不是直接把 `memory` 逻辑编进 `session`

### 4.3 `xllm memory`

职责：

- 长期记忆抽取
- 长期记忆存储
- 文档 knowledge chunk 入库
- 文本切分
- 词法索引
- 向量化
- 向量索引
- 检索与召回
- 结果转上下文块

不负责：

- provider 协议适配
- 底层网络请求
- `session` 的短期历史维护

### 4.4 对外边界与对内边界

对外按应用边界拆：

- `core`
- `session`
- `memory`

对内按机制模块拆：

- `embed`
- `chunk`
- `lindex`
- `vindex`

默认规则：

- 一级边界服务于用户理解和产品演进
- 机制模块服务于实现复用和后续优化
- 机制模块默认先私有实现，是否独立公开，等 API 稳定后再决定

## 5. 方案总览

当前 `memory` 不再只有单一路线，而是支持多方案可切换。

默认支持的方案如下：

### 5.1 `builtin_sparse`

定位：

- 无外部模型依赖
- 无 ONNX 运行时依赖
- 纯代码实现
- 工程简单、可解释、可移植

默认组成：

- `rule_chunker`
- `char_ngram + BM25` 词法检索
- 短语匹配
- 元数据加权
- 邻接 chunk 扩展

优点：

- 易部署
- 对路径、实体名、编号、代码符号、标签类查询很稳
- 适合作为 fallback、offline mode、bootstrap mode

局限：

- 语义泛化弱于 dense embedding
- 对改写问法、模糊描述、跨语言召回不如 `onnx_e5`

### 5.2 `onnx_e5`

定位：

- 基于 `ONNX Runtime`
- 使用 `multilingual-e5-small`
- 外部依赖更重
- 检索质量更高

默认组成：

- `rule_chunker + semantic_boundary`
- `query embedding / document embedding`
- `flat` 向量检索
- 后续可升级到 `HNSW`
- 可选 sparse 混合召回

优点：

- 更强的语义泛化
- 对多语、同义改写、模糊表达更稳
- 更适合作为长期高质量默认方案

局限：

- 需要 runtime、模型工件、tokenizer / profile 管理
- 资源占用和工程复杂度更高

### 5.3 `custom`

定位：

- 由宿主提供自定义切分、向量化、索引或检索能力
- `xllm memory` 只负责统一编排、生命周期和结果契约

适用场景：

- 宿主已有既有检索引擎
- 需要特殊领域 embedding
- 需要接入外部向量数据库或自研索引

默认规则：

- `custom` 不是匿名逃生口
- 必须有明确 `profile_id`
- 必须提供版本边界与元数据契约

## 6. 方案选择原则

`memory` 的切换单位不是“随便挑一个函数”，而是“明确的 profile / scheme”。

但这里要区分两层：

1. 编译期方案裁剪
2. 运行期 profile 选择

默认原则是：

- 先用单一模式宏决定当前构建产物包含哪一类方案集合
- 再在“已编译入”的方案集合中做运行期 profile 选择

也就是说，运行期可切换不等于所有方案都必须一起编译进库。

### 6.1 编译期宏裁剪

建议只保留一个主宏：

- `XLLM_MEMORY_SCHEME_MODE`

建议提供四个宏定义值：

- `XLLM_MEMORY_SCHEME_MODE_ONNX_E5`
- `XLLM_MEMORY_SCHEME_MODE_BUILTIN_SPARSE`
- `XLLM_MEMORY_SCHEME_MODE_CUSTOM`
- `XLLM_MEMORY_SCHEME_MODE_ALL`

默认语义：

- `XLLM_MEMORY_SCHEME_MODE_ONNX_E5`：仅编译 `onnx_e5`
- `XLLM_MEMORY_SCHEME_MODE_BUILTIN_SPARSE`：仅编译 `builtin_sparse`
- `XLLM_MEMORY_SCHEME_MODE_CUSTOM`：仅编译 `custom`
- `XLLM_MEMORY_SCHEME_MODE_ALL`：三种方案全部编译入，并允许运行期切换

按你当前的约束，编译期不提供“两两组合”模式。

推荐依赖关系：

- `XLLM_MEMORY_SCHEME_MODE_BUILTIN_SPARSE` 时，编译 `rule_chunker` 与 `lindex`
- `XLLM_MEMORY_SCHEME_MODE_ONNX_E5` 时，编译 `embed`、`vindex` 以及 ONNX 相关 glue
- `XLLM_MEMORY_SCHEME_MODE_CUSTOM` 时，只编译自定义方案桥接层与能力注册逻辑
- `XLLM_MEMORY_SCHEME_MODE_ALL` 时，三类方案全部编译入，并由 registry 暴露运行期可选集

默认不采用：

- 仅靠运行期 `if/else` 屏蔽未使用方案
- 把所有方案都编进来，再靠配置决定是否调用

这样做的目标是：

- 减少库体积
- 避免无关依赖进入最终产物
- 让 `xllm-memory` 可以按发行目标做轻量裁剪

### 6.2 运行期 profile 选择

运行期 profile 选择仍然保留，但只允许在“已编译入”的方案中选择。

例如：

- `XLLM_MEMORY_SCHEME_MODE_BUILTIN_SPARSE` 时，运行期只能选择 `builtin_sparse.*`
- `XLLM_MEMORY_SCHEME_MODE_ONNX_E5` 时，运行期只能选择 `onnx_e5.*`
- `XLLM_MEMORY_SCHEME_MODE_CUSTOM` 时，运行期只能选择 `custom.*`
- `XLLM_MEMORY_SCHEME_MODE_ALL` 时，运行期可以在三类 profile 之间切换
- 非 `ALL` 模式收到其他方案的 profile 时，应明确报 `unsupported profile`

推荐至少区分以下层次：

- `chunk_profile`
- `retrieval_profile`
- `embed_profile`
- `index_profile`

同时对上层暴露一个统一的：

- `memory_profile`

`memory_profile` 用于表达一套完整可运行方案。

例如：

- `builtin_sparse.v1`
- `onnx_e5.v1`
- `custom.my_company_foo.v3`

默认规则：

- 宿主优先显式选择 profile
- 如果提供 `auto`，则 `auto` 只在创建时解析成具体 profile
- 已落库数据必须记住解析后的 concrete profile，而不是长期保存成模糊的 `auto`
- `auto` 也只能在当前编译产物已启用的方案集合中解析

这样做是为了避免：

- 今天用 sparse 写入、明天用 E5 查询却不自知
- profile 升级后把不同语义空间的数据混在同一索引里
- 自定义实现缺少版本边界
- 轻量构建被未启用方案的实现和依赖污染

## 7. 内部机制模块

### 7.1 `embed`

定位：

- 可选的文本编码抽象层

职责：

- 加载 embedding runtime 与模型工件
- 执行 `query` / `document` 编码
- 封装任务前缀、tokenization、pooling、normalize 等 profile
- 暴露模型元数据
- 管理 embedding cache

不直接负责：

- chunk 逻辑
- lexical 检索
- vector 索引
- memory 业务语义

默认规则：

- `builtin_sparse` 可以完全不使用 `embed`
- `onnx_e5` 必须通过 `embed` 统一封装
- `custom` 可通过自定义 `embed` 接口接入，也可声明“不使用向量化”

### 7.2 `chunk`

定位：

- 文本切分引擎

职责：

- 结构 atom 化
- 识别硬边界
- 规则断句
- 长度预算装箱
- 可选局部语义断点评分
- 输出 chunk 与 chunk 元数据

默认规则：

- `builtin_sparse` 使用 `rule_chunker`
- `onnx_e5` 默认使用 `rule_chunker + semantic_boundary`
- `custom` 可替换为宿主自定义 chunker

### 7.3 `lindex`

定位：

- 词法索引与词法检索层

职责：

- postings 构建
- `BM25` 或等价 sparse 打分
- 短语匹配
- metadata filter / boost
- lexical top-k 召回

默认规则：

- `builtin_sparse` 必须依赖 `lindex`
- `onnx_e5` 可选依赖 `lindex` 做 hybrid
- `custom` 可自行决定是否启用

### 7.4 `vindex`

定位：

- 向量索引与近邻检索层

职责：

- vector add / remove / update
- `flat` 检索
- 后续 `HNSW` 检索
- 向量版本校验
- 距离度量统一

默认规则：

- `builtin_sparse` 可以完全不使用 `vindex`
- `onnx_e5` 依赖 `vindex`
- `custom` 可接入自定义向量索引或完全跳过

### 7.5 `memory`

定位：

- 上层业务编排层

职责：

- 编排 `embed`、`chunk`、`lindex`、`vindex`
- 定义 memory record 与 knowledge record
- 定义写入、更新、召回和重建流程
- 向上提供统一的长期记忆 / 知识检索 API

## 8. 默认依赖关系

默认依赖如下：

- `core` 无 memory 依赖
- `session` 依赖 `core`
- `memory` 依赖 `core`
- `memory` 内部可依赖 `embed` / `chunk` / `lindex` / `vindex`
- `session` 不反向依赖 `memory`

编译期默认还应满足：

- `XLLM_MEMORY_SCHEME_MODE_BUILTIN_SPARSE` 时，不编译 `onnx_e5`、`custom` 及其依赖
- `XLLM_MEMORY_SCHEME_MODE_ONNX_E5` 时，不编译 `builtin_sparse`、`custom` 及其依赖
- `XLLM_MEMORY_SCHEME_MODE_CUSTOM` 时，不编译 `builtin_sparse`、`onnx_e5` 及其依赖
- `XLLM_MEMORY_SCHEME_MODE_ALL` 时，编译全部方案与对应 registry 条目

推荐数据流如下：

1. 宿主程序从 `session` 或业务事件中拿到可持久化素材
2. 宿主程序选择 `memory_profile`
3. 宿主程序调用 `memory` 写入
4. `memory` 在内部完成抽取、切分、索引构建和可选向量化
5. 宿主程序在需要时调用 `memory` 检索
6. 检索结果再转换为 `core` 可消费的上下文块

默认不采用：

- `session` 自动直接写 `memory`
- `memory` 自动篡改 `session` 历史
- 在未显式选择策略时进行静默跨方案回退

## 9. 术语定义

### 9.1 atom

切分的最小结构单元。

默认 atom 可以是：

- 标题
- 段落
- 列表项
- 引文块
- 代码块
- 表格块
- 聊天 turn
- 句子

### 9.2 chunk

用于索引、召回和上下文拼装的最终文本块。

chunk 通常由一个或多个 atom 组成。

### 9.3 memory record

长期记忆中的结构化记录。

默认可分为：

- `fact`
- `preference`
- `task`
- `tool_state`
- `knowledge_chunk`

### 9.4 knowledge record

来源于文档、文件、笔记、网页等知识源的 chunk 记录。

### 9.5 memory profile

一套完整可运行的 `memory` 方案标识。

它至少决定：

- chunking 方案
- retrieval 方案
- 是否使用 embedding
- 索引类型
- 版本边界

### 9.6 embed profile

具体负责文本编码的配置标识。

它至少决定：

- runtime id
- model id
- tokenizer
- pooling
- normalize
- 版本号

## 10. `builtin_sparse` 设计

### 10.1 目标

`builtin_sparse` 的目标不是替代高质量语义 embedding，而是提供一条：

- 无外部模型依赖
- 无 ONNX 依赖
- 纯代码可实现
- 在大量工程查询上依然足够好用

的 memory 路线。

### 10.2 chunking

默认采用 `rule_chunker`：

1. 先按结构切 atom
2. 再按句子边界切
3. 再按长度预算装箱
4. 保留少量 overlap

优先考虑的硬边界：

- 标题切换
- 段落边界
- 列表项边界
- 代码块边界
- speaker 切换
- tool call / tool result 边界

### 10.3 retrieval

默认采用：

- 字符 `bigram / trigram`
- `BM25` 或等价 sparse 打分
- 短语匹配
- 标题、标签、来源、时间等 metadata boost
- 邻接 chunk 扩展

推荐查询流程：

1. 归一化 query
2. 构造 n-gram term
3. 执行 lexical top-k
4. 应用 metadata 过滤与加权
5. 做去重与邻接扩展
6. 产出最终召回结果

### 10.4 适用范围

比较适合：

- durable facts
- preference
- task
- tool state
- 路径、编号、实体名、配置名、错误码
- 结构化文档块

不擅长：

- 强语义改写
- 模糊表达
- 跨语言召回

## 11. `onnx_e5` 设计

### 11.1 目标

`onnx_e5` 是当前推荐的高质量语义检索方案。

默认使用：

- `ONNX Runtime`
- `multilingual-e5-small`

### 11.2 Windows 默认运行时与模型工件

Windows 当前默认运行时工件：

- `dev/minionnx/build/onnxruntime.dll`

当前模型工件基线：

- `dev/minionnx/build/multilingual-e5-small/model.onnx`
- `dev/minionnx/build/multilingual-e5-small/ort/model.ort`
- `dev/minionnx/build/multilingual-e5-small-ort/model.ort`

默认原则：

- `memory` 不依赖系统全局安装的 ONNX Runtime
- runtime 和模型工件由项目显式管理
- Windows 上优先使用项目内已编译的 mini runtime

### 11.3 chunking

默认采用：

- `rule_chunker + semantic_boundary`

其中：

- 结构和规则边界负责主切分
- `multilingual-e5-small` 只负责局部相邻窗口的语义断点评分
- 不做全局两两比较

### 11.4 retrieval

默认采用：

- `query embedding`
- `document embedding`
- `flat` 向量检索
- 后续升级到 `HNSW`

可选增强：

- lexical 混合召回

### 11.5 profile 约束

`multilingual-e5-small` 的编码不仅是“把文本送进模型”，还包含 profile。

默认 profile 至少要定义：

- tokenizer 资源位置
- 最大输入长度
- `query` / `document` 的任务映射
- pooling 方式
- normalize 方式
- 版本号

默认规则：

- tokenizer 不是宿主随意替换的外部细节，而是 `embed_profile` 的一部分
- 相同文本在不同 task、不同 profile、不同版本下生成的向量默认不可混用

## 12. `custom` 设计

### 12.1 目标

`custom` 用来容纳宿主自定义方案，但仍然要落在统一的 `memory` 契约里。

### 12.2 允许自定义的层次

宿主可以自定义：

- chunker
- embedder
- lexical retriever
- vector retriever
- rank fusion
- record 抽取逻辑

### 12.3 最低契约

自定义方案至少要明确：

- `profile_id`
- `profile_version`
- chunk 元数据口径
- 召回结果分数语义
- 是否可持久化复用
- 是否允许与其他 profile 共库

默认规则：

- `custom` 结果必须可追踪
- 不能把“任意回调”伪装成无版本边界的数据

## 13. chunking 默认策略

### 13.1 总体策略

默认不采用纯固定长度切分，也不采用纯 embedding 全局搜索切分。

默认采用分层策略：

1. 结构切 atom
2. 识别硬边界
3. 规则断句
4. 可选局部语义断点
5. 按预算装箱
6. 输出 chunk 与元数据

### 13.2 预算配置

chunking 配置建议至少包含：

- `min_tokens_or_chars`
- `target_tokens_or_chars`
- `max_tokens_or_chars`
- `overlap_tokens_or_chars`

说明：

- `builtin_sparse` 可以按字符预算为主
- `onnx_e5` 推荐按 token budget 为主
- 对上层 API 应允许同时表达这两种预算口径

### 13.3 输出元数据

每个 chunk 默认应保留：

- `doc_id`
- `chunk_id`
- `byte_start`
- `byte_end`
- `section_path`
- `prev_chunk_id`
- `next_chunk_id`
- `content_hash`
- `chunk_profile_id`

## 14. 检索默认策略

### 14.1 统一召回抽象

对上层来说，`memory` 暴露统一检索接口。

对内来说，召回可以来自：

- lexical
- vector
- hybrid
- custom

### 14.2 统一召回流程

推荐流程如下：

1. 归一化 query
2. 根据 `memory_profile` 决定是否生成 query embedding
3. 执行 lexical 和 / 或 vector top-k
4. 合并、去重、过滤
5. 应用 metadata boost
6. 可选做邻接 chunk 扩展
7. 输出 `memory_hit`

### 14.3 hybrid 原则

即使当前先分别实现 `builtin_sparse` 和 `onnx_e5`，接口也应允许后续升级到 hybrid。

原因：

- 实体名、路径、编号、代码符号适合 lexical
- 改写问法、模糊表达、多语召回适合 vector
- 实际产品里两者常常互补

默认判断：

- `v1` 可先支持“单一路线 + 可切换”
- `v2` 再把 hybrid 收敛成正式 profile

## 15. 索引与版本边界

### 15.1 索引类型

默认要区分：

- lexical index
- vector index

不同索引的可用性取决于 profile。

### 15.2 版本元数据

无论是否使用向量，每条记录都建议携带以下元数据：

- `memory_profile_id`
- `memory_profile_version`
- `chunk_profile_id`
- `retrieval_profile_id`
- `created_at`
- `content_hash`

如果使用向量，再额外携带：

- `runtime_id`
- `model_id`
- `dim`
- `distance_metric`
- `pooling_mode`
- `embed_profile_version`

### 15.3 默认规则

- 不同 `memory_profile` 生成的数据默认不可隐式混用
- 只要 profile 变化，就要重新评估是否需要重建索引
- `auto` 不是持久化身份
- 已落库数据必须记录 concrete profile

## 16. memory 默认职责

### 16.1 knowledge 与 memory 的区别

`knowledge`：

- 面向外部文档和资料
- 重点是结构保真和检索质量

`memory`：

- 面向对话、行为、偏好、事实和任务状态
- 重点是持久化价值和召回实用性

默认结论：

- knowledge 与 memory 共用 `chunk` / `lindex` / `vindex` 等机制能力
- knowledge 与 memory 不共用完全相同的抽取策略

### 16.2 默认写入管线

文档写入：

1. 解析原文
2. 切 atom
3. 装箱成 chunk
4. 根据 profile 生成 lexical index 项和 / 或 document embedding
5. 写入索引和元数据存储

会话记忆写入：

1. 从会话或业务事件提取候选素材
2. 抽取 durable fact / preference / task / tool state
3. 规范化并去重
4. 根据 profile 生成 lexical index 项和 / 或 document embedding
5. 写入索引和元数据存储

默认不采用：

- 直接把整段聊天原文无差别写入长期 memory

### 16.3 默认召回管线

1. 根据 `memory_profile` 规范化 query
2. 可选生成 query embedding
3. 执行 lexical 和 / 或 vector 检索
4. 合并、去重、过滤
5. 转为 `core` 可消费的上下文块

## 17. 默认实现顺序

### 17.1 Phase 1: `builtin_sparse` 闭环

目标：

- `rule_chunker` 跑通
- `lindex` 跑通
- 文档和 memory 写入 / 查询闭环跑通

交付：

- 无外部模型依赖的可用 baseline

### 17.2 Phase 2: `onnx_e5` 闭环

目标：

- `ONNX Runtime` 装载跑通
- `multilingual-e5-small` profile 跑通
- `vindex flat` 跑通

交付：

- 高质量向量检索闭环

### 17.3 Phase 3: profile 固化与工程化

目标：

- 固化 `memory_profile`
- 固化 `embed_profile`
- 完善 metadata
- 完善 cache
- 明确模型工件装载策略

### 17.4 Phase 4: hybrid 与质量升级

目标：

- lexical + vector 融合召回
- 增强 chunk profile
- 做 retrieval quality benchmark

### 17.5 Phase 5: memory 抽取与 session 协同

目标：

- 区分 knowledge ingestion 与 conversation memory ingestion
- 加入去重、更新、过期和优先级策略
- 明确 `session` 与 `memory` 的集成接口

## 18. 默认代码组织

当前默认目录方案：

- `src/xllm_embed`
- `src/xllm_chunk`
- `src/xllm_lindex`
- `src/xllm_vindex`
- `src/xllm_memory`

建议按方案拆分 translation unit：

- `src/xllm_memory/xllm_memory_scheme_builtin_sparse.c`
- `src/xllm_memory/xllm_memory_scheme_onnx_e5.c`
- `src/xllm_memory/xllm_memory_scheme_custom.c`
- `src/xllm_memory/xllm_memory_scheme_registry.c`

建议的宏使用方式：

- 用 `XLLM_MEMORY_SCHEME_MODE` 决定哪些源文件参与编译
- 用中心 registry 做能力注册
- 避免在核心业务文件中散布大面积 `#if / #else`

推荐的 registry 规则：

- 单方案模式只注册唯一方案
- `ALL` 模式注册三类方案
- `xllm_memory_create()` 通过 registry 解析 `memory_profile`
- 若 profile 对应方案未注册，则立即返回明确错误

Windows 运行时与模型工件当前默认位于：

- `dev/minionnx/build/onnxruntime.dll`
- `dev/minionnx/build/multilingual-e5-small`
- `dev/minionnx/build/multilingual-e5-small-ort`

默认解释：

- `src/*` 是实现组织
- `dev/minionnx/build/*` 是当前工程工件组织
- 这不等于这些模块或工件必须立刻作为对外一级库或最终发行目录发布

## 19. 默认评估指标

### 19.1 `builtin_sparse`

- 写入延迟
- 查询延迟
- postings 大小
- 索引构建时间
- recall@k
- MRR

### 19.2 `onnx_e5`

- runtime 装载成功率
- 模型装载成功率
- 单条文本延迟
- 批量吞吐
- 常驻内存
- 模型工件大小
- runtime 库大小
- recall@k
- MRR
- nDCG

### 19.3 chunking

- chunk 长度分布
- 结构边界保持率
- 断点合理性
- 重叠率

### 19.4 memory

- 重复写入率
- 过时记忆比例
- 召回命中率
- 上下文污染率

### 19.5 benchmark 记录口径

每次 benchmark 默认至少记录：

- 硬件
- 操作系统
- 编译器与编译选项
- memory profile
- retrieval profile
- embed profile
- 模型工件大小
- runtime 库大小
- 单条文本平均延迟
- batch 延迟
- 峰值内存
- 常驻内存
- 输入文本长度分布

默认不接受只报告单一“感觉很快”或“感觉很慢”的结论。

## 20. 当前未决事项

以下内容当前先给出缺省方向，但仍需继续收敛：

### 20.1 `auto` 选择策略

待明确：

- 是否默认优先 `onnx_e5`
- runtime 缺失时是否允许自动降级到 `builtin_sparse`

建议缺省：

- 库内部不做静默降级
- 只有显式选择 `auto` 时才允许解析

### 20.2 lexical index 实现

待明确：

- 完全自研 postings
- 基于 `sqlite3` 存储 postings
- 是否接入 `FTS5`

建议缺省：

- 检索逻辑不绑定外部扩展
- 存储层可先使用项目已依赖的 `sqlite3`

### 20.3 tokenizer 与模型工件打包

待明确：

- tokenizer 资源放在何处
- 是否随模型工件一并分发
- 不同平台如何保证 tokenizer 与 profile 一致

建议缺省：

- tokenizer 视为 `embed_profile` 的组成部分
- 在 `embed` 层统一加载

### 20.4 hybrid 融合公式

待明确：

- lexical 与 vector 的 score normalize 方式
- rank fusion 公式

建议缺省：

- `v1` 先不强绑
- `v2` 再固化统一 fusion 方案

## 21. 当前默认决策清单

当前默认方案总结如下：

- 顶层按应用边界拆为 `core` / `session` / `memory`
- `embed` / `chunk` / `lindex` / `vindex` 先作为内部机制模块存在
- `session` 不直接硬依赖 `memory`
- `fastText` 路线不再保留
- `memory` 支持多方案可切换
- 多方案切换分为“单一模式宏裁剪 + 运行期 profile 选择”两层
- 编译期只保留一个主宏：`XLLM_MEMORY_SCHEME_MODE`
- 该宏只允许四种值：`ONNX_E5`、`BUILTIN_SPARSE`、`CUSTOM`、`ALL`
- `builtin_sparse` 是无外部模型依赖方案
- `onnx_e5` 是高质量推荐方案
- `custom` 用于宿主接入自定义实现
- `builtin_sparse` 默认采用 `rule_chunker + char_ngram + BM25`
- `onnx_e5` 默认采用 `ONNX Runtime + multilingual-e5-small`
- Windows 默认 runtime 工件为 `dev/minionnx/build/onnxruntime.dll`
- 未启用方案的实现代码和依赖不应被编入最终 `xllm-memory`
- 不同 profile 的数据默认不隐式混用
- long-term memory 不直接保存整段原始聊天

## 22. 后续讨论清单

后续几轮讨论建议按以下顺序收敛：

1. `memory_profile` 最小 C API
2. `builtin_sparse` 的最小检索接口与打分公式
3. `rule_chunker` 的配置结构
4. `onnx_e5` 的 `embed_profile`
5. `vindex` 最小索引接口
6. hybrid 的 rank fusion 方案
7. `session` 与 `memory` 的集成方式

## 23. 结论

当前建议不是把所有能力都并入现有 `core` 或 `session`，也不是再次退回到单一 embedding 主线。

当前默认路径是：

- 对外坚持应用边界
- 对内提前做好机制解耦
- 让 `memory` 同时支持无依赖 baseline、高质量 `ONNX E5` 路线和自定义路线
- 用 `memory_profile` 明确方案选择和版本边界
- 先把多方案可切换能力做稳，再逐步补足 hybrid、抽取和协同能力

这条路线的目标不是一次性设计到终局，而是在不背历史包袱的前提下，让后续实现可以稳定推进。
