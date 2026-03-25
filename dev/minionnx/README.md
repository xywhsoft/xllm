# minionnx

`minionnx` 用来为 `dev/onnxdemo` 的 toy embedding 模型准备最小化 ONNX Runtime 资产，而不是直接提供一个完整的通用 runtime。

默认流程分两步：

1. 生成 demo 模型与裁剪配置
2. 用这些配置去驱动 ONNX Runtime 的最小化源码构建

当前目录提供的脚本：

- `prepare_demo_minimal_assets.ps1`
  - 本地安装仅用于构建的 Python 依赖：`onnx==1.18.0`、`onnxruntime==1.24.4`
  - 调用 [../onnxdemo/tools/generate_demo_assets.py](D:\git\xllm\dev\onnxdemo\tools\generate_demo_assets.py) 生成 `toy_text_embedder.onnx`
  - 生成手工 reduced-ops 配置
  - 使用官方 `onnxruntime.tools.convert_onnx_models_to_ort` 把 `.onnx` 转成 `.ort`，并输出 `toy_text_embedder.required_operators_and_types.config`

- `generate_reduced_ops_config.py`
  - 从任意 `.onnx` 模型图中提取 `domain;opset;op1,op2,...` 格式的 reduced-ops 配置

- `build_minimal_windows.ps1`
  - 接收一个本地 ONNX Runtime 源码目录
  - 使用 `--minimal_build --include_ops_by_config ...` 打印或执行最小化构建命令

## Demo 模型的最小化目标

`onnxdemo` 里的 toy 模型非常小，只做一件事：

- 输入：`[1, vocab_size]` 的 bag-of-words 浮点张量
- 计算：`MatMul(bow, token_embedding_matrix)`
- 输出：`[1, embedding_dim]` 的文本向量

因此它的核心需求只落在 `ai.onnx:MatMul` 上。为了和官方最小化流程保持一致，这里仍然会生成：

- `manual_required_ops.config`
- `toy_text_embedder.required_operators_and_types.config`
- `toy_text_embedder.ort`

## 使用

先准备 demo 资产：

```powershell
pwsh -File .\prepare_demo_minimal_assets.ps1
```

如果你有本地 ONNX Runtime 源码和 `cmake`，可以继续生成最小化 runtime：

```powershell
pwsh -File .\build_minimal_windows.ps1 -OrtRepo D:\src\onnxruntime
```

如果本机还没有 `cmake`，脚本会只打印推荐命令，不会强行失败。

## 说明

- 当前仓库里的 `onnxdemo` 为了保证“先能跑起来”，默认使用官方预编译的 `onnxruntime-win-x64-1.24.4.zip` 进行验证。
- 真正的 runtime 裁剪，依赖 ONNX Runtime 官方的 minimal build 路线：`ORT format + reduced operator config + --minimal_build`。

参考：

- [ONNX Runtime custom build](https://onnxruntime.ai/docs/build/custom.html)
- [Reduced operator config](https://onnxruntime.ai/docs/reference/operators/reduced-operator-config-file.html)
- [ORT format models](https://onnxruntime.ai/docs/performance/model-optimizations/ort-format-models.html)
