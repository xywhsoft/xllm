# xllm Memory 设计草案 v1

## 1. 文档目的

本文档用于定义 `xllm` 后续 `memory` 能力的默认实现基线。

它不是最终 ABI，也不是最终实现承诺。

本文档的目标是把当前已经明确的技术方向固定下来，避免后续实现继续围绕过时前提摇摆。

本文档重点回答以下问题：

1. `core`、`session`、`memory` 三层如何分工
2. 为什么对外按应用边界拆分，对内按机制模块拆分
3. `memory` 在系统中的职责到底是什么
4. 为什么当前只保留 `ONNX Runtime` 一条 embedding 主线
5. `multilingual-e5-small` 如何同时服务于文本切分和检索
6. 当前默认落地方案是什么，哪些事项仍待继续收敛

## 2. 当前对齐结论

当前默认架构按应用边界分为 3 层：

- `xllm core`
- `xllm session`
- `xllm memory`

其中：

- `core` 负责统一多 provider / 多模型调用
- `session` 负责短期上下文和会话增强
- `memory` 负责长期记忆、知识块入库、向量化、向量检索与召回

同时，`memory` 内部按机制模块拆分为：

- `embed`
- `chunk`
- `vindex`

这几个机制模块首先作为内部实现子模块存在，不默认视为与 `core` / `session` / `memory` 同级的对外一级产品库。

当前默认技术前提已经改为：

- 不再保留 `fastText` 路线
- `ONNX Runtime` 是当前唯一 embedding 运行时
- `multilingual-e5-small` 是当前唯一默认 embedding 模型
- 同一套模型同时用于统一向量化和文本分段中的语义判断
- Windows 优先使用项目内已编译好的专用 mini runtime：
  `dev/minionnx/build/onnxruntime.dll`

这样拆分和收敛的原因是：

- 对外 API 应优先体现应用边界，而不是内部实现细节
- 对内实现仍然需要隔离向量化、切分和索引，避免后续形成耦合包袱
- embedding 运行时和默认模型当前已经收敛，不再需要围绕多 backend 做 `v1` 级别的摇摆设计
- 即使只保留一条 ONNX 主线，也仍应保留模块边界，方便后续独立优化 tokenizer、模型工件、索引和召回策略

## 3. 分层与边界

### 3.1 `xllm core`

职责：

- 统一模型调用 API
- 统一 request / response / stream / tool / error 语义
- 统一 provider adapter 与 profile
- 提供低层无状态 API

不负责：

- 长期记忆
- 向量检索
- 文本切分
- 文档入库

### 3.2 `xllm session`

职责：

- 短期上下文管理
- 近期历史维护
- 自动 / 手动压缩
- 滚动摘要
- pending / commit 写回

不负责：

- 长期 memory 持久化
- knowledge base 入库
- 向量索引

默认边界：

- `session` 不硬依赖 `memory`
- `session` 如需使用 memory，优先通过宿主编排或单独 bridge 层接入，而不是直接把 memory 逻辑编进 session

### 3.3 `xllm memory`

`memory` 是 `xllm` 中负责长期记忆和知识检索的层。

它不负责 provider 协议适配，也不负责短期会话历史维护；它负责把值得长期保留的内容转成可索引、可召回、可重新拼装为上下文块的长期资产。

职责：

- 长期记忆抽取
- 长期记忆存储
- 文档 knowledge chunk 入库
- 文本切分
- 向量化
- 向量索引
- 检索与召回
- memory / knowledge 检索结果转上下文块

不负责：

- provider 协议适配
- 底层网络请求
- `session` 的短期历史维护

### 3.4 对外边界与对内边界

对外按应用边界拆：

- `core`
- `session`
- `memory`

对内按机制模块拆：

- `embed`
- `chunk`
- `vindex`

默认规则：

- 一级边界服务于用户理解和产品演进
- 机制模块服务于实现复用和后续优化
- 机制模块默认先私有实现，是否独立公开，等 API 稳定后再决定

## 4. 内部机制模块

### 4.1 `embed`

定位：

- 基于 `ONNX Runtime` 的统一 embedding 抽象层

职责：

- 加载运行时与模型工件
- 执行文本向量化
- 区分 `query` / `document` 任务入口
- 封装任务前缀、tokenization、pooling、normalize 等模型 profile
- 暴露模型元数据
- 管理 embedding cache

