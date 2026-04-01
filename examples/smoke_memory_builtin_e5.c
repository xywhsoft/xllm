#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xllm-memory.h"

static int smoke_skip(const char *sReason)
{
    printf("smoke_memory_builtin_e5 skipped: %s\n", sReason ? sReason : "unknown reason");
    return 0;
}

static int file_exists(const char *sPath)
{
    FILE *pFile;

    if ( !sPath || !sPath[0] ) {
        return 0;
    }
    pFile = fopen(sPath, "rb");
    if ( !pFile ) {
        return 0;
    }
    fclose(pFile);
    return 1;
}

int main(void)
{
    xllm_runtime_options tRuntimeOptions;
    xllm_runtime *pRuntime = NULL;
    xllm_memory_options tMemoryOptions;
    xllm_memory_builtin_embedder_options tEmbedderOptions;
    xllm_memory_builtin_embedder_probe tProbe;
    xllm_memory_ingest_options tIngest;
    xllm_memory_search_options tSearchOptions;
    xllm_memory_search_result tSearchResult;
    xllm_error tError;
    xllm_memory *pMemory = NULL;
    xllm_memory *pReloadedMemory = NULL;
    const char *sDbPath = "build\\smoke_memory_builtin_e5.db";
    const char *sVectorExt = "lib\\sqlite-vec\\sqlite-vec.dll";
    int iStatus;

    memset(&tRuntimeOptions, 0, sizeof(tRuntimeOptions));
    xllm_error_init(&tError);
    xllm_memory_options_init(&tMemoryOptions);
    xllm_memory_builtin_embedder_options_init(&tEmbedderOptions);
    memset(&tProbe, 0, sizeof(tProbe));
    xllm_memory_ingest_options_init(&tIngest);
    xllm_memory_search_options_init(&tSearchOptions);
    memset(&tSearchResult, 0, sizeof(tSearchResult));

    tEmbedderOptions.eKind = XLLM_MEMORY_BUILTIN_EMBEDDER_MULTILINGUAL_E5_SMALL_ONNX;
    iStatus = xllm_memory_probe_builtin_embedder(&tEmbedderOptions, &tProbe, &tError);
    if ( iStatus != XRT_NET_OK ) {
        fprintf(stderr, "builtin e5 probe failed: %s\n", tError.sMessage ? tError.sMessage : "(null)");
        xllm_error_free(&tError);
        return 1;
    }
    if ( !tProbe.bReady ) {
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return smoke_skip("E5 runtime/model/tokenizer assets are not ready");
    }
    if ( !file_exists(sVectorExt) ) {
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return smoke_skip("sqlite-vec extension is not ready");
    }

    iStatus = xllm_runtime_create(&tRuntimeOptions, &pRuntime);
    if ( iStatus != XRT_NET_OK ) {
        fprintf(stderr, "runtime create failed: %d\n", iStatus);
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return 2;
    }

    remove(sDbPath);
    tMemoryOptions.eScheme = XLLM_MEMORY_SCHEME_ONNX_E5;
    tMemoryOptions.sMemoryProfileId = "onnx_e5.v1";
    tMemoryOptions.sNamespace = "smoke-e5";
    tMemoryOptions.sSqlitePath = sDbPath;
    tMemoryOptions.sSqliteVectorExtensionPath = sVectorExt;
    tMemoryOptions.bLoadSqliteVectorExtension = true;
    tMemoryOptions.bEnableHybridSearch = true;
    tMemoryOptions.tVectorWeight.bSet = true;
    tMemoryOptions.tVectorWeight.fValue = 1.0;
    iStatus = xllm_memory_create(pRuntime, &tMemoryOptions, &pMemory);
    if ( iStatus != XRT_NET_OK ) {
        fprintf(stderr, "memory create failed: %d\n", iStatus);
        xllm_runtime_destroy(pRuntime);
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return 4;
    }

    tIngest.eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
    tIngest.sRecordId = "builtin-e5";
    tIngest.sTitle = "builtin e5 smoke";
    tIngest.sSourceUri = "workspace://smoke_memory_builtin_e5";
    tIngest.sText =
        "xllm-memory should support builtin ONNX embedding, sqlite persistence, "
        "sqlite-vec lookup, and retrieval that turns chunks into context blocks.";
    iStatus = xllm_memory_ingest_text(pMemory, &tIngest, &tError);
    if ( iStatus != XRT_NET_OK ) {
        fprintf(stderr, "builtin e5 ingest failed: %s\n", tError.sMessage ? tError.sMessage : "(null)");
        xllm_memory_destroy(pMemory);
        xllm_runtime_destroy(pRuntime);
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return 5;
    }

    xllm_memory_destroy(pMemory);
    pMemory = NULL;

    iStatus = xllm_memory_create(pRuntime, &tMemoryOptions, &pReloadedMemory);
    if ( iStatus != XRT_NET_OK ) {
        fprintf(stderr, "memory reload failed: %d\n", iStatus);
        xllm_runtime_destroy(pRuntime);
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return 6;
    }

    tSearchOptions.eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
    tSearchOptions.sQuery = "How does xllm-memory persist embeddings and search chunks?";
    tSearchOptions.uMaxHits = 3u;
    iStatus = xllm_memory_search(pReloadedMemory, &tSearchOptions, &tSearchResult, &tError);
    if ( iStatus != XRT_NET_OK ) {
        fprintf(stderr, "builtin e5 search failed: %s\n", tError.sMessage ? tError.sMessage : "(null)");
        xllm_memory_destroy(pReloadedMemory);
        xllm_runtime_destroy(pRuntime);
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return 7;
    }

    if ( tSearchResult.iHitCount == 0u ) {
        fprintf(stderr, "builtin e5 search returned no hits\n");
        xllm_memory_search_result_reset(&tSearchResult);
        xllm_memory_destroy(pReloadedMemory);
        xllm_runtime_destroy(pRuntime);
        xllm_memory_builtin_embedder_probe_reset(&tProbe);
        xllm_error_free(&tError);
        return 8;
    }

    printf("smoke_memory_builtin_e5 ok\n");

    xllm_memory_search_result_reset(&tSearchResult);
    xllm_memory_destroy(pReloadedMemory);
    xllm_runtime_destroy(pRuntime);
    xllm_memory_builtin_embedder_probe_reset(&tProbe);
    xllm_error_free(&tError);
    return 0;
}
