# xllm Memory 设计草案 v0

## 1. 文档目的

本文档用于落盘 `xllm` 后续 `memory` 能力的默认方案。

它不是最终 ABI，也不是最终实现承诺。

本文档的作用是先把已经对齐的方向固定下来，形成后续多轮讨论和实现的共同基线。

本文档重点回答以下问题：

1. `core`、`session`、`memory` 三层未来如何分工
2. 为什么对外按应用边界拆分，对内按机制模块拆分
3. embedding、chunking、vector index 在系统中各自处于什么位置
4. `fastText` 与 `ONNX Runtime` 应如何被统一封装
5. 默认技术方案是什么，哪些事项仍待继续收敛

## 2. 当前对齐结论

当前默认架构按应用边界分为 3 层：

- `xllm core`
- `xllm session`
- `xllm memory`

其中：

- `core` 负责统一多 provider / 多模型调用
- `session` 负责短期上下文和会话增强
- `memory` 负责长期记忆、知识块入库、向量检索与召回

同时，`memory` 内部按机制模块拆分为：

- `embed`
- `chunk`
- `vindex`

这几个机制模块首先作为内部实现子模块存在，不默认视为与 `core` / `session` / `memory` 同级的对外一级产品库。

这样拆分的原因是：

- 对外 API 应优先体现应用边界，而不是内部实现细节
- 对内实现必须尽早隔离 embedding backend、chunking 策略和索引实现，避免未来耦合成历史包袱
- `chunk`、`embed`、`vindex` 未来可能被 `session`、`memory`、knowledge ingestion 等多处复用，不适合一开始直接塞进某一个上层库里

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
- `session` 未来如需使用 memory，优先通过宿主编排或单独 bridge 层接入，而不是直接把 memory 逻辑编进 session

### 3.3 `xllm memory`

职责：

- 长期记忆抽取
- 长期记忆存储
- 文档 knowledge chunk 入库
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
- 机制模块服务于实现复用和能力替换
- 机制模块默认先私有实现，是否独立公开，等稳定后再决定

## 4. 内部机制模块

### 4.1 `embed`

定位：

- 统一 embedding 抽象层
- 屏蔽具体模型与具体运行时

职责：

- 文本向量化
- query / document 任务区分
- pooling / normalize 策略封装
- embedding cache
- 模型元数据暴露

不直接负责：

- chunk 逻辑
- 索引逻辑
- memory 业务语义

### 4.2 `chunk`

定位：

- 文本切分引擎

职责：

- 结构 atom 化
- 语义断点评分
- token budget 装箱
- chunk 元数据维护

不直接负责：

- 记忆是否值得保留
- 最终索引存储
- 最终召回排序

### 4.3 `vindex`

定位：

- 向量索引与近邻检索层

职责：

- vector add / remove / update
- flat 检索
- HNSW 检索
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
- 提供上层友好的 API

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

### 6.5 embed backend

具体负责向量化的后端实现，例如：

- `fastText`
- `ONNX Runtime`
- 未来其他实现

## 7. 默认技术路线

### 7.1 embedding 默认路线

默认采取“双路线规划，单路线落地”：

- `v1` 默认落地 `fastText`
- 架构上预留 `ONNX Runtime` 后端

原因：

- `fastText` 接入轻、部署轻、便于尽快形成本地闭环
- `ONNX Runtime` 更适合作为后续高质量 embedding 升级路线

默认不把 `word2vec` 作为主线。

### 7.2 单模型默认策略

默认方案：

- 切分和检索共用一套 embedding 模型
- 接口层允许未来拆分为两套模型

原因：

- `v1` 先降低工程复杂度
- 减少模型管理、缓存和索引版本管理成本
- 当切分与检索出现明显不同需求时，再拆分更合理

### 7.3 query / document 语义分离

即使 `v1` 只用一套模型，接口仍应保留：

- `document embedding`
- `query embedding`

这是为了支持未来：

- query / document 不同前缀
- query / document 不同 pooling
- query / document 不同模型

### 7.4 默认后端策略

`fastText`：

- 作为 `v1` 默认 backend
- 用于尽快落地 chunking + retrieval 主链路

`ONNX Runtime`：

- 不作为默认强依赖
- 作为可选 backend
- 用 benchmark 结果决定何时转正

### 7.5 `ONNX Runtime` 默认候选模型

当前默认候选如下：

- 中文优先：`bge-small-zh-v1.5`
- 中英双语优先：`multilingual-e5-small`

当前不作为默认主线候选：

- `bge-m3`

原因：

- 能力强，但体积明显偏大
- 更适合作为后续增强路线，而不是本地轻量 baseline

### 7.6 当前体积认知基线

以下数值用于当前阶段的工程判断，不视为长期固定承诺。

`ONNX Runtime` CPU runtime 本体量级：

- Windows x64 `onnxruntime.dll` 约 `14 MB`
- Linux x64 `libonnxruntime.so` 约 `22 MB`

当前候选模型量级：

- `bge-small-zh-v1.5` ONNX `int8` 约 `24 MB`
- `bge-small-zh-v1.5` ONNX `fp32` 约 `95 MB`
- `multilingual-e5-small` ONNX `qint8` 约 `118 MB`
- `multilingual-e5-small` ONNX `fp32` 约 `470 MB`

