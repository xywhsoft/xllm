# embedbench

`embedbench` 用来同口径比较这三条 demo 路线：

- `fastText`
- `word2vec`
- `onnx`

比较口径：

- 使用同一份训练/生成语料：[benchmark_corpus.txt](D:\git\xllm\dev\embedbench\benchmark_corpus.txt)
- 使用同一组文本对：[benchmark_cases.tsv](D:\git\xllm\dev\embedbench\benchmark_cases.tsv)
- 输出同一批指标：
  - 向量维度
  - 模型体积
  - runtime 体积
  - 支撑资产体积
  - 初始化耗时
  - 单文本平均 embedding 耗时
  - 单对文本平均 compare 耗时
  - related / unrelated 平均相似度
  - 各 case 的相似度分数

运行：

```bat
run_benchmarks.bat
```

可选参数：

```bat
run_benchmarks.bat --warmup 50 --iterations 500
```

产物：

- [build/results.json](D:\git\xllm\dev\embedbench\build\results.json)
- [build/results.md](D:\git\xllm\dev\embedbench\build\results.md)

说明：

- `fastText` 和 `word2vec` 会在 benchmark 目录下训练自己的 benchmark 模型。
- `onnx` 会复用 `minionnx` 的准备脚本，但改为使用 benchmark 语料生成单独的 ONNX/ORT 模型资产。