不直接负责：

- chunk 逻辑
- 索引逻辑
- memory 业务语义

当前默认前提：

- `embed` 只实现 `ONNX Runtime` 路线
- 当前唯一默认模型为 `multilingual-e5-small`
- 接口保留任务区分，不是为了支持多个 backend，而是为了正确表达同一模型在不同任务下的编码语义

### 4.2 `chunk`

定位：

- 文本切分引擎

职责：

- 结构 atom 化
- 识别硬边界
- 计算局部语义断点
- 按 token budget 装箱
- 输出 chunk 与 chunk 元数据

不直接负责：

- 记忆是否值得保留
- 最终索引存储
- 最终召回排序

当前默认前提：

- `chunk` 的语义断点评分使用与检索同源的 `multilingual-e5-small` 向量空间
- 这样可以让切分边界和检索语义保持一致，减少“切分按一种语义、召回按另一种语义”的偏差

### 4.3 `vindex`

定位：

- 向量索引与近邻检索层

职责：

- vector add / remove / update
- flat 检索
- 后续 HNSW 检索
- 向量版本校验
- 距离度量统一

不直接负责：

- embedding 生成
- 文本切分
- memory 提取策略

### 4.4 `memory`

定位：

- 上层业务编排层

职责：

- 编排 `embed`、`chunk`、`vindex`
- 定义 memory record 与 knowledge record
- 定义写入、更新、召回和重建流程
- 向上提供友好的长期记忆 / 知识检索 API

## 5. 默认依赖关系

默认依赖如下：

- `core` 无 memory 依赖
- `session` 依赖 `core`
- `memory` 依赖 `core`
- `memory` 内部依赖 `embed` / `chunk` / `vindex`
- `session` 不反向依赖 `memory`

推荐数据流如下：

1. 宿主程序从 `session` 或业务事件中拿到可持久化素材
2. 宿主程序调用 `memory` 写入
3. `memory` 在内部完成抽取、切分、向量化和索引
4. 宿主程序在需要时调用 `memory` 检索
5. 检索结果再转换为 `core` 可消费的上下文块

默认不采用：

- `session` 自动直接写 memory
- `memory` 自动篡改 `session` 历史

这样做的原因是先避免短期上下文与长期持久化耦合过深。

## 6. 术语定义

### 6.1 atom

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

### 6.2 chunk

用于索引、召回和上下文拼装的最终文本块。

chunk 通常由一个或多个 atom 组成。

### 6.3 memory record

长期记忆中的结构化记录。

默认可分为：

- `fact`
- `preference`
- `task`
- `tool_state`
- `knowledge_chunk`

### 6.4 knowledge record

来源于文档、文件、笔记、网页等知识源的 chunk 记录。

### 6.5 embedding runtime

具体负责执行向量化推理的运行时。

当前默认且唯一实现为：

- `ONNX Runtime`

### 6.6 embedding model

具体负责把文本映射到统一向量空间的模型。

当前默认且唯一实现为：

- `multilingual-e5-small`

## 7. 默认技术路线

### 7.1 embedding 默认路线

默认采取“单运行时、单模型、单主线”：

- `ONNX Runtime` 是当前唯一 embedding 运行时
- `multilingual-e5-small` 是当前唯一默认 embedding 模型

原因：

- 当前项目已经具备可用的 Windows 专用 mini runtime
- 本地模型工件已经准备到位
- 单主线可以显著降低模型管理、缓存策略、索引版本和 benchmark 解释复杂度
- `multilingual-e5-small` 同时覆盖中文与英文及常见多语场景，适合作为统一语义空间基线

### 7.2 统一模型策略

默认方案：

- 文档切分中的语义判断与检索向量化共用 `multilingual-e5-small`

原因：

- 保持 chunking 与 retrieval 的语义一致性
- 避免维护两套 tokenizer、两套模型 profile、两套路由逻辑
- 先用单一语义空间做稳闭环，再决定是否值得拆成专用切分模型或专用检索模型

### 7.3 query / document 语义分离

即使当前只使用一套模型，接口仍应保留：

- `document embedding`
- `query embedding`

这是为了支持：

