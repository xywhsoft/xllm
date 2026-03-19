# xllm 开发计划 Spec v1

## 1. 文档目的

本文档用于指导 `xllm` v1 的实际开发推进。

它不重复回答“系统应该设计成什么”，这部分由 [DESIGN.md](/D:/Git/xllm/DESIGN.md) 定义。

本文档回答的是：

- 先做什么，后做什么
- 各子模块的职责和边界
- 每个阶段的交付物是什么
- 每个阶段如何验证完成
- 哪些内容在 v1 必做，哪些内容延后

## 2. 当前基线

当前仓库已经具备以下基础：

- 正式设计基线：[DESIGN.md](/D:/Git/xllm/DESIGN.md)
- 公共 API 草案：[xllm.h](/D:/Git/xllm/xllm.h)
- 公共入口：[xllm.c](/D:/Git/xllm/xllm.c)
- 内部子库骨架：
  - [src/xllm_base](/D:/Git/xllm/src/xllm_base)
  - [src/xllm_runtime](/D:/Git/xllm/src/xllm_runtime)
  - [src/xllm_request](/D:/Git/xllm/src/xllm_request)
  - [src/xllm_response](/D:/Git/xllm/src/xllm_response)
  - [src/xllm_session](/D:/Git/xllm/src/xllm_session)
  - [src/xllm_adapter](/D:/Git/xllm/src/xllm_adapter)
- 内部聚合编译入口：[src/xllm_all.c](/D:/Git/xllm/src/xllm_all.c)
- 单头文件生成工具：[tools/single_head_maker/single_head_maker.c](/D:/Git/xllm/tools/single_head_maker/single_head_maker.c)
- 单头文件构建脚本：[build_single_head.bat](/D:/Git/xllm/build_single_head.bat)

当前状态仍然是“API 骨架阶段”，距离可用库还有明显差距。

## 3. 开发目标

`xllm` v1 的开发目标是构建一个最小但完整的模型调用闭环，满足：

1. 可以注册 profile 并完成一次真实模型调用
2. 可以统一接收流式与非流式输出
3. 可以正确处理文本、图片、文件、工具调用和结构化输出
4. 可以提供低层无状态 API 与高层易用 API
5. 可以提供基础 `session` 能力
6. 可以生成不内联 `xrt` 的单头文件分发包

## 4. 约束条件

### 4.1 外部依赖

`xllm` 当前唯一外部依赖是：

- `xrt`

规则：

- `xllm` 运行和构建依赖 `xrt`
- 单头文件分发时必须与 `xrt` 一起分发
- 不允许把 `xrt` 代码内联进 `xllm` 单头文件

### 4.2 代码组织

开发方式参考 `xrt`：

- 根 `xllm.h` 是唯一公共头
- 根 `xllm.c` 是公共编译入口
- `src/*` 是内部子库
- `src/xllm_all.c` 是内部聚合实现入口

### 4.3 API 约束

当前公共 API 允许继续收敛和调整，但必须遵守：

- 低层无状态语义不能被破坏
- 高层 `xllm` 与 `xllm_session` 的分层不能混乱
- 输入输出统一模型不能退回到“只有文本”
- `outputs[]` 必须保留为响应真相

## 5. 子模块职责

### 5.1 `xllm_base`

负责：

- 版本信息
- 默认值初始化
- 公共小工具
- 可复用的内存与字符串辅助逻辑

不负责：

- 请求校验
- 网络调用
- session 逻辑

### 5.2 `xllm_runtime`

负责：

- `runtime` 对象创建 / 销毁
- profile 注册
- adapter 注册
- hooks 管理
- provider / adapter 查询

不负责：

- 输入消息构建
- 响应累积

### 5.3 `xllm_request`

负责：

- `turn -> request` 归一化
- 生成参数归一化
- 本地文件输入策略
- token 计数入口
- 能力校验
- 请求预验证

不负责：

- 流式增量处理
- session 历史管理

### 5.4 `xllm_response`