当前默认判断：

- `bge-small-zh-v1.5` 更适合作为中文本地 baseline
- `multilingual-e5-small` 更适合作为中英双语升级路线
- `bge-m3` 默认视为重量级候选，不进入 `v1` 默认路线
- 延迟结论默认不依赖公开零散 benchmark，正式选型以本地统一基准测试为准

## 8. embedding 抽象原则

### 8.1 统一封装

`fastText` 和 `ONNX Runtime` 都必须由统一的 `embed` 抽象层调用。

上层模块不能直接依赖具体 backend。

### 8.2 可替换与不可混用

backend 可替换，但不同模型产生的历史向量默认不可混用。

因此每条向量必须带以下元数据：

- `backend_id`
- `model_id`
- `dim`
- `distance_metric`
- `pooling_mode`
- `version`

默认规则：

- 运行时可以切换 backend
- 已落库向量切换模型后通常需要重建索引

### 8.3 embedding cache

默认需要独立 cache 层。

建议缓存键至少包含：

- 归一化文本
- task 类型
- backend id
- model id
- version

## 9. chunking 默认策略

### 9.1 总体策略

默认不采用纯固定长度切分，也不采用纯 embedding 切分。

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

如后续模型或索引实现更适合 `dot`，则在向量元数据中显式区分，不做隐式混用。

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
4. embedding
5. 写入向量索引和元数据存储

会话记忆写入：

1. 从会话或业务事件提取候选素材
2. 抽取 durable fact / preference / task / tool state
3. 规范化并去重
4. embedding
5. 写入索引和元数据存储

默认不采用：

- 直接把整段聊天原文无差别写入长期 memory

### 11.3 默认召回管线

1. 生成 query embedding
2. 执行向量检索
3. 可选执行 lexical 检索
4. 合并、去重、过滤
5. 转为 `core` 可消费的上下文块

## 12. 默认实现顺序

### 12.1 Phase 1: 基础能力闭环

目标：

- `embed` 统一接口成型
- `fastText` backend 跑通
- `chunk` 基础切分跑通
- `flat` 索引跑通

交付：

- 可完成文档切分、向量化、入库和检索闭环

### 12.2 Phase 2: quality upgrade

目标：

- 增强 chunk profile
- 完善 metadata
- 完善 cache
- 建立 benchmark 基线

### 12.3 Phase 3: ONNX backend

目标：

- 接入 `ONNX Runtime`
- 选择一到两个候选模型完成 benchmark
- 决定是否提升为推荐 backend

默认候选模型：

- 中文优先：`bge-small-zh-v1.5`
- 中英双语优先：`multilingual-e5-small`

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

默认解释：

- 这是实现组织
- 不等于这些模块必须立刻作为对外一级库发布

未来是否单独公开，取决于：

- API 是否稳定
- 是否被多个上层场景复用
- 是否值得独立版本化

## 14. 默认评估指标

### 14.1 embedding

- 单条文本延迟
- 批量吞吐
- 常驻内存
- 模型大小
- 运行时库大小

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
- backend 类型
- 模型 id
- 模型文件大小
- runtime 库大小
- tokenizer 方案
- 单条文本平均延迟
- batch 延迟
- 峰值内存
- 常驻内存
- 输入文本长度分布

默认不接受只报告单一“感觉很快”或“感觉很慢”的结论。

## 15. 默认未决事项

以下内容当前先给出缺省方案，但仍需继续讨论：

### 15.1 `fastText` 的中文策略

待明确：

- 中文分词是否由宿主负责
- 是否提供内置简单分词 / 归一化
- 训练语料和词表策略如何确定

当前缺省：

- 先允许宿主提供预处理结果
- `memory` 层只定义预处理接口，不内建复杂中文 NLP

### 15.2 `ONNX` tokenizer 路线

待明确：

- tokenizer 由库内实现还是依赖外部工具
- 是否允许模型打包 tokenizer 资源

当前缺省：

- 先把 `ONNX Runtime` 视为可选 backend
- tokenizer 方案在实际接入 `ONNX` 前单独定稿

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
- `fastText` 作为 `v1` 默认 embedding backend
- `ONNX Runtime` 作为后续升级 backend
- `v1` 切分与检索默认共用一套 embedding
- embedding 接口保留 query / document 分离能力
- chunking 采用结构 + 语义 + token budget 的 hybrid 路线
- 索引先做 `flat`，后做 `HNSW`
- long-term memory 不直接保存整段原始聊天

## 17. 后续讨论清单

后续几轮讨论建议按以下顺序收敛：

1. `embed` 统一 C API
2. `chunk` profile 与数据结构
3. `vindex` 最小索引接口
4. 文档 knowledge ingestion 流程
5. conversation memory 抽取策略
6. `session` 与 `memory` 的集成方式
7. `fastText` 与 `ONNX` 的 benchmark 与转正条件

## 18. 结论

当前建议不是把所有能力都并入现有 `core` 或 `session`，也不是把每个机制模块都立刻变成对外一级产品库。

当前默认路径是：

- 对外坚持应用边界
- 对内提前做好机制解耦
- 先用轻量路线跑通闭环
- 再用可替换 backend 提升能力

这条路线的目标不是一次性设计到终局，而是在不背历史包袱的前提下，让后续实现可以稳定推进。