- 任务前缀差异
- pooling 或 normalize 规则差异
- 未来在不破坏接口的前提下对 query / document 采用不同 profile

默认理解是：

- 同一模型不等于同一任务语义
- `embed` 层负责把 task 差异封装掉，而不是把差异泄露到 `memory` 上层

### 7.4 运行时与模型工件

Windows 当前默认运行时工件：

- `dev/minionnx/build/onnxruntime.dll`

当前模型工件基线：

- `dev/minionnx/build/multilingual-e5-small/model.onnx`
- `dev/minionnx/build/multilingual-e5-small/ort/model.ort`
- `dev/minionnx/build/multilingual-e5-small-ort/model.ort`

默认原则：

- `memory` 不依赖系统全局安装的 ONNX Runtime
- 运行时和模型工件由项目显式管理
- Windows 上优先使用项目内已编译的 mini runtime
- 模型装载优先级可由 profile 决定，但对上层只暴露统一的 `multilingual-e5-small` 语义身份

### 7.5 tokenizer 与 profile

`multilingual-e5-small` 的编码不仅是“把文本送进模型”，还包含模型 profile。

默认 profile 至少要定义：

- tokenizer 资源位置
- 最大输入长度
- `query` / `document` 的任务映射
- pooling 方式
- normalize 方式
- 版本号

默认规则：

- tokenizer 不是宿主随意替换的外部细节，而是 embedding profile 的一部分
- 相同文本在不同 task、不同 profile、不同版本下生成的向量默认不可混用

### 7.6 当前工程判断

当前默认判断如下：

- 先把 `multilingual-e5-small` 作为唯一稳定基线，不再预留 `v1` 的 `fastText` 分支
- 只要模型 profile、tokenizer 或 pooling 发生变化，就视为向量版本变化
- 模型升级的代价默认通过重建索引承担，而不是尝试混用历史向量
- 如果 ONNX runtime 或模型工件缺失，`memory` 功能应明确报错，而不是回退到另一套 embedding 实现

## 8. embedding 抽象原则

### 8.1 统一封装

所有 embedding 调用都必须经过统一的 `embed` 抽象层。

上层模块不能直接持有 `ONNX Runtime` session，也不能直接依赖具体模型文件路径。

### 8.2 单主线但保留版本边界

虽然当前只有一套运行时和一套默认模型，但每条向量仍必须带以下元数据：

- `runtime_id`
- `model_id`
- `dim`
- `distance_metric`
- `pooling_mode`
- `version`

默认规则：

- 当前可以把 runtime 选择逻辑简化掉
- 但不能把向量版本概念去掉
- 只要 profile 变化，已落库向量通常需要重建索引

### 8.3 embedding cache

默认需要独立 cache 层。

建议缓存键至少包含：

- 归一化文本
- task 类型
- runtime id
- model id
- version

### 8.4 profile ownership

默认由 `embed` 模块统一拥有：

- runtime 加载
- tokenizer 加载
- 模型 profile 解释
- 输入编码
- 输出后处理

这样可以避免：

- `chunk` 自己复制一份 tokenizer 逻辑
- `memory` 自己拼 task 前缀
- 上层把向量后处理写散在多个模块中

## 9. chunking 默认策略

### 9.1 总体策略

默认不采用纯固定长度切分，也不采用纯 embedding 全局搜索切分。

默认采用 hybrid 策略：

1. 结构切 atom
2. 识别硬边界
3. 计算局部语义断点
4. 按 token budget 装箱
5. 产出 chunk 与元数据

### 9.2 结构优先

默认优先考虑的硬边界：

- 标题切换
- 代码块边界
- 表格边界
- speaker 切换
- tool call / tool result 边界

### 9.3 语义断点

默认只做局部相邻窗口相似度比较，不做全局两两比较。

原因：

- 更省算力
- 更适合长文流式处理
- 更适合本地化部署

当前默认前提：

- 相邻窗口语义相似度由 `multilingual-e5-small` 向量空间提供
- 语义断点不是替代结构边界，而是用于微调结构装箱结果

### 9.4 token budget

默认 chunking 配置包含：

- `min_tokens`
- `target_tokens`
- `max_tokens`
- `overlap_tokens`

默认先按结构和语义决定候选边界，再由 token budget 控制最终切块大小。