负责：

- 统一响应对象组装
- 统一流式事件累积
- helper API
- artifact 输出元信息整理

不负责：

- 实际网络协议解析
- session 写回

### 5.5 `xllm_session`

负责：

- 短期上下文管理
- 自动 / 手动压缩
- 滚动摘要
- pending / commit 写回
- session 导入 / 导出

不负责：

- 长期存储
- RAG / memory 检索

### 5.6 `xllm_adapter`

负责：

- adapter 注册接口的内部实现
- 标准请求到上游协议的映射
- 上游增量块到标准事件的映射
- provider 错误到标准错误的映射

不负责：

- 工具业务执行
- session 压缩

## 6. 开发策略

整体采用“先最小可用，再逐层增强”的策略。

基本原则：

1. 先让库可以编译、链接、调用
2. 再让低层无状态调用可用
3. 再补高层 `xllm`
4. 再补 `session`
5. 最后补齐单头文件分发、文档和示例

避免一开始同时推进：

- 多个 provider adapter
- 高层 API
- session 压缩
- 自动工具循环

这样风险太高，也不利于验证。

## 7. 里程碑拆分

建议把 v1 开发拆成 8 个里程碑。

### M0: 基础骨架可编译

目标：

- 所有公共函数都有最小空实现
- 可以正常构建出 `xllm.c`
- 基本对象有 `init/reset/free`

交付物：

- [src/xllm_base/xllm_base.c](/D:/Git/xllm/src/xllm_base/xllm_base.c)
- [src/xllm_runtime/xllm_runtime.c](/D:/Git/xllm/src/xllm_runtime/xllm_runtime.c)
- [src/xllm_request/xllm_request.c](/D:/Git/xllm/src/xllm_request/xllm_request.c)
- [src/xllm_response/xllm_response.c](/D:/Git/xllm/src/xllm_response/xllm_response.c)
- [src/xllm_session/xllm_session.c](/D:/Git/xllm/src/xllm_session/xllm_session.c)
- [src/xllm_adapter/xllm_adapter.c](/D:/Git/xllm/src/xllm_adapter/xllm_adapter.c)

验收标准：

- `gcc -c xllm.c` 通过
- `#define XLLM_IMPLEMENTATION` 后包含单头文件也能编译

### M1: runtime / profile / helper 基础可用

目标：

- `runtime` 可创建 / 销毁
- profile 和 adapter 可注册 / 查找
- response helper 可工作
- cancel token 可工作

交付物：

- `xllm_runtime_create/destroy`
- `xllm_register_profile`
- `xllm_register_adapter`
- `xllm_response_get_text`
- `xllm_cancel_token_*`

验收标准：

- 可以在内存中注册 profile 和 adapter
- 可以构造响应对象并通过 helper 读取文本

### M2: 请求归一化与本地校验

目标：

- `xllm_validate_request` 可工作
- 参数归一化可产出 `effective_params`
- 本地文件策略可生成输入计划

交付物：

- request 预验证
- 能力过滤
- MIME / 数量 / 大小校验
- 结构化输出 strict / best-effort 分支

验收标准：

- 典型错误场景能在本地被直接拦截
- 生成参数能体现模型覆盖后的生效值

### M3: OpenAI-compatible adapter 最小闭环

目标：

- 完成第一个可用 adapter
- 打通一次真实 chat 调用

交付物：

- OpenAI-compatible 请求映射
- 非流式响应映射
- usage / status / error 映射

验收标准：

- 文本非流式调用可成功返回 `xllm_response`
- 错误映射可输出标准 `xllm_error`

### M4: 流式事件与统一累积器

目标：

- 流式 SSE / chunk 可归一化为标准事件
- 流式与非流式共用统一响应累积器

交付物：

- event normalizer
- response accumulator
- `TEXT_DELTA` / `TOOL_CALL_DELTA` / `USAGE` 等事件支持

验收标准：

- 流式文本回显可工作
- 关闭流式后仍复用同一最终装配路径

### M5: 高层 `xllm` 对象

目标：

- “最简单使用流”可工作

交付物：

- `xllm_create/destroy`
- `xllm_bind_profile`
- `xllm_set_system_prompt`
- `xllm_turn_*`
- `xllm_send` / `xllm_send_async_*`

验收标准：

- 业务代码可以在不手工构建完整 request 的情况下完成一次调用

### M6: 工具调用闭环

目标：

- 低层显式工具循环可工作
- 高层自动工具循环可工作

交付物：

- `tool_call` 标准化输出
- `tool result` 回灌
- 同步工具执行器
- 异步工具执行器
- `AUTO_CONTINUE`

验收标准：

- 一个最小工具调用场景可以跑通
- 自动工具循环在取消和错误时能正确停止

### M7: `session` 与压缩

目标：

- `session` 的短期上下文能力可工作

交付物：

- session 历史维护
- pending / commit 写回
- 自动压缩
- 手动压缩
- 单条滚动摘要
- session 导入 / 导出

验收标准：

- 多轮对话可以自动维护近期上下文
- 超预算时可触发压缩
- 导出后可恢复 session 状态

### M8: 分发、测试、文档收尾

目标：

- 完成单头文件分发闭环
- 补齐测试和示例

交付物：

- 单头文件生成验证
- 基础示例
- 最小测试矩阵
- 使用说明

验收标准：

- `build_single_head.bat` 可稳定生成 [singlehead/xllm.h](/D:/Git/xllm/singlehead/xllm.h)
- 单头文件与 `xrt.h` 共同使用时可编译

## 8. 每阶段建议提交粒度

为了降低回归风险，建议每个里程碑再拆成多个小提交。

推荐粒度：

- 一个模块的一组 init/free/helper
- 一个明确的校验能力
- 一个事件类型
- 一个可独立验证的 adapter 子能力

不建议一个提交同时包含：

- runtime 大改
- request 校验
- adapter 映射
- session 压缩

## 9. 测试策略

### 9.1 测试分层

建议分三层测试：

1. 纯内存单元测试
2. 协议映射测试
3. 最小真实集成测试

### 9.2 优先测试内容

v1 需要优先覆盖：

- request 校验
- 参数归一化
- response helper
- 流式累积器
- 工具调用闭环
- session 压缩触发条件
- session 写回规则

### 9.3 真实集成测试优先级

建议第一个真实集成测试只做：

- OpenAI-compatible 文本非流式
- OpenAI-compatible 文本流式

后面再补：

- tool call
- multimodal
- structured output

## 10. 当前不进入首批实现的内容

以下内容当前应明确延后，避免拉长主线：

- 多 provider 同时并行实现
- 深度 prompt caching 优化
- proxy 实现
- 多种高级采样参数的完整支持
- 大规模 artifact 流式优化
- embeddings / rerank / tts / stt

## 11. Done 定义

只有满足下面条件，才能认为 `xllm` v1 进入“可用基线”：

1. 根入口 [xllm.h](/D:/Git/xllm/xllm.h) / [xllm.c](/D:/Git/xllm/xllm.c) 可稳定编译
2. OpenAI-compatible adapter 可以完成真实文本 chat 调用
3. 流式和非流式都能返回统一 `xllm_response`
4. 高层 `xllm` API 可用
5. 低层显式工具循环可用
6. `session` 的最小上下文与压缩能力可用
7. 单头文件可生成且不内联 `xrt`

## 12. 推荐的下一步

基于当前代码状态，建议立即进入：

- `M0: 基础骨架可编译`

最先实现的具体函数建议是：

- `xllm_version()`
- `*_init()`
- `*_reset()`
- `xllm_response_get_text()`
- `xllm_cancel_token_*`
- `xllm_runtime_create/destroy`

原因是这批函数：

- 风险最低
- 对后续所有模块都有支撑
- 最容易形成“可编译、可链接、可单测”的第一闭环