### 9.5 输出元数据

每个 chunk 默认应保留：

- `doc_id`
- `chunk_id`
- `byte_start`
- `byte_end`
- `section_path`
- `token_count`
- `prev_chunk_id`
- `next_chunk_id`
- `content_hash`

## 10. vector index 默认策略

### 10.1 索引阶段

默认分两步：

1. `v1` 先实现 `flat`
2. 后续再实现 `HNSW`

原因：

- `flat` 更容易保证正确性
- 便于先验证 embedding 与 chunking 质量
- HNSW 更适合在数据规模起来后再引入

### 10.2 距离度量

默认优先考虑：

- `cosine`

前提是向量统一做 normalize。

如后续 profile 或索引实现更适合其他距离度量，则必须在向量元数据中显式区分，不做隐式混用。

### 10.3 lexical 混合召回

默认建议预留 lexical 检索能力。

原因：

- 实体名
- 路径
- 编号
- 代码符号
- 短 query

这类查询仅靠 dense vector 往往不稳定。

默认方案中，lexical 检索能力先作为预留项，后续可通过 SQLite FTS 等方式补齐。

## 11. memory 默认职责

### 11.1 knowledge 与 memory 的区别

`knowledge`：

- 面向外部文档和资料
- 重点是结构保真和检索质量

`memory`：

- 面向对话、行为、偏好、事实和任务状态
- 重点是持久化价值和召回实用性

默认结论：

- knowledge 与 memory 共用 `embed` / `chunk` / `vindex`
- knowledge 与 memory 不共用完全相同的抽取策略

### 11.2 默认写入管线

文档写入：

1. 解析原文
2. 切 atom
3. 装箱成 chunk
4. 生成 document embedding
5. 写入向量索引和元数据存储

会话记忆写入：

1. 从会话或业务事件提取候选素材
2. 抽取 durable fact / preference / task / tool state
3. 规范化并去重
4. 生成 document embedding
5. 写入索引和元数据存储

默认不采用：

- 直接把整段聊天原文无差别写入长期 memory

### 11.3 默认召回管线

1. 生成 query embedding
2. 执行向量检索
3. 可选执行 lexical 检索
4. 合并、去重、过滤
5. 转为 `core` 可消费的上下文块

### 11.4 memory 的边界重述

用一句话概括：

- `memory` 是“长期记忆 / 知识入库 + 统一向量化 + 检索召回”的编排层

它负责把长期资产做成可持续查询的结构，而不是简单保存聊天日志，也不是替代 `session` 维护短期上下文。

## 12. 默认实现顺序

### 12.1 Phase 1: 单主线闭环

目标：

- `embed` 统一接口成型
- Windows mini `ONNX Runtime` 装载跑通
- `multilingual-e5-small` profile 跑通
- `chunk` 基础切分跑通
- `flat` 索引跑通

交付：

- 可完成文档切分、向量化、入库和检索闭环

### 12.2 Phase 2: 模型 profile 与工程化

目标：

- 固化 tokenizer / pooling / normalize profile
- 完善 metadata
- 完善 cache
- 明确模型工件装载策略
- 建立 benchmark 基线

### 12.3 Phase 3: 检索质量升级

目标：

- 增强 chunk profile
- 调整切分参数
- 加入 lexical 混合召回
- 做 retrieval quality benchmark

### 12.4 Phase 4: 记忆抽取

目标：

- 区分 knowledge ingestion 与 conversation memory ingestion
- 加入去重、更新、过期和优先级策略

### 12.5 Phase 5: session-memory 协同

目标：

- 明确 `session` 与 `memory` 的集成接口
- 仍保持两者边界清晰，不形成强耦合

## 13. 默认代码组织

当前默认目录方案：

- `src/xllm_embed`
- `src/xllm_chunk`
- `src/xllm_vindex`
- `src/xllm_memory`

Windows 运行时与模型工件当前默认位于：

- `dev/minionnx/build/onnxruntime.dll`
- `dev/minionnx/build/multilingual-e5-small`
- `dev/minionnx/build/multilingual-e5-small-ort`

默认解释：

- `src/*` 是实现组织
- `dev/minionnx/build/*` 是当前工程工件组织
- 这不等于这些模块或工件必须立刻作为对外一级库或最终发行目录发布

未来是否调整，取决于：

- API 是否稳定
- 工件布局是否需要跨平台统一
- 是否值得独立版本化

## 14. 默认评估指标

### 14.1 embedding

- 运行时装载成功率
- 模型装载成功率
- 单条文本延迟
- 批量吞吐
- 常驻内存
- 模型工件大小
- runtime 库大小

### 14.2 chunking

- chunk 长度分布
- 结构边界保持率
- 断点语义合理性
- 重叠率

### 14.3 retrieval

- recall@k
- MRR
- nDCG
- query 延迟

### 14.4 memory

- 重复写入率
- 过时记忆比例
- 召回命中率
- 上下文污染率

### 14.5 benchmark 记录口径

每次 benchmark 默认至少记录：

- 硬件
- 操作系统
- 编译器与编译选项
- runtime 类型
- 模型 id
- 模型工件大小
- runtime 库大小
- tokenizer 方案
- 单条文本平均延迟
- batch 延迟
- 峰值内存
- 常驻内存
- 输入文本长度分布

默认不接受只报告单一“感觉很快”或“感觉很慢”的结论。

## 15. 当前默认未决事项

以下内容当前先给出缺省方案，但仍需继续讨论：

### 15.1 tokenizer 资源与打包路线

待明确：

- tokenizer 资源放在何处
- 是否随模型工件一并分发
- 不同平台如何保证 tokenizer 与模型 profile 一致

当前缺省：

- tokenizer 视为 embedding profile 的组成部分
- 在 `embed` 层统一加载，不暴露给宿主随意拼装

### 15.2 模型工件优先级

待明确：

- Windows 默认优先装载 `model.ort` 还是 `model.onnx`
- 不同平台是否统一使用同一种工件格式

当前缺省：

- 运行时统一为 `ONNX Runtime`
- 工件选择由 `embed profile` 决定

### 15.3 索引存储后端

待明确：

- 只做内存索引还是带磁盘持久化
- 元数据与向量是否分离存储

当前缺省：

- `v1` 先保证内存索引正确性
- 持久化后端后置

### 15.4 lexical 检索

待明确：

- 是否在 `v1 memory` 内一起落地
- 是否与 dense vector 强绑定

当前缺省：

- 先预留接口
- dense 路线先跑通

### 15.5 memory 抽取策略

待明确：

- 是否默认依赖 LLM 抽取 durable facts
- 是否允许规则式抽取作为低配路径

当前缺省：

- 先把文档 knowledge 路线做稳
- 对话 memory 抽取作为后续 phase 单独建设

## 16. 当前默认决策清单

当前默认方案总结如下：

- 顶层按应用边界拆为 `core` / `session` / `memory`
- `embed` / `chunk` / `vindex` 先作为内部机制模块存在
- `session` 不直接硬依赖 `memory`
- `ONNX Runtime` 是当前唯一 embedding 运行时
- `multilingual-e5-small` 是当前唯一默认 embedding 模型
- Windows 默认使用项目内已编译的 mini runtime
- 切分与检索默认共用同一套模型语义空间
- embedding 接口保留 `query` / `document` 分离能力
- chunking 采用结构 + 语义 + token budget 的 hybrid 路线
- 索引先做 `flat`，后做 `HNSW`
- long-term memory 不直接保存整段原始聊天

## 17. 后续讨论清单

后续几轮讨论建议按以下顺序收敛：

1. `embed` 统一 C API
2. `multilingual-e5-small` profile 与 tokenizer 方案
3. `chunk` profile 与数据结构
4. `vindex` 最小索引接口
5. 文档 knowledge ingestion 流程
6. conversation memory 抽取策略
7. `session` 与 `memory` 的集成方式

## 18. 结论

当前建议不是把所有能力都并入现有 `core` 或 `session`，也不是继续维持多条 embedding 技术路线并行。

当前默认路径是：

- 对外坚持应用边界
- 对内提前做好机制解耦
- 以 `ONNX Runtime` + `multilingual-e5-small` 跑通唯一主线
- 用统一语义空间支撑切分、向量化和召回
- 在单主线稳定后再逐步补足索引、抽取和协同能力

这条路线的目标不是一次性设计到终局，而是在不背历史包袱的前提下，让后续实现可以稳定推进。
