#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <time.h>
#endif

#include <sqlite3.h>

#include "xllm_memory.h"
#include "../xllm_chunk/xllm_chunk.h"
#include "../xllm_embed/xllm_embed.h"
#if XLLM__MEMORY_HAS_SCHEME_ONNX_E5
#include "../xllm_embed/xllm_embed_builtin.h"
#endif

typedef struct {
    char *sChunkId;
    char *sText;
    char *sMemoryProfileId;
    char *sChunkProfileId;
    char *sRetrievalProfileId;
    char *sEmbedProfileId;
    char *sIndexProfileId;
    char *sPreviousChunkId;
    char *sNextChunkId;
    size_t iStartByte;
    size_t iEndByte;
    uint64 uContentHash;
    uint32 uChunkIndex;
    uint32 uProfileVersion;
    int64 iVectorRowId;
    float *pfEmbedding;
    uint32 uEmbeddingDim;
} xllm__memory_chunk_entry;

typedef struct {
    int64 iRowId;
    double fScore;
} xllm__memory_vector_candidate;

typedef struct {
    xllm_memory_scheme eScheme;
    const char *sResolvedProfileId;
    bool bAutoCreateBuiltinEmbedder;
} xllm__memory_scheme_selection;

typedef struct {
    xllm_memory *pMemory;
    const xllm_memory_ingest_directory_options *pOptions;
    xllm_memory_ingest_directory_result *pResult;
    const char *sRootPath;
} xllm__memory_directory_ingest_state;

typedef struct {
    const char *sWorkspaceRootPath;
    char **psPatterns;
    size_t *piLength;
    size_t *piCapacity;
    bool bOutOfMemory;
} xllm__memory_ignore_file_scan_state;

typedef struct {
    xllm_memory_scope eScope;
    char *sRecordId;
    char *sTitle;
    char *sSourceUri;
    char *sText;
    char *sMemoryProfileId;
    char *sRetrievalProfileId;
    char *sEmbedProfileId;
    char *sIndexProfileId;
    uint32 uProfileVersion;
    xvalue tMetadata;
    xvalue tVendorExtra;
    xllm__memory_chunk_entry *pChunks;
    size_t iChunkCount;
    size_t iChunkCapacity;
} xllm__memory_record_entry;

struct xllm_memory {
    xllm_runtime *pRuntime;
    xmutex pMutex;
    xllm_memory_scheme eScheme;
    char *sNamespace;
    char *sMemoryProfileId;
    char *sSqlitePath;
    char *sSqliteVectorExtensionPath;
    char *sStoredMemoryProfileId;
    char *sVectorTableName;
    bool bLoadSqliteVectorExtension;
    bool bSqliteVectorExtensionLoaded;
    bool bEnableHybridSearch;
    bool bVectorTableReady;
    double fLexicalWeight;
    double fVectorWeight;
    xllm_memory_embedder tEmbedder;
    bool bOwnsEmbedderCtx;
    sqlite3 *pSqliteDb;
    uint32 uSqliteSchemaVersion;
    uint32 uVectorDim;
    uint32 uDefaultChunkChars;
    uint32 uDefaultChunkOverlapChars;
    uint32 uDefaultMaxHits;
    xvalue tVendorExtra;
    xllm__memory_record_entry *pRecords;
    size_t iRecordCount;
    size_t iRecordCapacity;
};

struct xllm_memory_file_event_queue {
    xmutex pMutex;
    xllm_memory_file_event *pItems;
    size_t iItemCount;
    size_t iItemCapacity;
};

struct xllm_memory_watcher_bridge {
    xllm_memory *pMemory;
    xllm_memory_file_event_queue *pQueue;
    xllm_memory_file_event_queue_drain_options tDrainOptions;
};

struct xllm_memory_watcher_pump {
    xllm_memory_watcher_bridge *pBridge;
    size_t iAutoFlushThreshold;
};

struct xllm_memory_watcher_worker {
    xllm_memory_watcher_pump *pPump;
    uint32 uDebounceMs;
    size_t iDefaultMaxItems;
    uint64 uLastActivityAtMs;
};

static const char *XLLM__MEMORY_WORKSPACE_ALLOWED_EXTENSIONS =
    ".c;.cc;.cpp;.cxx;.h;.hh;.hpp;.hxx;.m;.mm;"
    ".java;.kt;.kts;.py;.rs;.go;.js;.jsx;.ts;.tsx;"
    ".json;.toml;.yaml;.yml;.xml;.html;.htm;.css;.scss;.less;"
    ".sql;.md;.txt;.bat;.ps1;.sh;.cmake;.gradle;.properties;"
    ".proto;.cs;.fs;.swift;.rb;.php;.lua;.dart;.vue";

static const char *XLLM__MEMORY_WORKSPACE_IGNORED_DIRECTORIES =
    ".git;.svn;.hg;node_modules;dist;build;out;target;"
    ".idea;.vs;.vscode;.venv;venv;__pycache__;coverage;"
    ".next;.nuxt;.turbo;.cache;bin;obj;Debug;Release";

static const char *XLLM__MEMORY_WORKSPACE_IGNORED_EXTENSIONS =
    ".png;.jpg;.jpeg;.gif;.bmp;.webp;.ico;.pdf;"
    ".zip;.7z;.rar;.tar;.gz;"
    ".dll;.so;.dylib;.exe;.class;.jar;.o;.obj;.a;.lib;.pdb;"
    ".onnx;.db;.sqlite;.sqlite3";

static uint64 xllm__memory_now_ms(void)
{
#ifdef _WIN32
    return (uint64)GetTickCount64();
#else
    struct timespec tNow;

    if ( clock_gettime(CLOCK_MONOTONIC, &tNow) != 0 ) {
        return 0u;
    }
    return ((uint64)tNow.tv_sec * 1000u) + (uint64)(tNow.tv_nsec / 1000000u);
#endif
}

static const uint64 XLLM__MEMORY_WORKSPACE_DEFAULT_MAX_FILE_BYTES = 1024u * 1024u;
static const char *XLLM__MEMORY_WORKSPACE_DEFAULT_SOURCE_URI_PREFIX = "workspace://";
static const char *XLLM__MEMORY_CONVERSATION_SOURCE_URI_PREFIX = "conversation://";
static const char *XLLM__MEMORY_METADATA_KEY_PATH = "path";
static const char *XLLM__MEMORY_METADATA_KEY_RELATIVE_PATH = "relative_path";
static const char *XLLM__MEMORY_METADATA_KEY_BASENAME = "basename";
static const char *XLLM__MEMORY_METADATA_KEY_EXTENSION = "extension";
static const char *XLLM__MEMORY_METADATA_KEY_BYTES = "bytes";
static const char *XLLM__MEMORY_METADATA_KEY_MTIME_UNIX = "mtime_unix";
static const char *XLLM__MEMORY_METADATA_KEY_CONTENT_HASH = "content_hash";
static const char *XLLM__MEMORY_METADATA_KEY_MEMORY_TYPE = "memory_type";
static const char *XLLM__MEMORY_METADATA_KEY_EXTRACTION_POLICY = "extraction_policy";
static const char *XLLM__MEMORY_METADATA_KEY_CONVERSATION_KIND = "conversation_kind";
static const char *XLLM__MEMORY_METADATA_KEY_CONVERSATION_ID = "conversation_id";
static const char *XLLM__MEMORY_METADATA_KEY_TURN_ID = "turn_id";
static const char *XLLM__MEMORY_METADATA_KEY_STABLE_IDENTITY = "stable_identity";
static const char *XLLM__MEMORY_METADATA_KEY_PRIORITY = "priority";
static const char *XLLM__MEMORY_METADATA_KEY_EXPIRES_AT_UNIX = "expires_at_unix";
static const char *XLLM__MEMORY_METADATA_KEY_CREATED_AT_UNIX = "created_at_unix";
static const char *XLLM__MEMORY_METADATA_KEY_UPDATED_AT_UNIX = "updated_at_unix";
static const char *XLLM__MEMORY_METADATA_KEY_TURN_MESSAGE_COUNT = "turn_message_count";
static const char *XLLM__MEMORY_METADATA_KEY_TURN_CONTEXT_BLOCK_COUNT = "turn_context_block_count";
static const char *XLLM__MEMORY_METADATA_KEY_HAS_SYSTEM_PROMPT = "has_system_prompt";
static const char *XLLM__MEMORY_METADATA_KEY_RESPONSE_OUTPUT_COUNT = "response_output_count";
static const char *XLLM__MEMORY_METADATA_KEY_RESPONSE_TOOL_CALL_COUNT = "response_tool_call_count";
static const char *XLLM__MEMORY_METADATA_KEY_RESPONSE_STATUS = "response_status";
static const char *XLLM__MEMORY_METADATA_KEY_INCLUDE_CONTEXT_BLOCKS = "include_context_blocks";
static const char *XLLM__MEMORY_METADATA_KEY_INCLUDE_THINKING = "include_thinking";
static const char *XLLM__MEMORY_EMBED_EXTRA_BUILTIN_KIND = "builtin_embedder_kind";
static const char *XLLM__MEMORY_EMBED_EXTRA_EMBEDDER_KIND = "embedder_kind";
static const char *XLLM__MEMORY_EMBED_EXTRA_PROFILE_ID = "embed_profile_id";
static const char *XLLM__MEMORY_EMBED_EXTRA_MODEL_ID = "embed_model_id";
static const char *XLLM__MEMORY_EMBED_EXTRA_REPO_ID = "embed_repo_id";
static const char *XLLM__MEMORY_EMBED_EXTRA_RUNTIME_DLL_PATH = "embed_runtime_dll_path";
static const char *XLLM__MEMORY_EMBED_EXTRA_MODEL_PATH = "embed_model_path";
static const char *XLLM__MEMORY_EMBED_EXTRA_TOKENIZER_PATH = "embed_tokenizer_path";
static const char *XLLM__MEMORY_EMBED_EXTRA_QUERY_PREFIX = "embed_query_prefix";
static const char *XLLM__MEMORY_EMBED_EXTRA_DOCUMENT_PREFIX = "embed_document_prefix";
static const char *XLLM__MEMORY_EMBED_EXTRA_POOLING_MODE = "embed_pooling_mode";
static const char *XLLM__MEMORY_EMBED_EXTRA_NORMALIZE = "embed_normalize";
static const char *XLLM__MEMORY_EMBED_EXTRA_DIMENSIONS = "embed_dimensions";
static const char *XLLM__MEMORY_EMBED_EXTRA_MAX_INPUT_TOKENS = "embed_max_input_tokens";

static const char *xllm__memory_extraction_policy_name(xllm_memory_extraction_policy ePolicy)
{
    switch ( ePolicy ) {
        case XLLM_MEMORY_EXTRACTION_POLICY_NONE:
            return "none";
        case XLLM_MEMORY_EXTRACTION_POLICY_DEFAULT:
        case XLLM_MEMORY_EXTRACTION_POLICY_TURN_RESPONSE:
            return "turn_response";
        default:
            return "unknown";
    }
}

static xllm_memory_extraction_policy xllm__memory_resolve_extraction_policy(
    xllm_memory_extraction_policy ePolicy
)
{
    if ( ePolicy == XLLM_MEMORY_EXTRACTION_POLICY_DEFAULT ) {
        return XLLM_MEMORY_EXTRACTION_POLICY_TURN_RESPONSE;
    }
    return ePolicy;
}

static int xllm__memory_sqlite_delete_record_locked(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId
);

typedef struct {
    char *sText;
    size_t iLength;
    size_t iCapacity;
} xllm__memory_text_builder;

static bool xllm__memory_embedder_is_configured(const xllm_memory_embedder *pEmbedder)
{
    return pEmbedder && pEmbedder->pfnEmbedText != NULL;
}

static uint64 xllm__memory_hash_namespace(const char *sNamespace);

static const char *xllm__memory_default_profile_id(xllm_memory_scheme eScheme)
{
    switch ( eScheme ) {
        case XLLM_MEMORY_SCHEME_BUILTIN_SPARSE:
            return "builtin_sparse.v1";
        case XLLM_MEMORY_SCHEME_ONNX_E5:
            return "onnx_e5.v1";
        case XLLM_MEMORY_SCHEME_CUSTOM:
            return "custom.v1";
        case XLLM_MEMORY_SCHEME_AUTO:
        default:
            return NULL;
    }
}

static const char *xllm__memory_default_chunk_profile_id(void)
{
    return "rule_chunker.v1";
}

static const char *xllm__memory_default_retrieval_profile_id(const xllm_memory *pMemory)
{
    if ( !pMemory ) {
        return "unknown.v1";
    }
    switch ( pMemory->eScheme ) {
        case XLLM_MEMORY_SCHEME_BUILTIN_SPARSE:
            return "builtin_sparse.bm25.v1";
        case XLLM_MEMORY_SCHEME_ONNX_E5:
            return "onnx_e5.hybrid_rrf.v1";
        case XLLM_MEMORY_SCHEME_CUSTOM:
            return pMemory->bEnableHybridSearch ? "custom.hybrid_rrf.v1" : "custom.retrieval.v1";
        case XLLM_MEMORY_SCHEME_AUTO:
        default:
            return "auto.retrieval.v1";
    }
}

static const char *xllm__memory_default_embed_profile_id(const xllm_memory *pMemory)
{
    if ( !pMemory ) {
        return "unknown.v1";
    }
    switch ( pMemory->eScheme ) {
        case XLLM_MEMORY_SCHEME_ONNX_E5:
            return "multilingual-e5-small.onnx.v1";
        case XLLM_MEMORY_SCHEME_CUSTOM:
            return xllm__memory_embedder_is_configured(&pMemory->tEmbedder) ? "custom.embedder.v1" : "none.v1";
        case XLLM_MEMORY_SCHEME_BUILTIN_SPARSE:
        case XLLM_MEMORY_SCHEME_AUTO:
        default:
            return "none.v1";
    }
}

static const char *xllm__memory_default_index_profile_id(const xllm_memory *pMemory)
{
    if ( !pMemory ) {
        return "unknown.v1";
    }
    switch ( pMemory->eScheme ) {
        case XLLM_MEMORY_SCHEME_BUILTIN_SPARSE:
            return "sqlite.postings.v1";
        case XLLM_MEMORY_SCHEME_ONNX_E5:
            return pMemory->bVectorTableReady ? "sqlite_vec.cosine.v1" : "memory.cosine.v1";
        case XLLM_MEMORY_SCHEME_CUSTOM:
            return pMemory->bVectorTableReady ? "custom.sqlite_vec.v1" : "custom.memory_index.v1";
        case XLLM_MEMORY_SCHEME_AUTO:
        default:
            return "auto.index.v1";
    }
}

static int xllm__memory_set_profile_text(char **psDest, const char *sValue)
{
    char *sCopy = NULL;

    if ( sValue ) {
        sCopy = xllm__dup_cstr(sValue);
        if ( !sCopy ) {
            return XRT_NET_ERROR;
        }
    }
    xllm__free_cstr(psDest);
    *psDest = sCopy;
    return XRT_NET_OK;
}

static int xllm__memory_record_assign_default_profiles(
    xllm_memory *pMemory,
    xllm__memory_record_entry *pRecord
)
{
    if ( !pMemory || !pRecord ) {
        return XRT_NET_ERROR;
    }
    if ( !pRecord->sMemoryProfileId &&
         xllm__memory_set_profile_text(&pRecord->sMemoryProfileId, pMemory->sMemoryProfileId) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( !pRecord->sRetrievalProfileId &&
         xllm__memory_set_profile_text(&pRecord->sRetrievalProfileId, xllm__memory_default_retrieval_profile_id(pMemory)) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( !pRecord->sEmbedProfileId &&
         xllm__memory_set_profile_text(&pRecord->sEmbedProfileId, xllm__memory_default_embed_profile_id(pMemory)) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( !pRecord->sIndexProfileId &&
         xllm__memory_set_profile_text(&pRecord->sIndexProfileId, xllm__memory_default_index_profile_id(pMemory)) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( pRecord->uProfileVersion == 0u ) {
        pRecord->uProfileVersion = 1u;
    }
    return XRT_NET_OK;
}

static int xllm__memory_chunk_assign_default_profiles(
    xllm_memory *pMemory,
    const xllm__memory_record_entry *pRecord,
    xllm__memory_chunk_entry *pChunk
)
{
    if ( !pMemory || !pRecord || !pChunk ) {
        return XRT_NET_ERROR;
    }
    if ( !pChunk->sMemoryProfileId &&
         xllm__memory_set_profile_text(
             &pChunk->sMemoryProfileId,
             pRecord->sMemoryProfileId ? pRecord->sMemoryProfileId : pMemory->sMemoryProfileId
         ) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( !pChunk->sChunkProfileId &&
         xllm__memory_set_profile_text(&pChunk->sChunkProfileId, xllm__memory_default_chunk_profile_id()) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( !pChunk->sRetrievalProfileId &&
         xllm__memory_set_profile_text(
             &pChunk->sRetrievalProfileId,
             pRecord->sRetrievalProfileId ? pRecord->sRetrievalProfileId : xllm__memory_default_retrieval_profile_id(pMemory)
         ) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( !pChunk->sEmbedProfileId &&
         xllm__memory_set_profile_text(
             &pChunk->sEmbedProfileId,
             pRecord->sEmbedProfileId ? pRecord->sEmbedProfileId : xllm__memory_default_embed_profile_id(pMemory)
         ) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( !pChunk->sIndexProfileId &&
         xllm__memory_set_profile_text(
             &pChunk->sIndexProfileId,
             pRecord->sIndexProfileId ? pRecord->sIndexProfileId : xllm__memory_default_index_profile_id(pMemory)
         ) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( pChunk->uProfileVersion == 0u ) {
        pChunk->uProfileVersion = pRecord->uProfileVersion > 0u ? pRecord->uProfileVersion : 1u;
    }
    return XRT_NET_OK;
}

static int xllm__memory_record_assign_chunk_adjacency(xllm__memory_record_entry *pRecord)
{
    size_t i;

    if ( !pRecord ) {
        return XRT_NET_ERROR;
    }
    for ( i = 0u; i < pRecord->iChunkCount; ++i ) {
        xllm__memory_chunk_entry *pChunk = &pRecord->pChunks[i];

        xllm__free_cstr(&pChunk->sPreviousChunkId);
        xllm__free_cstr(&pChunk->sNextChunkId);
        if ( i > 0u ) {
            pChunk->sPreviousChunkId = xllm__dup_cstr(pRecord->pChunks[i - 1u].sChunkId);
            if ( !pChunk->sPreviousChunkId ) {
                return XRT_NET_ERROR;
            }
        }
        if ( i + 1u < pRecord->iChunkCount ) {
            pChunk->sNextChunkId = xllm__dup_cstr(pRecord->pChunks[i + 1u].sChunkId);
            if ( !pChunk->sNextChunkId ) {
                return XRT_NET_ERROR;
            }
        }
    }
    return XRT_NET_OK;
}

static bool xllm__memory_scheme_is_available(xllm_memory_scheme eScheme)
{
    switch ( eScheme ) {
        case XLLM_MEMORY_SCHEME_BUILTIN_SPARSE:
            return XLLM__MEMORY_HAS_SCHEME_BUILTIN_SPARSE != 0;
        case XLLM_MEMORY_SCHEME_ONNX_E5:
            return XLLM__MEMORY_HAS_SCHEME_ONNX_E5 != 0;
        case XLLM_MEMORY_SCHEME_CUSTOM:
            return XLLM__MEMORY_HAS_SCHEME_CUSTOM != 0;
        case XLLM_MEMORY_SCHEME_AUTO:
        default:
            return false;
    }
}

static bool xllm__memory_try_scheme_from_profile_id(
    const char *sProfileId,
    xllm_memory_scheme *peScheme
)
{
    if ( !sProfileId || !sProfileId[0] || !peScheme ) {
        return false;
    }

    if ( strcmp(sProfileId, "builtin_sparse") == 0 ||
         strcmp(sProfileId, "builtin_sparse.v1") == 0 ) {
        *peScheme = XLLM_MEMORY_SCHEME_BUILTIN_SPARSE;
        return true;
    }
    if ( strcmp(sProfileId, "onnx_e5") == 0 ||
         strcmp(sProfileId, "onnx_e5.v1") == 0 ||
         strcmp(sProfileId, "multilingual-e5-small") == 0 ) {
        *peScheme = XLLM_MEMORY_SCHEME_ONNX_E5;
        return true;
    }
    if ( strcmp(sProfileId, "custom") == 0 ||
         strcmp(sProfileId, "custom.v1") == 0 ) {
        *peScheme = XLLM_MEMORY_SCHEME_CUSTOM;
        return true;
    }

    return false;
}

static int xllm__memory_resolve_scheme(
    const xllm_memory_options *pOptions,
    xllm__memory_scheme_selection *pSelection,
    xllm_error *pError
)
{
    xllm_memory_scheme eRequested;
    xllm_memory_scheme eResolved = XLLM_MEMORY_SCHEME_AUTO;
    xllm_memory_scheme eProfileScheme = XLLM_MEMORY_SCHEME_AUTO;
    bool bHasEmbedder;
    bool bProfileRecognized;

    if ( !pOptions || !pSelection ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory scheme resolution requires options and output");
        return XRT_NET_ERROR;
    }

    memset(pSelection, 0, sizeof(*pSelection));
    eRequested = pOptions->eScheme;
    bHasEmbedder = xllm__memory_embedder_is_configured(&pOptions->tEmbedder);
    bProfileRecognized = xllm__memory_try_scheme_from_profile_id(pOptions->sMemoryProfileId, &eProfileScheme);

    if ( eRequested != XLLM_MEMORY_SCHEME_AUTO && !xllm__memory_scheme_is_available(eRequested) ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INVALID_REQUEST,
            "requested memory scheme is not compiled into this build"
        );
        return XRT_NET_ERROR;
    }

    if ( eRequested != XLLM_MEMORY_SCHEME_AUTO ) {
        eResolved = eRequested;
    } else if ( bProfileRecognized ) {
        eResolved = eProfileScheme;
    }
#if XLLM_MEMORY_SCHEME_MODE == XLLM_MEMORY_SCHEME_MODE_ONNX_E5
    else {
        eResolved = XLLM_MEMORY_SCHEME_ONNX_E5;
    }
#elif XLLM_MEMORY_SCHEME_MODE == XLLM_MEMORY_SCHEME_MODE_BUILTIN_SPARSE
    else {
        eResolved = XLLM_MEMORY_SCHEME_BUILTIN_SPARSE;
    }
#elif XLLM_MEMORY_SCHEME_MODE == XLLM_MEMORY_SCHEME_MODE_CUSTOM
    else {
        eResolved = XLLM_MEMORY_SCHEME_CUSTOM;
    }
#else
    else if ( bHasEmbedder ) {
        eResolved = XLLM_MEMORY_SCHEME_CUSTOM;
    } else {
        eResolved = XLLM_MEMORY_SCHEME_BUILTIN_SPARSE;
    }
#endif

    if ( !xllm__memory_scheme_is_available(eResolved) ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INVALID_REQUEST,
            "resolved memory scheme is not available in this build"
        );
        return XRT_NET_ERROR;
    }

    if ( bProfileRecognized && eResolved != eProfileScheme ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INVALID_REQUEST,
            "memory profile does not match the selected memory scheme"
        );
        return XRT_NET_ERROR;
    }

    if ( pOptions->sMemoryProfileId && pOptions->sMemoryProfileId[0] &&
         !bProfileRecognized && eResolved != XLLM_MEMORY_SCHEME_CUSTOM ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INVALID_REQUEST,
            "unknown memory profile id for the selected memory scheme"
        );
        return XRT_NET_ERROR;
    }

    if ( eResolved == XLLM_MEMORY_SCHEME_BUILTIN_SPARSE && bHasEmbedder ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INVALID_REQUEST,
            "builtin_sparse does not accept an explicit embedder"
        );
        return XRT_NET_ERROR;
    }

    pSelection->eScheme = eResolved;
    pSelection->sResolvedProfileId =
        (pOptions->sMemoryProfileId && pOptions->sMemoryProfileId[0])
            ? pOptions->sMemoryProfileId
            : xllm__memory_default_profile_id(eResolved);
    pSelection->bAutoCreateBuiltinEmbedder =
        (eResolved == XLLM_MEMORY_SCHEME_ONNX_E5) && !bHasEmbedder;
    return XRT_NET_OK;
}

static const char *xllm__memory_scope_name(xllm_memory_scope eScope)
{
    switch ( eScope ) {
        case XLLM_MEMORY_SCOPE_MEMORY:
            return "memory";
        case XLLM_MEMORY_SCOPE_KNOWLEDGE:
            return "knowledge";
        default:
            return "any";
    }
}

static xllm_context_block_kind xllm__memory_scope_to_context_kind(xllm_memory_scope eScope)
{
    switch ( eScope ) {
        case XLLM_MEMORY_SCOPE_KNOWLEDGE:
            return XLLM_CONTEXT_KNOWLEDGE;
        case XLLM_MEMORY_SCOPE_MEMORY:
        default:
            return XLLM_CONTEXT_MEMORY;
    }
}

static const char *xllm__memory_role_name(xllm_role eRole)
{
    switch ( eRole ) {
        case XLLM_ROLE_SYSTEM:
            return "system";
        case XLLM_ROLE_USER:
            return "user";
        case XLLM_ROLE_ASSISTANT:
            return "assistant";
        case XLLM_ROLE_TOOL:
            return "tool";
        default:
            return "message";
    }
}

static const char *xllm__memory_context_kind_name(xllm_context_block_kind eKind)
{
    switch ( eKind ) {
        case XLLM_CONTEXT_SYSTEM:
            return "system";
        case XLLM_CONTEXT_SESSION_SUMMARY:
            return "session_summary";
        case XLLM_CONTEXT_HISTORY:
            return "history";
        case XLLM_CONTEXT_MEMORY:
            return "memory";
        case XLLM_CONTEXT_KNOWLEDGE:
            return "knowledge";
        case XLLM_CONTEXT_USER:
            return "user";
        case XLLM_CONTEXT_TOOL_RESULT:
            return "tool_result";
        default:
            return "context";
    }
}

static const char *xllm__memory_response_status_name(xllm_response_status eStatus)
{
    switch ( eStatus ) {
        case XLLM_STATUS_COMPLETED:
            return "completed";
        case XLLM_STATUS_INCOMPLETE:
            return "incomplete";
        case XLLM_STATUS_TOOL_CALL_REQUIRED:
            return "tool_call_required";
        case XLLM_STATUS_REFUSED:
            return "refused";
        case XLLM_STATUS_CONTENT_FILTERED:
            return "content_filtered";
        case XLLM_STATUS_CANCELLED:
            return "cancelled";
        case XLLM_STATUS_ERRORED:
            return "errored";
        default:
            return "unknown";
    }
}

static void xllm__memory_text_builder_init(xllm__memory_text_builder *pBuilder)
{
    if ( !pBuilder ) {
        return;
    }

    memset(pBuilder, 0, sizeof(*pBuilder));
}

static void xllm__memory_text_builder_reset(xllm__memory_text_builder *pBuilder)
{
    if ( !pBuilder ) {
        return;
    }

    if ( pBuilder->sText ) {
        xrtFree(pBuilder->sText);
    }
    memset(pBuilder, 0, sizeof(*pBuilder));
}

static int xllm__memory_text_builder_reserve(
    xllm__memory_text_builder *pBuilder,
    size_t iExtra
)
{
    size_t iRequired;
    size_t iCapacity;
    char *sNewText;

    if ( !pBuilder ) {
        return XRT_NET_ERROR;
    }

    iRequired = pBuilder->iLength + iExtra + 1u;
    if ( iRequired <= pBuilder->iCapacity ) {
        return XRT_NET_OK;
    }

    iCapacity = (pBuilder->iCapacity > 0u) ? pBuilder->iCapacity : 256u;
    while ( iCapacity < iRequired ) {
        if ( iCapacity > (SIZE_MAX / 2u) ) {
            iCapacity = iRequired;
            break;
        }
        iCapacity *= 2u;
    }

    sNewText = (char *)xrtRealloc(pBuilder->sText, iCapacity);
    if ( !sNewText ) {
        return XRT_NET_ERROR;
    }

    pBuilder->sText = sNewText;
    pBuilder->iCapacity = iCapacity;
    return XRT_NET_OK;
}

static int xllm__memory_text_builder_append_n(
    xllm__memory_text_builder *pBuilder,
    const char *sText,
    size_t iTextLength
)
{
    if ( !pBuilder || !sText || iTextLength == 0u ) {
        return XRT_NET_OK;
    }
    if ( xllm__memory_text_builder_reserve(pBuilder, iTextLength) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    memcpy(pBuilder->sText + pBuilder->iLength, sText, iTextLength);
    pBuilder->iLength += iTextLength;
    pBuilder->sText[pBuilder->iLength] = '\0';
    return XRT_NET_OK;
}

static int xllm__memory_text_builder_append_cstr(
    xllm__memory_text_builder *pBuilder,
    const char *sText
)
{
    return xllm__memory_text_builder_append_n(
        pBuilder,
        sText,
        sText ? strlen(sText) : 0u
    );
}

static int xllm__memory_text_builder_append_i32(
    xllm__memory_text_builder *pBuilder,
    int32 iValue
)
{
    char sBuffer[32];
    int iWritten = snprintf(sBuffer, sizeof(sBuffer), "%d", (int)iValue);
    if ( iWritten < 0 ) {
        return XRT_NET_ERROR;
    }
    return xllm__memory_text_builder_append_n(pBuilder, sBuffer, (size_t)iWritten);
}

static char *xllm__memory_text_builder_take(xllm__memory_text_builder *pBuilder)
{
    char *sText;

    if ( !pBuilder ) {
        return NULL;
    }

    sText = pBuilder->sText;
    pBuilder->sText = NULL;
    pBuilder->iLength = 0u;
    pBuilder->iCapacity = 0u;
    return sText;
}

static int xllm__memory_append_part_text(
    xllm__memory_text_builder *pBuilder,
    const xllm_content_part *pPart
)
{
    if ( !pBuilder || !pPart ) {
        return XRT_NET_ERROR;
    }

    switch ( pPart->eKind ) {
        case XLLM_PART_TEXT:
        case XLLM_PART_JSON:
            if ( pPart->as.tSource.eKind == XLLM_SOURCE_INLINE_TEXT && pPart->as.tSource.as.sText ) {
                return xllm__memory_text_builder_append_cstr(pBuilder, pPart->as.tSource.as.sText);
            }
            return xllm__memory_text_builder_append_cstr(
                pBuilder,
                (pPart->eKind == XLLM_PART_JSON) ? "[json]" : "[text]"
            );
        case XLLM_PART_IMAGE:
            return xllm__memory_text_builder_append_cstr(pBuilder, "[image]");
        case XLLM_PART_FILE:
            return xllm__memory_text_builder_append_cstr(pBuilder, "[file]");
        case XLLM_PART_AUDIO:
            return xllm__memory_text_builder_append_cstr(pBuilder, "[audio]");
        case XLLM_PART_VIDEO:
            return xllm__memory_text_builder_append_cstr(pBuilder, "[video]");
        default:
            return xllm__memory_text_builder_append_cstr(pBuilder, "[part]");
    }
}

static int xllm__memory_append_message_line(
    xllm__memory_text_builder *pBuilder,
    const xllm_message *pMessage
)
{
    size_t i;
    bool bHasContent = false;

    if ( !pBuilder || !pMessage ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__memory_text_builder_append_cstr(pBuilder, xllm__memory_role_name(pMessage->eRole)) != XRT_NET_OK ||
         xllm__memory_text_builder_append_cstr(pBuilder, ": ") != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    if ( pMessage->eRole == XLLM_ROLE_TOOL ) {
        if ( pMessage->sToolName && pMessage->sToolName[0] ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, "tool=") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, pMessage->sToolName) != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, " ") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
        if ( pMessage->sToolCallId && pMessage->sToolCallId[0] ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, "call_id=") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, pMessage->sToolCallId) != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, " ") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
    }

    for ( i = 0u; i < pMessage->iToolCallCount; ++i ) {
        const xllm_tool_call *pToolCall = &pMessage->pToolCalls[i];

        if ( bHasContent && xllm__memory_text_builder_append_cstr(pBuilder, " | ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__memory_text_builder_append_cstr(pBuilder, "tool_call ") != XRT_NET_OK ||
             xllm__memory_text_builder_append_cstr(
                 pBuilder,
                 (pToolCall->sToolName && pToolCall->sToolName[0]) ? pToolCall->sToolName : pToolCall->sToolId
             ) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( pToolCall->sArgumentsJson && pToolCall->sArgumentsJson[0] ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, "(") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, pToolCall->sArgumentsJson) != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, ")") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
        bHasContent = true;
    }

    for ( i = 0u; i < pMessage->iPartCount; ++i ) {
        if ( bHasContent && xllm__memory_text_builder_append_cstr(pBuilder, " | ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__memory_append_part_text(pBuilder, &pMessage->pParts[i]) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        bHasContent = true;
    }

    if ( !bHasContent && xllm__memory_text_builder_append_cstr(pBuilder, "(empty)") != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    return xllm__memory_text_builder_append_cstr(pBuilder, "\n");
}

static int xllm__memory_append_message_query_text(
    xllm__memory_text_builder *pBuilder,
    const xllm_message *pMessage
)
{
    size_t i;
    bool bHasContent = false;

    if ( !pBuilder || !pMessage ) {
        return XRT_NET_ERROR;
    }

    if ( pMessage->eRole == XLLM_ROLE_TOOL ) {
        if ( pMessage->sToolName && pMessage->sToolName[0] ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, "tool=") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, pMessage->sToolName) != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
            bHasContent = true;
        }
        if ( pMessage->sToolCallId && pMessage->sToolCallId[0] ) {
            if ( bHasContent && xllm__memory_text_builder_append_cstr(pBuilder, " ") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
            if ( xllm__memory_text_builder_append_cstr(pBuilder, "call_id=") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, pMessage->sToolCallId) != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
            bHasContent = true;
        }
    }

    for ( i = 0u; i < pMessage->iToolCallCount; ++i ) {
        const xllm_tool_call *pToolCall = &pMessage->pToolCalls[i];

        if ( bHasContent && xllm__memory_text_builder_append_cstr(pBuilder, " | ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__memory_text_builder_append_cstr(pBuilder, "tool_call ") != XRT_NET_OK ||
             xllm__memory_text_builder_append_cstr(
                 pBuilder,
                 (pToolCall->sToolName && pToolCall->sToolName[0]) ? pToolCall->sToolName : pToolCall->sToolId
             ) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( pToolCall->sArgumentsJson && pToolCall->sArgumentsJson[0] ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, "(") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, pToolCall->sArgumentsJson) != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, ")") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
        bHasContent = true;
    }

    for ( i = 0u; i < pMessage->iPartCount; ++i ) {
        if ( bHasContent && xllm__memory_text_builder_append_cstr(pBuilder, " | ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__memory_append_part_text(pBuilder, &pMessage->pParts[i]) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        bHasContent = true;
    }

    if ( !bHasContent ) {
        return xllm__memory_text_builder_append_cstr(pBuilder, "(empty)");
    }

    return XRT_NET_OK;
}

static int xllm__memory_append_context_blocks(
    xllm__memory_text_builder *pBuilder,
    const xllm_turn *pTurn
)
{
    size_t i;

    if ( !pBuilder || !pTurn ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < pTurn->iContextBlockCount; ++i ) {
        const xllm_context_block *pBlock = &pTurn->pContextBlocks[i];
        size_t j;

        if ( xllm__memory_text_builder_append_cstr(pBuilder, "context[") != XRT_NET_OK ||
             xllm__memory_text_builder_append_cstr(pBuilder, xllm__memory_context_kind_name(pBlock->eKind)) != XRT_NET_OK ||
             xllm__memory_text_builder_append_cstr(pBuilder, "]") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( pBlock->iPriority != 0 ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, " priority=") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_i32(pBuilder, pBlock->iPriority) != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
        if ( pBlock->bPinned ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, " pinned=true") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
        if ( xllm__memory_text_builder_append_cstr(pBuilder, "\n") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }

        for ( j = 0u; j < pBlock->iMessageCount; ++j ) {
            if ( xllm__memory_append_message_line(pBuilder, &pBlock->pMessages[j]) != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
    }

    return XRT_NET_OK;
}

static int xllm__memory_append_response_outputs(
    xllm__memory_text_builder *pBuilder,
    const xllm_response *pResponse,
    bool bIncludeThinking
)
{
    size_t i;
    bool bAppended = false;

    if ( !pBuilder || !pResponse ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < pResponse->iOutputCount; ++i ) {
        const xllm_output_item *pOutput = &pResponse->pOutputs[i];

        switch ( pOutput->eKind ) {
            case XLLM_OUTPUT_MESSAGE: {
                xllm_message tMessage;
                memset(&tMessage, 0, sizeof(tMessage));
                tMessage.eRole = XLLM_ROLE_ASSISTANT;
                tMessage.pParts = pOutput->as.tMessage.pParts;
                tMessage.iPartCount = pOutput->as.tMessage.iPartCount;
                if ( xllm__memory_append_message_line(pBuilder, &tMessage) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                bAppended = true;
                break;
            }
            case XLLM_OUTPUT_TOOL_CALL: {
                xllm_tool_call tToolCall;
                xllm_message tMessage;
                memset(&tToolCall, 0, sizeof(tToolCall));
                memset(&tMessage, 0, sizeof(tMessage));
                tToolCall.sCallId = pOutput->as.tToolCall.sCallId;
                tToolCall.sToolId = pOutput->as.tToolCall.sToolId;
                tToolCall.sToolName = pOutput->as.tToolCall.sToolName;
                tToolCall.sArgumentsJson = pOutput->as.tToolCall.sArgumentsJson;
                tMessage.eRole = XLLM_ROLE_ASSISTANT;
                tMessage.pToolCalls = &tToolCall;
                tMessage.iToolCallCount = 1u;
                if ( xllm__memory_append_message_line(pBuilder, &tMessage) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                bAppended = true;
                break;
            }
            case XLLM_OUTPUT_REFUSAL:
                if ( pOutput->as.tRefusal.sText && pOutput->as.tRefusal.sText[0] ) {
                    if ( xllm__memory_text_builder_append_cstr(pBuilder, "assistant: refusal ") != XRT_NET_OK ||
                         xllm__memory_text_builder_append_cstr(pBuilder, pOutput->as.tRefusal.sText) != XRT_NET_OK ||
                         xllm__memory_text_builder_append_cstr(pBuilder, "\n") != XRT_NET_OK ) {
                        return XRT_NET_ERROR;
                    }
                    bAppended = true;
                }
                break;
            case XLLM_OUTPUT_THINKING:
                if ( bIncludeThinking && pOutput->as.tThinking.sText && pOutput->as.tThinking.sText[0] ) {
                    if ( xllm__memory_text_builder_append_cstr(pBuilder, "assistant_thinking: ") != XRT_NET_OK ||
                         xllm__memory_text_builder_append_cstr(pBuilder, pOutput->as.tThinking.sText) != XRT_NET_OK ||
                         xllm__memory_text_builder_append_cstr(pBuilder, "\n") != XRT_NET_OK ) {
                        return XRT_NET_ERROR;
                    }
                    bAppended = true;
                }
                break;
            default:
                break;
        }
    }

    if ( !bAppended ) {
        const char *sText = xllm_response_get_text(pResponse);
        if ( sText && sText[0] ) {
            if ( xllm__memory_text_builder_append_cstr(pBuilder, "assistant: ") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, sText) != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(pBuilder, "\n") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
    }

    return XRT_NET_OK;
}

static bool xllm__memory_table_set_owned_text(
    xvalue tTable,
    const char *sKey,
    const char *sValue
)
{
    str sCopy;
    xvalue tText;

    if ( !tTable || xvoType(tTable) != XVO_DT_TABLE || !sKey ) {
        return false;
    }

    if ( !sValue || !sValue[0] ) {
        return xvoTableSetText(tTable, (str)sKey, 0u, (str)"", 0u, FALSE);
    }

    sCopy = xrtCopyStr((str)sValue, 0u);
    if ( !sCopy ) {
        return false;
    }

    tText = xvoCreateText((ptr)sCopy, (uint32)strlen((const char *)sCopy), TRUE);
    if ( !tText ) {
        xrtFree(sCopy);
        return false;
    }

    if ( !xvoTableSetValue(tTable, (str)sKey, 0u, tText, TRUE) ) {
        xvoUnref(tText);
        return false;
    }

    return true;
}

typedef struct {
    xvalue tDestTable;
    bool bFailed;
} xllm__memory_shared_table_copy_state;

static bool xllm__memory_shared_table_copy_proc(
    Dict_Key *pKey,
    xvalue *ppVal,
    xllm__memory_shared_table_copy_state *pState
)
{
    xvalue tCopy;

    if ( !pKey || !ppVal || !pState || pState->bFailed ) {
        return FALSE;
    }

    tCopy = xvoDeepCopy(ppVal[0]);
    if ( !tCopy && ppVal[0] ) {
        tCopy = xvoCopy(ppVal[0]);
    }
    if ( ppVal[0] && !tCopy ) {
        pState->bFailed = true;
        return FALSE;
    }

    if ( !xvoTableSetValue(pState->tDestTable, pKey->Key, pKey->KeyLen, tCopy, TRUE) ) {
        if ( tCopy ) {
            xvoUnref(tCopy);
        }
        pState->bFailed = true;
    }

    return FALSE;
}

static xvalue xllm__memory_create_shared_table_copy(xvalue tSourceTable)
{
    xvalue tDestTable;
    xllm__memory_shared_table_copy_state tState;

    /* turn-response metadata can be created on worker threads and read later on the caller thread */
    tDestTable = xvoCreateTableEx(XRT_OBJMODE_SHARED);
    if ( !tDestTable ) {
        return 0;
    }

    if ( !tSourceTable || xvoType(tSourceTable) != XVO_DT_TABLE ) {
        return tDestTable;
    }

    memset(&tState, 0, sizeof(tState));
    tState.tDestTable = tDestTable;
    xrtDictWalk(tSourceTable->vTable, (ptr)xllm__memory_shared_table_copy_proc, &tState);
    if ( tState.bFailed ) {
        xvoUnref(tDestTable);
        return 0;
    }

    return tDestTable;
}

static xvalue xllm__memory_make_turn_response_metadata(
    xvalue tUserMetadata,
    const xllm_memory_ingest_turn_response_options *pOptions,
    int64 iCreatedAtUnix,
    int64 iUpdatedAtUnix
)
{
    xvalue tMetadata = 0;
    xllm_memory_extraction_policy eExtractionPolicy =
        xllm__memory_resolve_extraction_policy(
            pOptions ? pOptions->eExtractionPolicy : XLLM_MEMORY_EXTRACTION_POLICY_DEFAULT
        );
    uint32 uTurnMessageCount = 0u;
    uint32 uTurnContextBlockCount = 0u;
    uint32 uResponseOutputCount = 0u;
    uint32 uResponseToolCallCount = 0u;
    bool bHasSystemPrompt = false;

    if ( pOptions && pOptions->pTurn ) {
        uTurnMessageCount = (uint32)pOptions->pTurn->iMessageCount;
        uTurnContextBlockCount = (uint32)pOptions->pTurn->iContextBlockCount;
        bHasSystemPrompt = pOptions->pTurn->sSystemPrompt && pOptions->pTurn->sSystemPrompt[0];
    }
    if ( pOptions && pOptions->pResponse ) {
        uResponseOutputCount = (uint32)pOptions->pResponse->iOutputCount;
        uResponseToolCallCount = (uint32)xllm_response_get_tool_call_count(pOptions->pResponse);
    }

    tMetadata = xllm__memory_create_shared_table_copy(tUserMetadata);
    if ( !tMetadata ) {
        return 0;
    }

    if ( !xvoTableSetText(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_CONVERSATION_KIND, 0u, (str)"turn_response", 0u, FALSE) ||
         !xvoTableSetText(
             tMetadata,
             (str)XLLM__MEMORY_METADATA_KEY_MEMORY_TYPE,
             0u,
             (str)"conversation.turn_response.v1",
             0u,
             FALSE
         ) ||
         !xvoTableSetText(
             tMetadata,
             (str)XLLM__MEMORY_METADATA_KEY_EXTRACTION_POLICY,
             0u,
             (str)xllm__memory_extraction_policy_name(eExtractionPolicy),
             0u,
             FALSE
         ) ||
         !xllm__memory_table_set_owned_text(
             tMetadata,
             XLLM__MEMORY_METADATA_KEY_CONVERSATION_ID,
             (pOptions && pOptions->sConversationId) ? pOptions->sConversationId : ""
         ) ||
         !xllm__memory_table_set_owned_text(
             tMetadata,
             XLLM__MEMORY_METADATA_KEY_TURN_ID,
             (pOptions && pOptions->sTurnId) ? pOptions->sTurnId : ""
         ) ||
         !xvoTableSetInt(
             tMetadata,
             (str)XLLM__MEMORY_METADATA_KEY_STABLE_IDENTITY,
             0u,
             (pOptions && pOptions->bUseStableIdentity) ? 1 : 0
         ) ||
         ((iCreatedAtUnix > 0) &&
          !xvoTableSetInt(
              tMetadata,
              (str)XLLM__MEMORY_METADATA_KEY_CREATED_AT_UNIX,
              0u,
              iCreatedAtUnix
          )) ||
         ((iUpdatedAtUnix > 0) &&
          !xvoTableSetInt(
              tMetadata,
              (str)XLLM__MEMORY_METADATA_KEY_UPDATED_AT_UNIX,
              0u,
              iUpdatedAtUnix
          )) ||
         ((pOptions && pOptions->iPriority != 0) &&
          !xvoTableSetInt(
              tMetadata,
              (str)XLLM__MEMORY_METADATA_KEY_PRIORITY,
              0u,
              (int64)pOptions->iPriority
          )) ||
         ((pOptions && pOptions->iExpiresAtUnix > 0) &&
          !xvoTableSetInt(
              tMetadata,
              (str)XLLM__MEMORY_METADATA_KEY_EXPIRES_AT_UNIX,
              0u,
              pOptions->iExpiresAtUnix
          )) ||
         !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_TURN_MESSAGE_COUNT, 0u, (int64)uTurnMessageCount) ||
         !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_TURN_CONTEXT_BLOCK_COUNT, 0u, (int64)uTurnContextBlockCount) ||
         !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_HAS_SYSTEM_PROMPT, 0u, bHasSystemPrompt ? 1 : 0) ||
         !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_RESPONSE_OUTPUT_COUNT, 0u, (int64)uResponseOutputCount) ||
         !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_RESPONSE_TOOL_CALL_COUNT, 0u, (int64)uResponseToolCallCount) ||
         !xvoTableSetText(
             tMetadata,
             (str)XLLM__MEMORY_METADATA_KEY_RESPONSE_STATUS,
             0u,
             (str)((pOptions && pOptions->pResponse) ? xllm__memory_response_status_name(pOptions->pResponse->eStatus) : "none"),
             0u,
             FALSE
         ) ||
         !xvoTableSetInt(
             tMetadata,
             (str)XLLM__MEMORY_METADATA_KEY_INCLUDE_CONTEXT_BLOCKS,
             0u,
             (pOptions && pOptions->bIncludeContextBlocks) ? 1 : 0
         ) ||
         !xvoTableSetInt(
             tMetadata,
             (str)XLLM__MEMORY_METADATA_KEY_INCLUDE_THINKING,
             0u,
             (pOptions && pOptions->bIncludeThinking) ? 1 : 0
         ) ) {
        xvoUnref(tMetadata);
        return 0;
    }

    return tMetadata;
}

static char *xllm__memory_make_turn_response_source_uri_from_suffix(const char *sSuffix)
{
    size_t iPrefixLength;
    size_t iSuffixLength;
    char *sSourceUri;

    if ( !sSuffix || !sSuffix[0] ) {
        return NULL;
    }

    iPrefixLength = strlen(XLLM__MEMORY_CONVERSATION_SOURCE_URI_PREFIX);
    iSuffixLength = strlen(sSuffix);
    sSourceUri = (char *)xrtCalloc(iPrefixLength + iSuffixLength + 1u, sizeof(char));
    if ( !sSourceUri ) {
        return NULL;
    }

    memcpy(sSourceUri, XLLM__MEMORY_CONVERSATION_SOURCE_URI_PREFIX, iPrefixLength);
    memcpy(sSourceUri + iPrefixLength, sSuffix, iSuffixLength);
    return sSourceUri;
}

static char *xllm__memory_make_turn_response_stable_source_suffix(
    const xllm_memory_ingest_turn_response_options *pOptions
)
{
    size_t iConversationLength;
    size_t iTurnLength;
    char *sSuffix;

    if ( !pOptions ) {
        return NULL;
    }
    if ( !pOptions->bUseStableIdentity ) {
        return NULL;
    }
    if ( !pOptions->sConversationId || !pOptions->sConversationId[0] ) {
        return NULL;
    }

    iConversationLength = strlen(pOptions->sConversationId);
    iTurnLength = (pOptions->sTurnId && pOptions->sTurnId[0]) ? strlen(pOptions->sTurnId) : 0u;
    sSuffix = (char *)xrtCalloc(iConversationLength + (iTurnLength > 0u ? (1u + iTurnLength) : 0u) + 1u, sizeof(char));
    if ( !sSuffix ) {
        return NULL;
    }

    memcpy(sSuffix, pOptions->sConversationId, iConversationLength);
    if ( iTurnLength > 0u ) {
        sSuffix[iConversationLength] = '/';
        memcpy(sSuffix + iConversationLength + 1u, pOptions->sTurnId, iTurnLength);
    }
    return sSuffix;
}

static char *xllm__memory_make_turn_response_source_uri(
    const xllm_memory_ingest_turn_response_options *pOptions,
    const char *sRecordId
)
{
    char *sStableSuffix = NULL;
    char *sSourceUri = NULL;

    if ( pOptions && pOptions->sSourceUri && pOptions->sSourceUri[0] ) {
        return xllm__dup_cstr(pOptions->sSourceUri);
    }

    sStableSuffix = xllm__memory_make_turn_response_stable_source_suffix(pOptions);
    if ( sStableSuffix ) {
        sSourceUri = xllm__memory_make_turn_response_source_uri_from_suffix(sStableSuffix);
        xllm__free_cstr(&sStableSuffix);
        return sSourceUri;
    }

    if ( !sRecordId || !sRecordId[0] ) {
        return NULL;
    }
    return xllm__memory_make_turn_response_source_uri_from_suffix(sRecordId);
}

static char *xllm__memory_make_turn_response_record_id(
    const xllm_memory_ingest_turn_response_options *pOptions,
    const char *sSourceUri
)
{
    char sBuffer[96];
    uint64 uNowMs;
    uint64 uRand;

    if ( pOptions && pOptions->sRecordId && pOptions->sRecordId[0] ) {
        return xllm__dup_cstr(pOptions->sRecordId);
    }

    if ( pOptions && pOptions->bUseStableIdentity && sSourceUri && sSourceUri[0] ) {
        uint64 uHash = xllm__memory_hash_namespace(sSourceUri);
        snprintf(
            sBuffer,
            sizeof(sBuffer),
            "conversation:%08x%08x",
            (unsigned)(uHash >> 32u),
            (unsigned)(uHash & 0xffffffffu)
        );
        return xllm__dup_cstr(sBuffer);
    }

    uNowMs = xllm__memory_now_ms();
    uRand = xrtRand64();
    snprintf(
        sBuffer,
        sizeof(sBuffer),
        "conversation_%llu_%08x%08x",
        (unsigned long long)uNowMs,
        (unsigned)(uRand >> 32),
        (unsigned)uRand
    );
    return xllm__dup_cstr(sBuffer);
}

static int64 xllm__memory_lookup_record_metadata_int(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId,
    const char *sMetadataKey
)
{
    int64 iValue = 0;
    size_t i;

    if ( !pMemory || !sRecordId || !sRecordId[0] || !sMetadataKey || !sMetadataKey[0] ) {
        return 0;
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        if ( pMemory->pRecords[i].eScope == eScope &&
             pMemory->pRecords[i].sRecordId &&
             strcmp(pMemory->pRecords[i].sRecordId, sRecordId) == 0 ) {
            if ( pMemory->pRecords[i].tMetadata && xvoType(pMemory->pRecords[i].tMetadata) == XVO_DT_TABLE ) {
                iValue = xvoTableGetInt(pMemory->pRecords[i].tMetadata, (str)sMetadataKey, 0u);
            }
            break;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    return iValue;
}

static char *xllm__memory_build_turn_response_transcript(
    const xllm_memory_ingest_turn_response_options *pOptions,
    xllm_error *pError
)
{
    xllm__memory_text_builder tBuilder;

    if ( !pOptions || (!pOptions->pTurn && !pOptions->pResponse) ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "turn_response ingest requires a turn, a response, or both");
        return NULL;
    }

    xllm__memory_text_builder_init(&tBuilder);

    if ( pOptions->pTurn ) {
        size_t i;

        if ( pOptions->bIncludeSystemPrompt &&
             pOptions->pTurn->sSystemPrompt &&
             pOptions->pTurn->sSystemPrompt[0] ) {
            if ( xllm__memory_text_builder_append_cstr(&tBuilder, "system: ") != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(&tBuilder, pOptions->pTurn->sSystemPrompt) != XRT_NET_OK ||
                 xllm__memory_text_builder_append_cstr(&tBuilder, "\n") != XRT_NET_OK ) {
                goto fail;
            }
        }

        if ( pOptions->bIncludeContextBlocks &&
             pOptions->pTurn->pContextBlocks &&
             pOptions->pTurn->iContextBlockCount > 0u &&
             xllm__memory_append_context_blocks(&tBuilder, pOptions->pTurn) != XRT_NET_OK ) {
            goto fail;
        }

        for ( i = 0u; i < pOptions->pTurn->iMessageCount; ++i ) {
            if ( xllm__memory_append_message_line(&tBuilder, &pOptions->pTurn->pMessages[i]) != XRT_NET_OK ) {
                goto fail;
            }
        }
    }

    if ( pOptions->pResponse &&
         xllm__memory_append_response_outputs(&tBuilder, pOptions->pResponse, pOptions->bIncludeThinking) != XRT_NET_OK ) {
        goto fail;
    }

    if ( tBuilder.iLength == 0u ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "turn_response ingest produced empty transcript");
        goto fail;
    }

    return xllm__memory_text_builder_take(&tBuilder);

fail:
    if ( !pError || !pError->sMessage ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build turn_response transcript");
    }
    xllm__memory_text_builder_reset(&tBuilder);
    return NULL;
}

static int xllm__memory_dup_query_text(
    const char *sText,
    size_t iTextLength,
    uint32 uMaxQueryChars,
    char **psQuery,
    xllm_error *pError
)
{
    size_t iStart = 0u;
    size_t iEnd = iTextLength;
    char *sQuery;

    if ( !sText || !psQuery ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory turn search/apply requires query text");
        return XRT_NET_ERROR;
    }

    *psQuery = NULL;
    if ( uMaxQueryChars > 0u && iTextLength > (size_t)uMaxQueryChars ) {
        iStart = iTextLength - (size_t)uMaxQueryChars;
    }
    while ( iStart < iEnd && isspace((unsigned char)sText[iStart]) ) {
        ++iStart;
    }
    while ( iEnd > iStart && isspace((unsigned char)sText[iEnd - 1u]) ) {
        --iEnd;
    }
    if ( iEnd <= iStart ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory turn search/apply produced empty query");
        return XRT_NET_ERROR;
    }

    sQuery = (char *)xrtCalloc((iEnd - iStart) + 1u, sizeof(char));
    if ( !sQuery ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory turn search query");
        return XRT_NET_ERROR;
    }
    memcpy(sQuery, sText + iStart, iEnd - iStart);
    sQuery[iEnd - iStart] = '\0';
    *psQuery = sQuery;
    return XRT_NET_OK;
}

static int xllm__memory_build_search_query_from_turn(
    const xllm_turn *pTurn,
    const xllm_memory_turn_search_apply_options *pOptions,
    char **psQuery,
    xllm_error *pError
)
{
    xllm_memory_turn_search_apply_options tDefaultOptions;
    const xllm_memory_turn_search_apply_options *pUseOptions = pOptions;
    xllm__memory_text_builder tBuilder;
    bool bAppended = false;
    size_t i;
    int iStatus = XRT_NET_ERROR;

    if ( !pTurn || !psQuery ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory turn search/apply requires source turn");
        return XRT_NET_ERROR;
    }

    *psQuery = NULL;
    if ( !pUseOptions ) {
        xllm_memory_turn_search_apply_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    if ( pUseOptions->tSearchOptions.sQuery && pUseOptions->tSearchOptions.sQuery[0] ) {
        return xllm__memory_dup_query_text(
            pUseOptions->tSearchOptions.sQuery,
            strlen(pUseOptions->tSearchOptions.sQuery),
            pUseOptions->uMaxQueryChars,
            psQuery,
            pError
        );
    }

    xllm__memory_text_builder_init(&tBuilder);

    if ( pUseOptions->bIncludeSystemPrompt &&
         pTurn->sSystemPrompt &&
         pTurn->sSystemPrompt[0] ) {
        if ( xllm__memory_text_builder_append_cstr(&tBuilder, "system: ") != XRT_NET_OK ||
             xllm__memory_text_builder_append_cstr(&tBuilder, pTurn->sSystemPrompt) != XRT_NET_OK ||
             xllm__memory_text_builder_append_cstr(&tBuilder, "\n") != XRT_NET_OK ) {
            goto oom;
        }
        bAppended = true;
    }

    if ( pUseOptions->bIncludeContextBlocks && pTurn->iContextBlockCount > 0u ) {
        if ( xllm__memory_append_context_blocks(&tBuilder, pTurn) != XRT_NET_OK ) {
            goto oom;
        }
        bAppended = true;
    }

    switch ( pUseOptions->eQueryMode ) {
        case XLLM_MEMORY_TURN_QUERY_ALL_USER_TEXT:
            for ( i = 0u; i < pTurn->iMessageCount; ++i ) {
                if ( pTurn->pMessages[i].eRole != XLLM_ROLE_USER ) {
                    continue;
                }
                if ( bAppended && xllm__memory_text_builder_append_cstr(&tBuilder, "\n") != XRT_NET_OK ) {
                    goto oom;
                }
                if ( xllm__memory_append_message_query_text(&tBuilder, &pTurn->pMessages[i]) != XRT_NET_OK ) {
                    goto oom;
                }
                bAppended = true;
            }
            break;
        case XLLM_MEMORY_TURN_QUERY_VISIBLE_TEXT:
            for ( i = 0u; i < pTurn->iMessageCount; ++i ) {
                if ( xllm__memory_append_message_line(&tBuilder, &pTurn->pMessages[i]) != XRT_NET_OK ) {
                    goto oom;
                }
                bAppended = true;
            }
            break;
        case XLLM_MEMORY_TURN_QUERY_LAST_USER_TEXT:
        default:
            for ( i = pTurn->iMessageCount; i > 0u; --i ) {
                if ( pTurn->pMessages[i - 1u].eRole != XLLM_ROLE_USER ) {
                    continue;
                }
                if ( bAppended && xllm__memory_text_builder_append_cstr(&tBuilder, "\n") != XRT_NET_OK ) {
                    goto oom;
                }
                if ( xllm__memory_append_message_query_text(&tBuilder, &pTurn->pMessages[i - 1u]) != XRT_NET_OK ) {
                    goto oom;
                }
                bAppended = true;
                break;
            }
            break;
    }

    if ( !bAppended || tBuilder.iLength == 0u ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory turn search/apply produced empty query");
        goto cleanup;
    }

    iStatus = xllm__memory_dup_query_text(
        tBuilder.sText,
        tBuilder.iLength,
        pUseOptions->uMaxQueryChars,
        psQuery,
        pError
    );
    goto cleanup;

oom:
    xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build memory turn search query");

cleanup:
    xllm__memory_text_builder_reset(&tBuilder);
    return iStatus;
}

static void xllm__memory_chunk_free(xllm__memory_chunk_entry *pChunk)
{
    if ( !pChunk ) {
        return;
    }

    xllm__free_cstr(&pChunk->sChunkId);
    xllm__free_cstr(&pChunk->sText);
    xllm__free_cstr(&pChunk->sMemoryProfileId);
    xllm__free_cstr(&pChunk->sChunkProfileId);
    xllm__free_cstr(&pChunk->sRetrievalProfileId);
    xllm__free_cstr(&pChunk->sEmbedProfileId);
    xllm__free_cstr(&pChunk->sIndexProfileId);
    xllm__free_cstr(&pChunk->sPreviousChunkId);
    xllm__free_cstr(&pChunk->sNextChunkId);
    if ( pChunk->pfEmbedding ) {
        xrtFree(pChunk->pfEmbedding);
    }
    memset(pChunk, 0, sizeof(*pChunk));
}

static void xllm__memory_record_free(xllm__memory_record_entry *pRecord)
{
    size_t i;

    if ( !pRecord ) {
        return;
    }

    xllm__free_cstr(&pRecord->sRecordId);
    xllm__free_cstr(&pRecord->sTitle);
    xllm__free_cstr(&pRecord->sSourceUri);
    xllm__free_cstr(&pRecord->sText);
    xllm__free_cstr(&pRecord->sMemoryProfileId);
    xllm__free_cstr(&pRecord->sRetrievalProfileId);
    xllm__free_cstr(&pRecord->sEmbedProfileId);
    xllm__free_cstr(&pRecord->sIndexProfileId);
    xllm__xvalue_release(&pRecord->tMetadata);
    xllm__xvalue_release(&pRecord->tVendorExtra);
    for ( i = 0u; i < pRecord->iChunkCount; ++i ) {
        xllm__memory_chunk_free(&pRecord->pChunks[i]);
    }
    if ( pRecord->pChunks ) {
        xrtFree(pRecord->pChunks);
    }
    memset(pRecord, 0, sizeof(*pRecord));
}

static xvalue xllm__memory_clone_public_metadata(xvalue tMetadata)
{
    xvalue tCopy;

    if ( !tMetadata ) {
        return 0;
    }

    tCopy = xvoDeepCopy(tMetadata);
    if ( tCopy ) {
        return tCopy;
    }

    return xvoCopy(tMetadata);
}

static int xllm__memory_append_record_info_clone(
    xllm_memory_record_info **ppInfos,
    size_t *piInfoCount,
    const xllm__memory_record_entry *pRecord
);
static unsigned char xllm__memory_path_fold_char(unsigned char c);

static int xllm__memory_append_skipped_file_info(
    xllm_memory_skipped_file_info **ppInfos,
    size_t *piInfoCount,
    const char *sRootPath,
    const char *sPath,
    const char *sRelativePathHint,
    const char *sSourceUriPrefix,
    xllm_memory_skip_reason eReason,
    uint64 uFileBytes
);

static int xllm__memory_append_failed_file_info(
    xllm_memory_failed_file_info **ppInfos,
    size_t *piInfoCount,
    const char *sRootPath,
    const char *sPath,
    const char *sRelativePathHint,
    const char *sSourceUriPrefix,
    xllm_memory_fail_reason eReason,
    uint64 uFileBytes,
    const xllm_error *pError
);

static int xllm__memory_record_info_copy_public(
    xllm_memory_record_info *pDest,
    const xllm_memory_record_info *pSrc
);

static int xllm__memory_skipped_file_info_copy(
    xllm_memory_skipped_file_info *pDest,
    const xllm_memory_skipped_file_info *pSrc
);

static int xllm__memory_failed_file_info_copy(
    xllm_memory_failed_file_info *pDest,
    const xllm_memory_failed_file_info *pSrc
);

static void xllm__memory_hit_reset(xllm_memory_hit *pHit)
{
    if ( !pHit ) {
        return;
    }

    xllm__free_cstr((char **)&pHit->sRecordId);
    xllm__free_cstr((char **)&pHit->sChunkId);
    xllm__free_cstr((char **)&pHit->sTitle);
    xllm__free_cstr((char **)&pHit->sSourceUri);
    xllm__free_cstr((char **)&pHit->sText);
    xllm__free_cstr((char **)&pHit->sRetrievalProfileId);
    xllm__free_cstr((char **)&pHit->sEmbedProfileId);
    xllm__free_cstr((char **)&pHit->sIndexProfileId);
    xllm__xvalue_release(&pHit->tMetadata);
    xllm__xvalue_release(&pHit->tVendorExtra);
    memset(pHit, 0, sizeof(*pHit));
}

static void xllm__memory_record_info_reset(xllm_memory_record_info *pInfo)
{
    if ( !pInfo ) {
        return;
    }

    xllm__free_cstr((char **)&pInfo->sRecordId);
    xllm__free_cstr((char **)&pInfo->sTitle);
    xllm__free_cstr((char **)&pInfo->sSourceUri);
    xllm__free_cstr((char **)&pInfo->sMemoryProfileId);
    xllm__free_cstr((char **)&pInfo->sRetrievalProfileId);
    xllm__free_cstr((char **)&pInfo->sEmbedProfileId);
    xllm__free_cstr((char **)&pInfo->sIndexProfileId);
    xllm__xvalue_release(&pInfo->tMetadata);
    xllm__xvalue_release(&pInfo->tVendorExtra);
    memset(pInfo, 0, sizeof(*pInfo));
}

static void xllm__memory_chunk_info_reset(xllm_memory_chunk_info *pInfo)
{
    if ( !pInfo ) {
        return;
    }

    xllm__free_cstr((char **)&pInfo->sRecordId);
    xllm__free_cstr((char **)&pInfo->sChunkId);
    xllm__free_cstr((char **)&pInfo->sTitle);
    xllm__free_cstr((char **)&pInfo->sSourceUri);
    xllm__free_cstr((char **)&pInfo->sText);
    xllm__free_cstr((char **)&pInfo->sMemoryProfileId);
    xllm__free_cstr((char **)&pInfo->sChunkProfileId);
    xllm__free_cstr((char **)&pInfo->sRetrievalProfileId);
    xllm__free_cstr((char **)&pInfo->sEmbedProfileId);
    xllm__free_cstr((char **)&pInfo->sIndexProfileId);
    xllm__free_cstr((char **)&pInfo->sPreviousChunkId);
    xllm__free_cstr((char **)&pInfo->sNextChunkId);
    xllm__xvalue_release(&pInfo->tMetadata);
    xllm__xvalue_release(&pInfo->tVendorExtra);
    memset(pInfo, 0, sizeof(*pInfo));
}

static void xllm__memory_skipped_file_info_reset(xllm_memory_skipped_file_info *pInfo)
{
    if ( !pInfo ) {
        return;
    }

    xllm__free_cstr((char **)&pInfo->sPath);
    xllm__free_cstr((char **)&pInfo->sRelativePath);
    xllm__free_cstr((char **)&pInfo->sSourceUri);
    xllm__xvalue_release(&pInfo->tVendorExtra);
    memset(pInfo, 0, sizeof(*pInfo));
}

static void xllm__memory_failed_file_info_reset(xllm_memory_failed_file_info *pInfo)
{
    if ( !pInfo ) {
        return;
    }

    xllm__free_cstr((char **)&pInfo->sPath);
    xllm__free_cstr((char **)&pInfo->sRelativePath);
    xllm__free_cstr((char **)&pInfo->sSourceUri);
    xllm__free_cstr((char **)&pInfo->sMessage);
    xllm__xvalue_release(&pInfo->tVendorExtra);
    memset(pInfo, 0, sizeof(*pInfo));
}

static void xllm__memory_change_info_reset(xllm_memory_change_info *pInfo)
{
    if ( !pInfo ) {
        return;
    }

    xllm__memory_record_info_reset(&pInfo->tRecord);
    xllm__memory_skipped_file_info_reset(&pInfo->tSkipped);
    xllm__memory_failed_file_info_reset(&pInfo->tFailed);
    memset(pInfo, 0, sizeof(*pInfo));
}

static void xllm__memory_file_event_reset(xllm_memory_file_event *pEvent)
{
    if ( !pEvent ) {
        return;
    }

    xllm__free_cstr((char **)&pEvent->sPath);
    xllm__free_cstr((char **)&pEvent->sPreviousPath);
    xllm__xvalue_release(&pEvent->tVendorExtra);
    memset(pEvent, 0, sizeof(*pEvent));
}

static void xllm__memory_file_event_array_reset(
    xllm_memory_file_event *pEvents,
    size_t iEventCount
)
{
    size_t i;

    if ( !pEvents ) {
        return;
    }
    for ( i = 0u; i < iEventCount; ++i ) {
        xllm__memory_file_event_reset(&pEvents[i]);
    }
    xrtFree(pEvents);
}

static int xllm__memory_file_event_copy(
    xllm_memory_file_event *pDest,
    const xllm_memory_file_event *pSrc
)
{
    if ( !pDest || !pSrc ) {
        return XRT_NET_ERROR;
    }

    memset(pDest, 0, sizeof(*pDest));
    pDest->eKind = pSrc->eKind;
    if ( pSrc->sPath ) {
        pDest->sPath = xllm__dup_cstr(pSrc->sPath);
        if ( !pDest->sPath ) {
            xllm__memory_file_event_reset(pDest);
            return XRT_NET_ERROR;
        }
    }
    if ( pSrc->sPreviousPath ) {
        pDest->sPreviousPath = xllm__dup_cstr(pSrc->sPreviousPath);
        if ( !pDest->sPreviousPath ) {
            xllm__memory_file_event_reset(pDest);
            return XRT_NET_ERROR;
        }
    }
    pDest->tVendorExtra = pSrc->tVendorExtra;
    xllm__xvalue_addref(pDest->tVendorExtra);
    return XRT_NET_OK;
}

static int xllm__memory_file_event_replace(
    xllm_memory_file_event *pDest,
    const xllm_memory_file_event *pSrc,
    const char *sWhat,
    xllm_error *pError
)
{
    xllm_memory_file_event tCopy;

    if ( !pDest || !pSrc ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event replace requires destination and source");
        return XRT_NET_ERROR;
    }
    if ( xllm__memory_file_event_copy(&tCopy, pSrc) != XRT_NET_OK ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INTERNAL,
            sWhat ? sWhat : "failed to replace memory file event"
        );
        return XRT_NET_ERROR;
    }

    xllm__memory_file_event_reset(pDest);
    *pDest = tCopy;
    return XRT_NET_OK;
}

static bool xllm__memory_path_equal_ci(
    const char *sA,
    const char *sB
)
{
    unsigned char a;
    unsigned char b;

    if ( sA == sB ) {
        return true;
    }
    if ( !sA || !sB ) {
        return false;
    }

    while ( *sA || *sB ) {
        a = xllm__memory_path_fold_char((unsigned char)*sA++);
        b = xllm__memory_path_fold_char((unsigned char)*sB++);
        if ( a != b ) {
            return false;
        }
    }
    return true;
}

static int xllm__memory_file_event_try_merge(
    xllm_memory_file_event *pExisting,
    const xllm_memory_file_event *pIncoming,
    bool *pbHandled,
    bool *pbRemoveExisting,
    xllm_error *pError
)
{
    if ( pbHandled ) {
        *pbHandled = false;
    }
    if ( pbRemoveExisting ) {
        *pbRemoveExisting = false;
    }
    if ( !pExisting || !pIncoming ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event merge requires existing and incoming events");
        return XRT_NET_ERROR;
    }

    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_CREATED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPath) ) {
        if ( pbHandled ) {
            *pbHandled = true;
        }
        return XRT_NET_OK;
    }
    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPath) ) {
        if ( pbHandled ) {
            *pbHandled = true;
        }
        return XRT_NET_OK;
    }
    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_CREATED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPath) ) {
        if ( pbHandled ) {
            *pbHandled = true;
        }
        if ( pbRemoveExisting ) {
            *pbRemoveExisting = true;
        }
        return XRT_NET_OK;
    }
    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPath) ) {
        if ( xllm__memory_file_event_replace(
                pExisting,
                pIncoming,
                "failed to coalesce memory file delete event",
                pError
             ) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( pbHandled ) {
            *pbHandled = true;
        }
        return XRT_NET_OK;
    }
    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_CREATED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_RENAMED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPreviousPath) ) {
        char *sNewPath = xllm__dup_cstr(pIncoming->sPath);

        if ( !sNewPath ) {
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to coalesce memory file rename event");
            return XRT_NET_ERROR;
        }
        xllm__free_cstr((char **)&pExisting->sPath);
        pExisting->sPath = sNewPath;
        if ( pbHandled ) {
            *pbHandled = true;
        }
        return XRT_NET_OK;
    }
    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_RENAMED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPreviousPath) ) {
        if ( xllm__memory_file_event_replace(
                pExisting,
                pIncoming,
                "failed to coalesce memory file rename event",
                pError
             ) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( pbHandled ) {
            *pbHandled = true;
        }
        return XRT_NET_OK;
    }
    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_RENAMED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPath) ) {
        if ( pbHandled ) {
            *pbHandled = true;
        }
        return XRT_NET_OK;
    }
    if ( pExisting->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
         pIncoming->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
         xllm__memory_path_equal_ci(pExisting->sPath, pIncoming->sPath) ) {
        if ( pbHandled ) {
            *pbHandled = true;
        }
        return XRT_NET_OK;
    }
    return XRT_NET_OK;
}

static void xllm__memory_file_event_array_remove_at(
    xllm_memory_file_event *pItems,
    size_t *piItemCount,
    size_t iIndex
)
{
    size_t iCount;

    if ( !pItems || !piItemCount || iIndex >= *piItemCount ) {
        return;
    }

    iCount = *piItemCount;
    xllm__memory_file_event_reset(&pItems[iIndex]);
    if ( iIndex + 1u < iCount ) {
        memmove(
            pItems + iIndex,
            pItems + iIndex + 1u,
            (iCount - iIndex - 1u) * sizeof(*pItems)
        );
    }
    memset(pItems + (iCount - 1u), 0, sizeof(*pItems));
    *piItemCount = iCount - 1u;
}

static void xllm__memory_embedder_release(
    xllm_memory_embedder *pEmbedder,
    bool bDisposeCtx
)
{
    if ( !pEmbedder ) {
        return;
    }

    if ( bDisposeCtx && pEmbedder->pfnDisposeCtx && pEmbedder->pCtx ) {
        pEmbedder->pfnDisposeCtx(pEmbedder->pCtx);
    }
    pEmbedder->pCtx = NULL;
    xllm__xvalue_release(&pEmbedder->tVendorExtra);
    memset(pEmbedder, 0, sizeof(*pEmbedder));
}

static const char *xllm__memory_embedder_extra_text(
    const xllm_memory_embedder *pEmbedder,
    const char *sKey
)
{
    if ( !pEmbedder || !pEmbedder->tVendorExtra || xvoType(pEmbedder->tVendorExtra) != XVO_DT_TABLE || !sKey ) {
        return NULL;
    }
    return (const char *)xvoTableGetText(pEmbedder->tVendorExtra, (str)sKey, 0u);
}

static int64 xllm__memory_embedder_extra_int(
    const xllm_memory_embedder *pEmbedder,
    const char *sKey,
    int64 iDefaultValue
)
{
    if ( !pEmbedder || !pEmbedder->tVendorExtra || xvoType(pEmbedder->tVendorExtra) != XVO_DT_TABLE || !sKey ) {
        return iDefaultValue;
    }
    return xvoTableGetInt(pEmbedder->tVendorExtra, (str)sKey, 0u);
}

static int xllm__memory_make_chunk_id(
    const char *sNamespace,
    const char *sRecordId,
    uint32 uChunkIndex,
    char **psChunkId
)
{
    char sBuffer[512];
    int iWritten;

    if ( !psChunkId || !sRecordId || !sRecordId[0] ) {
        return XRT_NET_ERROR;
    }

    iWritten = snprintf(
        sBuffer,
        sizeof(sBuffer),
        "%s%s%s#%u",
        (sNamespace && sNamespace[0]) ? sNamespace : "",
        (sNamespace && sNamespace[0]) ? ":" : "",
        sRecordId,
        (unsigned)uChunkIndex
    );
    if ( iWritten <= 0 || (size_t)iWritten >= sizeof(sBuffer) ) {
        return XRT_NET_ERROR;
    }

    *psChunkId = xllm__dup_cstr(sBuffer);
    return *psChunkId ? XRT_NET_OK : XRT_NET_ERROR;
}

static uint64 xllm__memory_hash_namespace(const char *sNamespace)
{
    const unsigned char *p = (const unsigned char *)(sNamespace ? sNamespace : "");
    uint64 uHash = 1469598103934665603ull;

    while ( *p ) {
        uHash ^= (uint64)(*p++);
        uHash *= 1099511628211ull;
    }
    return uHash;
}

static uint64 xllm__memory_hash_bytes(const char *sText, size_t iLength)
{
    const unsigned char *p = (const unsigned char *)(sText ? sText : "");
    size_t i;
    uint64 uHash = 1469598103934665603ull;

    for ( i = 0u; i < iLength; ++i ) {
        uHash ^= (uint64)p[i];
        uHash *= 1099511628211ull;
    }
    return uHash;
}

static uint64 xllm__memory_hash_text(const char *sText)
{
    return xllm__memory_hash_bytes(sText, sText ? strlen(sText) : 0u);
}

static char *xllm__memory_make_vector_table_name(const char *sNamespace)
{
    char sBuffer[128];
    uint64 uHash = xllm__memory_hash_namespace(sNamespace);
    int iWritten = snprintf(sBuffer, sizeof(sBuffer), "xllm_memory_vec_%08x%08x",
                            (unsigned)(uHash >> 32u),
                            (unsigned)(uHash & 0xffffffffu));
    if ( iWritten <= 0 || (size_t)iWritten >= sizeof(sBuffer) ) {
        return NULL;
    }
    return xllm__dup_cstr(sBuffer);
}

static char *xllm__memory_dup_file_basename(const char *sPath)
{
    const char *sName;

    if ( !sPath || !sPath[0] ) {
        return NULL;
    }

    sName = strrchr(sPath, '\\');
    if ( !sName ) {
        sName = strrchr(sPath, '/');
    }
    sName = sName ? (sName + 1) : sPath;
    return xllm__dup_cstr(sName);
}

static size_t xllm__memory_find_record_index_locked(
    const xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId
)
{
    size_t i;

    if ( !pMemory || !sRecordId || !sRecordId[0] ) {
        return (size_t)-1;
    }
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        if ( pMemory->pRecords[i].eScope == eScope &&
             pMemory->pRecords[i].sRecordId &&
             strcmp(pMemory->pRecords[i].sRecordId, sRecordId) == 0 ) {
            return i;
        }
    }
    return (size_t)-1;
}

static const char *xllm__memory_path_basename_ptr(const char *sPath)
{
    const char *sName;

    if ( !sPath ) {
        return NULL;
    }

    sName = strrchr(sPath, '\\');
    if ( !sName ) {
        sName = strrchr(sPath, '/');
    }
    return sName ? (sName + 1) : sPath;
}

static const char *xllm__memory_path_extension_ptr(const char *sPath)
{
    const char *sName = xllm__memory_path_basename_ptr(sPath);
    const char *sExt;

    if ( !sName || !sName[0] ) {
        return NULL;
    }

    sExt = strrchr(sName, '.');
    if ( !sExt || sExt == sName ) {
        return NULL;
    }
    return sExt;
}

static char *xllm__memory_dup_relative_path(
    const char *sRootPath,
    const char *sPath
);

static int xllm__memory_ascii_stricmp(const char *sA, const char *sB)
{
    unsigned char a;
    unsigned char b;

    if ( sA == sB ) {
        return 0;
    }
    if ( !sA ) {
        return -1;
    }
    if ( !sB ) {
        return 1;
    }

    while ( *sA || *sB ) {
        a = (unsigned char)*sA++;
        b = (unsigned char)*sB++;
        if ( a >= 'A' && a <= 'Z' ) {
            a = (unsigned char)(a - 'A' + 'a');
        }
        if ( b >= 'A' && b <= 'Z' ) {
            b = (unsigned char)(b - 'A' + 'a');
        }
        if ( a != b ) {
            return (int)a - (int)b;
        }
    }
    return 0;
}

static int xllm__memory_ascii_strnicmp(
    const char *sA,
    const char *sB,
    size_t iCount
)
{
    unsigned char a;
    unsigned char b;

    if ( sA == sB || iCount == 0u ) {
        return 0;
    }
    if ( !sA ) {
        return -1;
    }
    if ( !sB ) {
        return 1;
    }

    while ( iCount-- > 0u ) {
        a = (unsigned char)*sA++;
        b = (unsigned char)*sB++;
        if ( a >= 'A' && a <= 'Z' ) {
            a = (unsigned char)(a - 'A' + 'a');
        }
        if ( b >= 'A' && b <= 'Z' ) {
            b = (unsigned char)(b - 'A' + 'a');
        }
        if ( a != b ) {
            return (int)a - (int)b;
        }
        if ( a == '\0' ) {
            return 0;
        }
    }
    return 0;
}

static bool xllm__memory_ascii_contains(
    const char *sHaystack,
    const char *sNeedle
)
{
    size_t iNeedleLength;
    const char *p;

    if ( !sNeedle || !sNeedle[0] ) {
        return true;
    }
    if ( !sHaystack || !sHaystack[0] ) {
        return false;
    }

    iNeedleLength = strlen(sNeedle);
    for ( p = sHaystack; *p; ++p ) {
        if ( xllm__memory_ascii_strnicmp(p, sNeedle, iNeedleLength) == 0 ) {
            return true;
        }
    }
    return false;
}

static bool xllm__memory_path_is_hidden(const char *sPath)
{
    const char *sName = xllm__memory_path_basename_ptr(sPath);
    return sName && sName[0] == '.';
}

static bool xllm__memory_path_has_hidden_component(const char *sPath)
{
    const char *p = sPath;

    if ( !sPath || !sPath[0] ) {
        return false;
    }
    if ( xllm__memory_path_is_hidden(sPath) ) {
        return true;
    }

    while ( *p ) {
        const char *sStart;
        size_t iLen;

        while ( *p == '\\' || *p == '/' ) {
            ++p;
        }
        if ( !*p ) {
            break;
        }
        sStart = p;
        while ( *p && *p != '\\' && *p != '/' ) {
            ++p;
        }
        iLen = (size_t)(p - sStart);
        if ( iLen > 0u && sStart[0] == '.' ) {
            if ( !(iLen == 1u && sStart[0] == '.') &&
                 !(iLen == 2u && sStart[0] == '.' && sStart[1] == '.') ) {
                return true;
            }
        }
    }
    return false;
}

static bool xllm__memory_token_list_contains_ci(
    const char *sList,
    const char *sValue
)
{
    const char *p = sList;

    if ( !sList || !sList[0] || !sValue || !sValue[0] ) {
        return false;
    }

    while ( *p ) {
        char sToken[128];
        size_t iTokenLength = 0u;

        while ( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',' || *p == ';' || *p == '|' ) {
            ++p;
        }
        if ( !*p ) {
            break;
        }
        while ( *p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ',' && *p != ';' && *p != '|' ) {
            if ( iTokenLength + 1u < sizeof(sToken) ) {
                sToken[iTokenLength++] = *p;
            }
            ++p;
        }
        sToken[iTokenLength] = '\0';
        if ( iTokenLength > 0u && xllm__memory_ascii_stricmp(sToken, sValue) == 0 ) {
            return true;
        }
    }
    return false;
}

static unsigned char xllm__memory_path_fold_char(unsigned char c)
{
    if ( c == '\\' ) {
        return '/';
    }
    if ( c >= 'A' && c <= 'Z' ) {
        return (unsigned char)(c - 'A' + 'a');
    }
    return c;
}

static bool xllm__memory_path_glob_match_ci(
    const char *sPattern,
    const char *sText
)
{
    unsigned char p;
    unsigned char t;

    if ( !sPattern || !sText ) {
        return false;
    }

    while ( *sPattern ) {
        if ( *sPattern == '*' ) {
            while ( *sPattern == '*' ) {
                ++sPattern;
            }
            if ( !*sPattern ) {
                return true;
            }
            while ( *sText ) {
                if ( xllm__memory_path_glob_match_ci(sPattern, sText) ) {
                    return true;
                }
                ++sText;
            }
            return false;
        }
        if ( !*sText ) {
            return false;
        }
        p = xllm__memory_path_fold_char((unsigned char)*sPattern);
        t = xllm__memory_path_fold_char((unsigned char)*sText);
        if ( p != '?' && p != t ) {
            return false;
        }
        ++sPattern;
        ++sText;
    }
    return *sText == '\0';
}

static bool xllm__memory_path_matches_ignored_patterns(
    const char *sPatterns,
    const char *sRelativePath
)
{
    const char *p = sPatterns;
    bool bIgnored = false;

    if ( !sPatterns || !sPatterns[0] || !sRelativePath || !sRelativePath[0] ) {
        return false;
    }

    while ( *p ) {
        char sToken[260];
        size_t iTokenLength = 0u;
        bool bHasSeparator = false;
        bool bNegated = false;
        bool bMatched = false;
        const char *sPathCursor;

        while ( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',' || *p == ';' || *p == '|' ) {
            ++p;
        }
        if ( !*p ) {
            break;
        }
        while ( *p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ',' && *p != ';' && *p != '|' ) {
            if ( *p == '\\' || *p == '/' ) {
                bHasSeparator = true;
            }
            if ( iTokenLength + 1u < sizeof(sToken) ) {
                sToken[iTokenLength++] = *p;
            }
            ++p;
        }
        sToken[iTokenLength] = '\0';
        if ( iTokenLength == 0u ) {
            continue;
        }

        if ( sToken[0] == '!' ) {
            bNegated = true;
            memmove(sToken, sToken + 1, iTokenLength);
            --iTokenLength;
        }
        if ( iTokenLength == 0u ) {
            continue;
        }

        if ( !bHasSeparator ) {
            sPathCursor = sRelativePath;
            while ( *sPathCursor ) {
                const char *sComponentStart = sPathCursor;
                char sComponent[260];
                size_t iComponentLength = 0u;

                while ( *sPathCursor && *sPathCursor != '\\' && *sPathCursor != '/' ) {
                    ++sPathCursor;
                }
                while ( sComponentStart + iComponentLength < sPathCursor &&
                        iComponentLength + 1u < sizeof(sComponent) ) {
                    sComponent[iComponentLength] = sComponentStart[iComponentLength];
                    ++iComponentLength;
                }
                sComponent[iComponentLength] = '\0';
                if ( iComponentLength > 0u &&
                     xllm__memory_path_glob_match_ci(sToken, sComponent) ) {
                    bMatched = true;
                    break;
                }
                while ( *sPathCursor == '\\' || *sPathCursor == '/' ) {
                    ++sPathCursor;
                }
            }
        } else {
            bMatched = xllm__memory_path_glob_match_ci(sToken, sRelativePath);
        }

        if ( bMatched ) {
            bIgnored = !bNegated;
        }
    }
    return bIgnored;
}

static int xllm__memory_append_pattern_token(
    char **psPatterns,
    size_t *piLength,
    size_t *piCapacity,
    const char *sToken
)
{
    size_t iTokenLength;
    size_t iRequired;
    size_t iNewCapacity;
    char *sNewBuffer;

    if ( !psPatterns || !piLength || !piCapacity || !sToken || !sToken[0] ) {
        return XRT_NET_OK;
    }

    iTokenLength = strlen(sToken);
    iRequired = *piLength + iTokenLength + ((*piLength > 0u) ? 1u : 0u) + 1u;
    if ( iRequired > *piCapacity ) {
        iNewCapacity = (*piCapacity > 0u) ? *piCapacity : 64u;
        while ( iNewCapacity < iRequired ) {
            iNewCapacity *= 2u;
        }
        sNewBuffer = (char *)xrtRealloc(*psPatterns, iNewCapacity);
        if ( !sNewBuffer ) {
            return XRT_NET_ERROR;
        }
        *psPatterns = sNewBuffer;
        *piCapacity = iNewCapacity;
    }

    if ( *piLength > 0u ) {
        (*psPatterns)[(*piLength)++] = ';';
    }
    memcpy(*psPatterns + *piLength, sToken, iTokenLength);
    *piLength += iTokenLength;
    (*psPatterns)[*piLength] = '\0';
    return XRT_NET_OK;
}

static int xllm__memory_append_ignore_pattern_span(
    char **psPatterns,
    size_t *piLength,
    size_t *piCapacity,
    const char *sPattern,
    size_t iPatternLength,
    const char *sBasePrefix
)
{
    const char *sStart = sPattern;
    const char *sEnd;
    char *sNormalized;
    char *sCombined = NULL;
    size_t iOutLength = 0u;
    size_t i;
    int iStatus = XRT_NET_OK;
    bool bNegated = false;
    bool bDirectoryOnly = false;
    bool bHasSeparator = false;
    bool bAnchored = false;

    if ( !psPatterns || !piLength || !piCapacity || !sPattern || iPatternLength == 0u ) {
        return XRT_NET_OK;
    }

    sEnd = sPattern + iPatternLength;
    while ( sStart < sEnd && (*sStart == ' ' || *sStart == '\t' || *sStart == '\r' || *sStart == '\n') ) {
        ++sStart;
    }
    while ( sEnd > sStart && (sEnd[-1] == ' ' || sEnd[-1] == '\t' || sEnd[-1] == '\r' || sEnd[-1] == '\n') ) {
        --sEnd;
    }
    if ( sStart >= sEnd || *sStart == '#' ) {
        return XRT_NET_OK;
    }

    if ( *sStart == '!' ) {
        bNegated = true;
        ++sStart;
        while ( sStart < sEnd && (*sStart == ' ' || *sStart == '\t') ) {
            ++sStart;
        }
        if ( sStart >= sEnd || *sStart == '#' ) {
            return XRT_NET_OK;
        }
    }

    while ( sStart < sEnd && (*sStart == '/' || *sStart == '\\') ) {
        bAnchored = true;
        ++sStart;
    }
    while ( sEnd > sStart && (sEnd[-1] == ' ' || sEnd[-1] == '\t') ) {
        --sEnd;
    }
    if ( sStart >= sEnd ) {
        return XRT_NET_OK;
    }

    sNormalized = (char *)xrtCalloc((size_t)(sEnd - sStart) + 3u, sizeof(char));
    if ( !sNormalized ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0u; sStart + i < sEnd; ++i ) {
        char ch = sStart[i];
        if ( ch == '\\' || ch == '/' ) {
            bHasSeparator = true;
        }
        sNormalized[iOutLength++] = (ch == '\\') ? '/' : ch;
    }
    while ( iOutLength > 0u &&
            (sNormalized[iOutLength - 1u] == ' ' || sNormalized[iOutLength - 1u] == '\t') ) {
        --iOutLength;
    }
    if ( iOutLength > 0u && sNormalized[iOutLength - 1u] == '/' ) {
        bDirectoryOnly = true;
        --iOutLength;
    }
    while ( iOutLength > 0u && sNormalized[iOutLength - 1u] == '/' ) {
        --iOutLength;
    }
    while ( iOutLength > 0u && sNormalized[0] == '/' ) {
        memmove(sNormalized, sNormalized + 1, iOutLength - 1u);
        --iOutLength;
    }
    sNormalized[iOutLength] = '\0';
    if ( iOutLength == 0u ) {
        xrtFree(sNormalized);
        return XRT_NET_OK;
    }

    if ( sBasePrefix && sBasePrefix[0] ) {
        size_t iBaseLength = strlen(sBasePrefix);
        size_t iCombinedCapacity = iBaseLength + iOutLength + 6u;

        sCombined = (char *)xrtCalloc(iCombinedCapacity, sizeof(char));
        if ( !sCombined ) {
            xrtFree(sNormalized);
            return XRT_NET_ERROR;
        }

        if ( bNegated ) {
            sCombined[0] = '!';
            memcpy(sCombined + 1u, sBasePrefix, iBaseLength);
            sCombined[1u + iBaseLength] = '/';
            memcpy(sCombined + 1u + iBaseLength + 1u, sNormalized, iOutLength);
            if ( bDirectoryOnly ) {
                memcpy(sCombined + 1u + iBaseLength + 1u + iOutLength, "/*", 3u);
            }
        } else {
            memcpy(sCombined, sBasePrefix, iBaseLength);
            sCombined[iBaseLength] = '/';
            memcpy(sCombined + iBaseLength + 1u, sNormalized, iOutLength);
            if ( bDirectoryOnly ) {
                memcpy(sCombined + iBaseLength + 1u + iOutLength, "/*", 3u);
            }
        }
        iStatus = xllm__memory_append_pattern_token(psPatterns, piLength, piCapacity, sCombined);
        if ( iStatus == XRT_NET_OK && !bHasSeparator && !bDirectoryOnly && !bAnchored ) {
            size_t iOffset = bNegated ? 1u : 0u;
            size_t iCurrentLength = strlen(sCombined);
            char *sDeepCombined = (char *)xrtCalloc(iCurrentLength + 4u, sizeof(char));

            if ( !sDeepCombined ) {
                iStatus = XRT_NET_ERROR;
            } else {
                memcpy(sDeepCombined, sCombined, iCurrentLength);
                memmove(
                    sDeepCombined + iOffset + iBaseLength + 3u,
                    sDeepCombined + iOffset + iBaseLength + 1u,
                    iOutLength + 1u
                );
                memcpy(sDeepCombined + iOffset + iBaseLength + 1u, "/*/", 3u);
                iStatus = xllm__memory_append_pattern_token(psPatterns, piLength, piCapacity, sDeepCombined);
                xrtFree(sDeepCombined);
            }
        }
        xrtFree(sCombined);
    } else {
        if ( bNegated ) {
            sCombined = (char *)xrtCalloc(iOutLength + 4u, sizeof(char));
            if ( !sCombined ) {
                xrtFree(sNormalized);
                return XRT_NET_ERROR;
            }
            sCombined[0] = '!';
            memcpy(sCombined + 1u, sNormalized, iOutLength);
            if ( bDirectoryOnly ) {
                memcpy(sCombined + 1u + iOutLength, "/*", 3u);
            }
            iStatus = xllm__memory_append_pattern_token(psPatterns, piLength, piCapacity, sCombined);
            xrtFree(sCombined);
        } else {
            if ( bDirectoryOnly ) {
                sCombined = (char *)xrtCalloc(iOutLength + 3u, sizeof(char));
                if ( !sCombined ) {
                    xrtFree(sNormalized);
                    return XRT_NET_ERROR;
                }
                memcpy(sCombined, sNormalized, iOutLength);
                memcpy(sCombined + iOutLength, "/*", 3u);
                iStatus = xllm__memory_append_pattern_token(psPatterns, piLength, piCapacity, sCombined);
                xrtFree(sCombined);
            } else {
                iStatus = xllm__memory_append_pattern_token(psPatterns, piLength, piCapacity, sNormalized);
            }
        }
    }

    xrtFree(sNormalized);
    return iStatus;
}

static int xllm__memory_append_patterns_from_text(
    char **psPatterns,
    size_t *piLength,
    size_t *piCapacity,
    const char *sPatternList,
    const char *sBasePrefix
)
{
    const char *p = sPatternList;

    if ( !sPatternList || !sPatternList[0] ) {
        return XRT_NET_OK;
    }

    while ( *p ) {
        const char *sStart = p;

        while ( *p && *p != ';' && *p != ',' && *p != '|' && *p != '\r' && *p != '\n' ) {
            ++p;
        }
        if ( p > sStart ) {
            int iStatus = xllm__memory_append_ignore_pattern_span(
                psPatterns,
                piLength,
                piCapacity,
                sStart,
                (size_t)(p - sStart),
                sBasePrefix
            );
            if ( iStatus != XRT_NET_OK ) {
                return iStatus;
            }
        }
        while ( *p == ';' || *p == ',' || *p == '|' || *p == '\r' || *p == '\n' ) {
            ++p;
        }
    }
    return XRT_NET_OK;
}

static bool xllm__memory_path_is_absolute(const char *sPath)
{
    if ( !sPath || !sPath[0] ) {
        return false;
    }
    if ( (unsigned char)sPath[0] >= 'A' && (unsigned char)sPath[0] <= 'Z' && sPath[1] == ':' ) {
        return true;
    }
    if ( (unsigned char)sPath[0] >= 'a' && (unsigned char)sPath[0] <= 'z' && sPath[1] == ':' ) {
        return true;
    }
    if ( (sPath[0] == '\\' || sPath[0] == '/') &&
         (sPath[1] == '\\' || sPath[1] == '/') ) {
        return true;
    }
    return sPath[0] == '\\' || sPath[0] == '/';
}

static char *xllm__memory_join_path(
    const char *sRootPath,
    const char *sPath
)
{
    size_t iRootLength;
    size_t iPathLength;
    bool bNeedsSeparator;
    char *sJoined;

    if ( !sPath || !sPath[0] ) {
        return NULL;
    }
    if ( !sRootPath || !sRootPath[0] || xllm__memory_path_is_absolute(sPath) ) {
        return xllm__dup_cstr(sPath);
    }

    iRootLength = strlen(sRootPath);
    iPathLength = strlen(sPath);
    bNeedsSeparator = iRootLength > 0u &&
        sRootPath[iRootLength - 1u] != '\\' &&
        sRootPath[iRootLength - 1u] != '/';
    sJoined = (char *)xrtCalloc(iRootLength + iPathLength + (bNeedsSeparator ? 2u : 1u), sizeof(char));
    if ( !sJoined ) {
        return NULL;
    }
    memcpy(sJoined, sRootPath, iRootLength);
    if ( bNeedsSeparator ) {
        sJoined[iRootLength++] = '\\';
    }
    memcpy(sJoined + iRootLength, sPath, iPathLength);
    sJoined[iRootLength + iPathLength] = '\0';
    return sJoined;
}

static int xllm__memory_append_patterns_from_ignore_file(
    char **psPatterns,
    size_t *piLength,
    size_t *piCapacity,
    const char *sFilePath,
    const char *sBasePrefix
)
{
    FILE *pFile;
    char sLine[4096];

    if ( !psPatterns || !piLength || !piCapacity || !sFilePath || !sFilePath[0] ) {
        return XRT_NET_OK;
    }

    pFile = fopen(sFilePath, "rb");
    if ( !pFile ) {
        return XRT_NET_OK;
    }

    while ( fgets(sLine, (int)sizeof(sLine), pFile) != NULL ) {
        int iStatus = xllm__memory_append_ignore_pattern_span(
            psPatterns,
            piLength,
            piCapacity,
            sLine,
            strlen(sLine),
            sBasePrefix
        );
        if ( iStatus != XRT_NET_OK ) {
            fclose(pFile);
            return iStatus;
        }
    }
    fclose(pFile);
    return XRT_NET_OK;
}

static char *xllm__memory_dup_relative_dir_for_file(
    const char *sRootPath,
    const char *sFilePath
)
{
    char *sRelativePath;
    char *sLastSeparator;

    sRelativePath = xllm__memory_dup_relative_path(sRootPath, sFilePath);
    if ( !sRelativePath ) {
        return NULL;
    }
    sLastSeparator = strrchr(sRelativePath, '\\');
    if ( !sLastSeparator ) {
        sLastSeparator = strrchr(sRelativePath, '/');
    }
    if ( !sLastSeparator ) {
        sRelativePath[0] = '\0';
        return sRelativePath;
    }
    *sLastSeparator = '\0';
    while ( *sRelativePath == '\\' || *sRelativePath == '/' ) {
        memmove(sRelativePath, sRelativePath + 1u, strlen(sRelativePath));
    }
    {
        size_t i;
        for ( i = 0u; sRelativePath[i]; ++i ) {
            if ( sRelativePath[i] == '\\' ) {
                sRelativePath[i] = '/';
            }
        }
    }
    return sRelativePath;
}

static int xllm__memory_collect_gitignore_recursive_callback(
    const char *sPath,
    size_t iPathLength,
    int bDir,
    void *pData,
    void *pParam
)
{
    xllm__memory_ignore_file_scan_state *pState = (xllm__memory_ignore_file_scan_state *)pParam;
    const char *sName;
    char *sBasePrefix = NULL;
    int iStatus;

    (void)iPathLength;
    (void)pData;

    if ( !pState || pState->bOutOfMemory || bDir != 0 ) {
        return 0;
    }

    sName = xllm__memory_path_basename_ptr(sPath);
    if ( !sName || xllm__memory_ascii_stricmp(sName, ".gitignore") != 0 ) {
        return 0;
    }

    sBasePrefix = xllm__memory_dup_relative_dir_for_file(pState->sWorkspaceRootPath, sPath);
    if ( !sBasePrefix ) {
        pState->bOutOfMemory = true;
        return 0;
    }
    if ( !sBasePrefix[0] ) {
        xrtFree(sBasePrefix);
        return 0;
    }

    iStatus = xllm__memory_append_patterns_from_ignore_file(
        pState->psPatterns,
        pState->piLength,
        pState->piCapacity,
        sPath,
        sBasePrefix[0] ? sBasePrefix : NULL
    );
    xrtFree(sBasePrefix);
    if ( iStatus != XRT_NET_OK ) {
        pState->bOutOfMemory = true;
    }
    return 0;
}

static int xllm__memory_build_workspace_ignore_patterns(
    const xllm_memory_ingest_workspace_options *pOptions,
    char **psPatterns,
    xllm_error *pError
)
{
    char *sPatterns = NULL;
    size_t iLength = 0u;
    size_t iCapacity = 0u;
    int iStatus;

    if ( psPatterns ) {
        *psPatterns = NULL;
    }
    if ( !pOptions ) {
        return XRT_NET_OK;
    }

    iStatus = xllm__memory_append_patterns_from_text(
        &sPatterns,
        &iLength,
        &iCapacity,
        pOptions->sIgnoredPathPatterns,
        NULL
    );
    if ( iStatus != XRT_NET_OK ) {
        goto oom;
    }

    if ( pOptions->bLoadGitIgnore && pOptions->sPath && pOptions->sPath[0] ) {
        char *sGitIgnorePath = xllm__memory_join_path(pOptions->sPath, ".gitignore");
        xllm__memory_ignore_file_scan_state tState;

        if ( !sGitIgnorePath ) {
            goto oom;
        }
        iStatus = xllm__memory_append_patterns_from_ignore_file(
            &sPatterns,
            &iLength,
            &iCapacity,
            sGitIgnorePath,
            NULL
        );
        xrtFree(sGitIgnorePath);
        if ( iStatus != XRT_NET_OK ) {
            goto oom;
        }

        memset(&tState, 0, sizeof(tState));
        tState.sWorkspaceRootPath = pOptions->sPath;
        tState.psPatterns = &sPatterns;
        tState.piLength = &iLength;
        tState.piCapacity = &iCapacity;
        xrtDirScan((str)pOptions->sPath, TRUE, xllm__memory_collect_gitignore_recursive_callback, &tState);
        if ( tState.bOutOfMemory ) {
            goto oom;
        }
    }

    if ( pOptions->sIgnoreFiles && pOptions->sIgnoreFiles[0] ) {
        const char *p = pOptions->sIgnoreFiles;
        while ( *p ) {
            const char *sStart = p;
            const char *sEnd;
            char *sTokenPath = NULL;
            char *sIgnoreFilePath = NULL;
            char *sIgnoreFileBasePrefix = NULL;

            while ( *p && *p != ';' && *p != ',' && *p != '|' && *p != '\r' && *p != '\n' ) {
                ++p;
            }
            sEnd = p;
            while ( sStart < sEnd && (*sStart == ' ' || *sStart == '\t') ) {
                ++sStart;
            }
            while ( sEnd > sStart && (sEnd[-1] == ' ' || sEnd[-1] == '\t') ) {
                --sEnd;
            }
            if ( sEnd > sStart ) {
                sTokenPath = (char *)xrtCalloc((size_t)(sEnd - sStart) + 1u, sizeof(char));
                if ( !sTokenPath ) {
                    goto oom;
                }
                memcpy(sTokenPath, sStart, (size_t)(sEnd - sStart));
                sTokenPath[sEnd - sStart] = '\0';
                sIgnoreFilePath = xllm__memory_join_path(pOptions->sPath, sTokenPath);
                xrtFree(sTokenPath);
                if ( !sIgnoreFilePath ) {
                    goto oom;
                }
                sIgnoreFileBasePrefix = xllm__memory_dup_relative_dir_for_file(pOptions->sPath, sIgnoreFilePath);
                if ( !sIgnoreFileBasePrefix ) {
                    xrtFree(sIgnoreFilePath);
                    goto oom;
                }
                iStatus = xllm__memory_append_patterns_from_ignore_file(
                    &sPatterns,
                    &iLength,
                    &iCapacity,
                    sIgnoreFilePath,
                    sIgnoreFileBasePrefix[0] ? sIgnoreFileBasePrefix : NULL
                );
                xrtFree(sIgnoreFileBasePrefix);
                xrtFree(sIgnoreFilePath);
                if ( iStatus != XRT_NET_OK ) {
                    goto oom;
                }
            }
            while ( *p == ';' || *p == ',' || *p == '|' || *p == '\r' || *p == '\n' ) {
                ++p;
            }
        }
    }

    if ( psPatterns ) {
        *psPatterns = sPatterns;
    } else if ( sPatterns ) {
        xrtFree(sPatterns);
    }
    return XRT_NET_OK;

oom:
    if ( sPatterns ) {
        xrtFree(sPatterns);
    }
    xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build workspace ignore patterns");
    return XRT_NET_ERROR;
}

static bool xllm__memory_path_has_ignored_directory(
    const char *sPath,
    const char *sIgnoredDirectories
)
{
    const char *p = sPath;

    if ( !sPath || !sPath[0] || !sIgnoredDirectories || !sIgnoredDirectories[0] ) {
        return false;
    }

    while ( *p ) {
        const char *sStart;
        size_t iLen;
        char sComponent[128];

        while ( *p == '\\' || *p == '/' ) {
            ++p;
        }
        if ( !*p ) {
            break;
        }
        sStart = p;
        while ( *p && *p != '\\' && *p != '/' ) {
            ++p;
        }
        iLen = (size_t)(p - sStart);
        if ( iLen == 0u ) {
            continue;
        }
        if ( iLen >= sizeof(sComponent) ) {
            iLen = sizeof(sComponent) - 1u;
        }
        memcpy(sComponent, sStart, iLen);
        sComponent[iLen] = '\0';
        if ( xllm__memory_token_list_contains_ci(sIgnoredDirectories, sComponent) ) {
            return true;
        }
    }
    return false;
}

static bool xllm__memory_extension_is_allowed(
    const char *sAllowedExtensions,
    const char *sPath
)
{
    const char *sExt = xllm__memory_path_extension_ptr(sPath);
    const char *p;

    if ( !sAllowedExtensions || !sAllowedExtensions[0] ) {
        return true;
    }
    if ( !sExt || !sExt[0] ) {
        return false;
    }

    p = sAllowedExtensions;
    while ( *p ) {
        char sToken[64];
        size_t iTokenLength = 0u;
        const char *sCompareToken = sToken;

        while ( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',' || *p == ';' || *p == '|' ) {
            ++p;
        }
        if ( !*p ) {
            break;
        }
        while ( *p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ',' && *p != ';' && *p != '|' ) {
            if ( iTokenLength + 1u < sizeof(sToken) ) {
                sToken[iTokenLength++] = *p;
            }
            ++p;
        }
        sToken[iTokenLength] = '\0';
        if ( iTokenLength == 0u ) {
            continue;
        }
        if ( sCompareToken[0] != '.' ) {
            char sWithDot[65];

            if ( iTokenLength + 2u > sizeof(sWithDot) ) {
                continue;
            }
            sWithDot[0] = '.';
            memcpy(sWithDot + 1u, sToken, iTokenLength + 1u);
            sCompareToken = sWithDot;
            if ( xllm__memory_ascii_stricmp(sExt, sCompareToken) == 0 ) {
                return true;
            }
            continue;
        }
        if ( xllm__memory_ascii_stricmp(sExt, sCompareToken) == 0 ) {
            return true;
        }
    }
    return false;
}

static bool xllm__memory_extension_is_ignored(
    const char *sIgnoredExtensions,
    const char *sPath
)
{
    const char *sExt = xllm__memory_path_extension_ptr(sPath);
    const char *p;

    if ( !sIgnoredExtensions || !sIgnoredExtensions[0] ) {
        return false;
    }
    if ( !sExt || !sExt[0] ) {
        return false;
    }

    p = sIgnoredExtensions;
    while ( *p ) {
        char sToken[64];
        size_t iTokenLength = 0u;
        const char *sCompareToken = sToken;

        while ( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',' || *p == ';' || *p == '|' ) {
            ++p;
        }
        if ( !*p ) {
            break;
        }
        while ( *p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ',' && *p != ';' && *p != '|' ) {
            if ( iTokenLength + 1u < sizeof(sToken) ) {
                sToken[iTokenLength++] = *p;
            }
            ++p;
        }
        sToken[iTokenLength] = '\0';
        if ( iTokenLength == 0u ) {
            continue;
        }
        if ( sCompareToken[0] != '.' ) {
            char sWithDot[65];

            if ( iTokenLength + 2u > sizeof(sWithDot) ) {
                continue;
            }
            sWithDot[0] = '.';
            memcpy(sWithDot + 1u, sToken, iTokenLength + 1u);
            sCompareToken = sWithDot;
        }
        if ( xllm__memory_ascii_stricmp(sExt, sCompareToken) == 0 ) {
            return true;
        }
    }
    return false;
}

static bool xllm__memory_scalar_matches_text(
    xvalue tValue,
    const char *sExpected
)
{
    int iType;
    char sBuffer[96];

    if ( !tValue || xvoType(tValue) == XVO_DT_NULL ) {
        return false;
    }
    if ( !sExpected || !sExpected[0] ) {
        return true;
    }

    iType = xvoType(tValue);
    switch ( iType ) {
        case XVO_DT_TEXT:
            return xllm__memory_ascii_stricmp((const char *)xvoGetText(tValue), sExpected) == 0;
        case XVO_DT_BOOL:
            if ( xvoGetBool(tValue) ) {
                return xllm__memory_ascii_stricmp(sExpected, "true") == 0 ||
                       strcmp(sExpected, "1") == 0;
            }
            return xllm__memory_ascii_stricmp(sExpected, "false") == 0 ||
                   strcmp(sExpected, "0") == 0;
        case XVO_DT_INT:
            snprintf(sBuffer, sizeof(sBuffer), "%lld", (long long)xvoGetInt(tValue));
            return strcmp(sBuffer, sExpected) == 0;
        case XVO_DT_FLOAT:
            snprintf(sBuffer, sizeof(sBuffer), "%.17g", xvoGetFloat(tValue));
            return strcmp(sBuffer, sExpected) == 0;
        default:
            return false;
    }
}

static bool xllm__memory_metadata_matches(
    xvalue tMetadata,
    const char *sMetadataKey,
    const char *sMetadataValue
)
{
    xvalue tValue;

    if ( (!sMetadataKey || !sMetadataKey[0]) && (!sMetadataValue || !sMetadataValue[0]) ) {
        return true;
    }
    if ( !sMetadataKey || !sMetadataKey[0] ) {
        return false;
    }
    if ( !tMetadata || xvoType(tMetadata) != XVO_DT_TABLE ) {
        return false;
    }

    tValue = xvoTableGetValue(tMetadata, sMetadataKey, 0u);
    if ( !tValue ) {
        return false;
    }
    return xllm__memory_scalar_matches_text(tValue, sMetadataValue);
}

static char *xllm__memory_make_file_source_uri(const char *sPath)
{
    size_t iLen;
    size_t i;
    char *sUri;

    if ( !sPath || !sPath[0] ) {
        return NULL;
    }

    iLen = strlen(sPath);
    sUri = (char *)xrtCalloc(iLen + 9u, sizeof(char));
    if ( !sUri ) {
        return NULL;
    }

    memcpy(sUri, "file:///", 8u);
    for ( i = 0u; i < iLen; ++i ) {
        sUri[8u + i] = (sPath[i] == '\\') ? '/' : sPath[i];
    }
    sUri[8u + iLen] = '\0';
    return sUri;
}

static char *xllm__memory_make_prefixed_relative_source_uri(
    const char *sPrefix,
    const char *sRootPath,
    const char *sPath
)
{
    char *sRelative = NULL;
    char *sUri = NULL;
    size_t iPrefixLen;
    size_t iRelativeLen;
    size_t i;

    sRelative = xllm__memory_dup_relative_path(sRootPath, sPath);
    if ( !sRelative ) {
        return NULL;
    }
    iPrefixLen = (sPrefix && sPrefix[0]) ? strlen(sPrefix) : 0u;
    iRelativeLen = strlen(sRelative);
    sUri = (char *)xrtCalloc(iPrefixLen + iRelativeLen + 1u, sizeof(char));
    if ( !sUri ) {
        xllm__free_cstr(&sRelative);
        return NULL;
    }
    if ( iPrefixLen > 0u ) {
        memcpy(sUri, sPrefix, iPrefixLen);
    }
    for ( i = 0u; i < iRelativeLen; ++i ) {
        sUri[iPrefixLen + i] = (sRelative[i] == '\\') ? '/' : sRelative[i];
    }
    sUri[iPrefixLen + iRelativeLen] = '\0';
    xllm__free_cstr(&sRelative);
    return sUri;
}

static int xllm__memory_make_file_record_id(
    const char *sPath,
    char **psRecordId
)
{
    char sBuffer[96];
    uint64 uHash;
    int iWritten;

    if ( !psRecordId || !sPath || !sPath[0] ) {
        return XRT_NET_ERROR;
    }

    uHash = xllm__memory_hash_namespace(sPath);
    iWritten = snprintf(
        sBuffer,
        sizeof(sBuffer),
        "file:%08x%08x",
        (unsigned)(uHash >> 32u),
        (unsigned)(uHash & 0xffffffffu)
    );
    if ( iWritten <= 0 || (size_t)iWritten >= sizeof(sBuffer) ) {
        return XRT_NET_ERROR;
    }

    *psRecordId = xllm__dup_cstr(sBuffer);
    return *psRecordId ? XRT_NET_OK : XRT_NET_ERROR;
}

static int xllm__memory_make_file_record_id_prefixed(
    const char *sPrefix,
    const char *sPath,
    char **psRecordId
)
{
    char sBuffer[160];
    uint64 uHash;
    int iWritten;

    if ( !psRecordId || !sPath || !sPath[0] ) {
        return XRT_NET_ERROR;
    }
    if ( !sPrefix || !sPrefix[0] ) {
        return xllm__memory_make_file_record_id(sPath, psRecordId);
    }

    uHash = xllm__memory_hash_namespace(sPath);
    iWritten = snprintf(
        sBuffer,
        sizeof(sBuffer),
        "%s:%08x%08x",
        sPrefix,
        (unsigned)(uHash >> 32u),
        (unsigned)(uHash & 0xffffffffu)
    );
    if ( iWritten <= 0 || (size_t)iWritten >= sizeof(sBuffer) ) {
        return XRT_NET_ERROR;
    }

    *psRecordId = xllm__dup_cstr(sBuffer);
    return *psRecordId ? XRT_NET_OK : XRT_NET_ERROR;
}

static char *xllm__memory_dup_relative_path(
    const char *sRootPath,
    const char *sPath
)
{
    size_t iRootLength;
    const char *sRelative;

    if ( !sPath || !sPath[0] ) {
        return NULL;
    }
    if ( !sRootPath || !sRootPath[0] ) {
        return xllm__dup_cstr(xllm__memory_path_basename_ptr(sPath));
    }

    iRootLength = strlen(sRootPath);
    if ( xllm__memory_ascii_strnicmp(sRootPath, sPath, iRootLength) != 0 ) {
        return xllm__dup_cstr(xllm__memory_path_basename_ptr(sPath));
    }
    sRelative = sPath + iRootLength;
    while ( *sRelative == '\\' || *sRelative == '/' ) {
        ++sRelative;
    }
    if ( !sRelative[0] ) {
        sRelative = xllm__memory_path_basename_ptr(sPath);
    }
    return xllm__dup_cstr(sRelative);
}

static int xllm__memory_get_file_size(
    const char *sPath,
    uint64 *puFileSize
)
{
    FILE *pFile = NULL;
    long iFileSize;

    if ( puFileSize ) {
        *puFileSize = 0u;
    }
    if ( !sPath || !sPath[0] || !puFileSize ) {
        return XRT_NET_ERROR;
    }

    pFile = fopen(sPath, "rb");
    if ( !pFile ) {
        return XRT_NET_ERROR;
    }
    if ( fseek(pFile, 0, SEEK_END) != 0 ) {
        fclose(pFile);
        return XRT_NET_ERROR;
    }
    iFileSize = ftell(pFile);
    fclose(pFile);
    if ( iFileSize < 0 ) {
        return XRT_NET_ERROR;
    }
    *puFileSize = (uint64)iFileSize;
    return XRT_NET_OK;
}

static int xllm__memory_get_file_mtime_unix(
    const char *sPath,
    int64 *piMtimeUnix
)
{
    struct _stat64 tStat;

    if ( piMtimeUnix ) {
        *piMtimeUnix = 0;
    }
    if ( !sPath || !sPath[0] || !piMtimeUnix ) {
        return XRT_NET_ERROR;
    }
    if ( _stat64(sPath, &tStat) != 0 ) {
        return XRT_NET_ERROR;
    }
    *piMtimeUnix = (int64)tStat.st_mtime;
    return XRT_NET_OK;
}

static bool xllm__memory_path_is_under_root_ci(
    const char *sRootPath,
    const char *sPath,
    const char **psRelative
)
{
    size_t iRootLength;
    const char *sRelative;

    if ( psRelative ) {
        *psRelative = NULL;
    }
    if ( !sRootPath || !sRootPath[0] || !sPath || !sPath[0] ) {
        return false;
    }

    iRootLength = strlen(sRootPath);
    if ( xllm__memory_ascii_strnicmp(sRootPath, sPath, iRootLength) != 0 ) {
        return false;
    }

    sRelative = sPath + iRootLength;
    if ( sRelative > sPath ) {
        char ch = sPath[iRootLength - 1u];
        if ( ch != '\\' && ch != '/' && *sRelative && *sRelative != '\\' && *sRelative != '/' ) {
            return false;
        }
    }
    while ( *sRelative == '\\' || *sRelative == '/' ) {
        ++sRelative;
    }
    if ( psRelative ) {
        *psRelative = sRelative;
    }
    return true;
}

static bool xllm__memory_directory_path_should_be_ingested(
    const xllm_memory_ingest_directory_options *pOptions,
    const char *sPath
)
{
    const char *sAllowedExtensions;
    const char *sIgnoredDirectories;
    const char *sIgnoredExtensions;
    const char *sIgnoredPathPatterns;
    const char *sRelativePath = NULL;
    uint64 uFileSize = 0u;

    if ( !pOptions || !sPath || !sPath[0] ) {
        return false;
    }
    if ( !xllm__memory_path_is_under_root_ci(pOptions->sPath, sPath, &sRelativePath) ) {
        return false;
    }
    if ( xllm__memory_get_file_size(sPath, &uFileSize) != XRT_NET_OK ) {
        return false;
    }

    sAllowedExtensions = pOptions->sAllowedExtensions;
    sIgnoredDirectories = pOptions->sIgnoredDirectories;
    sIgnoredExtensions = pOptions->sIgnoredExtensions;
    sIgnoredPathPatterns = pOptions->sIgnoredPathPatterns;

    if ( !sAllowedExtensions || !sAllowedExtensions[0] ) {
        sAllowedExtensions = XLLM__MEMORY_WORKSPACE_ALLOWED_EXTENSIONS;
    }
    if ( !sIgnoredDirectories || !sIgnoredDirectories[0] ) {
        sIgnoredDirectories = XLLM__MEMORY_WORKSPACE_IGNORED_DIRECTORIES;
    }
    if ( !sIgnoredExtensions || !sIgnoredExtensions[0] ) {
        sIgnoredExtensions = XLLM__MEMORY_WORKSPACE_IGNORED_EXTENSIONS;
    }

    if ( !sRelativePath || !sRelativePath[0] ) {
        sRelativePath = sPath;
    }
    if ( pOptions->bSkipHidden && xllm__memory_path_has_hidden_component(sRelativePath) ) {
        return false;
    }
    if ( xllm__memory_path_has_ignored_directory(sRelativePath, sIgnoredDirectories) ) {
        return false;
    }
    if ( xllm__memory_path_matches_ignored_patterns(sIgnoredPathPatterns, sRelativePath) ) {
        return false;
    }
    if ( xllm__memory_extension_is_ignored(sIgnoredExtensions, sRelativePath) ) {
        return false;
    }
    if ( !xllm__memory_extension_is_allowed(sAllowedExtensions, sRelativePath) ) {
        return false;
    }
    if ( pOptions->uMaxFileBytes > 0u && uFileSize > pOptions->uMaxFileBytes ) {
        return false;
    }
    return true;
}

static xvalue xllm__memory_make_file_metadata(
    xvalue tUserMetadata,
    const char *sRootPath,
    const char *sPath,
    uint64 uFileSize,
    int64 iMtimeUnix
)
{
    xvalue tMetadata = 0;
    char *sRelativePath = NULL;
    const char *sBasename;
    const char *sExtension;

    tMetadata = xllm__memory_create_shared_table_copy(tUserMetadata);
    if ( !tMetadata ) {
        return 0;
    }

    sRelativePath = xllm__memory_dup_relative_path(sRootPath, sPath);
    sBasename = xllm__memory_path_basename_ptr(sPath);
    sExtension = xllm__memory_path_extension_ptr(sPath);

    if ( !xllm__memory_table_set_owned_text(tMetadata, XLLM__MEMORY_METADATA_KEY_PATH, sPath) ||
         !xllm__memory_table_set_owned_text(tMetadata, XLLM__MEMORY_METADATA_KEY_RELATIVE_PATH, sRelativePath ? sRelativePath : "") ||
         !xllm__memory_table_set_owned_text(tMetadata, XLLM__MEMORY_METADATA_KEY_BASENAME, sBasename ? sBasename : "") ||
         !xllm__memory_table_set_owned_text(tMetadata, XLLM__MEMORY_METADATA_KEY_EXTENSION, sExtension ? sExtension : "") ||
         !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_BYTES, 0u, (int64)uFileSize) ||
         !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_MTIME_UNIX, 0u, iMtimeUnix) ) {
        if ( sRelativePath ) {
            xllm__free_cstr(&sRelativePath);
        }
        xvoUnref(tMetadata);
        return 0;
    }

    if ( sRelativePath ) {
        xllm__free_cstr(&sRelativePath);
    }
    return tMetadata;
}

static bool xllm__memory_record_matches_file_fingerprint(
    const xllm__memory_record_entry *pRecord,
    const char *sPath,
    uint64 uFileSize,
    int64 iMtimeUnix
)
{
    if ( !pRecord || !pRecord->tMetadata || xvoType(pRecord->tMetadata) != XVO_DT_TABLE ) {
        return false;
    }
    if ( xllm__memory_ascii_stricmp((const char *)xvoTableGetText(pRecord->tMetadata, XLLM__MEMORY_METADATA_KEY_PATH, 0u), sPath) != 0 ) {
        return false;
    }
    if ( xvoTableGetInt(pRecord->tMetadata, XLLM__MEMORY_METADATA_KEY_BYTES, 0u) != (int64)uFileSize ) {
        return false;
    }
    if ( xvoTableGetInt(pRecord->tMetadata, XLLM__MEMORY_METADATA_KEY_MTIME_UNIX, 0u) != iMtimeUnix ) {
        return false;
    }
    return true;
}

static bool xllm__memory_record_matches_content_hash(
    const xllm__memory_record_entry *pRecord,
    uint64 uContentHash
)
{
    if ( !pRecord || uContentHash == 0u ) {
        return false;
    }
    if ( pRecord->tMetadata && xvoType(pRecord->tMetadata) == XVO_DT_TABLE ) {
        int64 iStoredHash = xvoTableGetInt(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_CONTENT_HASH, 0u);
        if ( iStoredHash != 0 && (uint64)iStoredHash == uContentHash ) {
            return true;
        }
    }
    return xllm__memory_hash_text(pRecord->sText) == uContentHash;
}

static int xllm__memory_make_file_content_metadata(
    xvalue tUserMetadata,
    uint64 uContentHash,
    xvalue *ptMetadata
)
{
    xvalue tMetadata;

    if ( ptMetadata ) {
        *ptMetadata = 0;
    }
    if ( !ptMetadata ) {
        return XRT_NET_ERROR;
    }

    tMetadata = xllm__memory_create_shared_table_copy(tUserMetadata);
    if ( !tMetadata ) {
        return XRT_NET_ERROR;
    }
    if ( !xvoTableSetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_CONTENT_HASH, 0u, (int64)uContentHash) ) {
        xvoUnref(tMetadata);
        return XRT_NET_ERROR;
    }
    *ptMetadata = tMetadata;
    return XRT_NET_OK;
}

static int xllm__memory_read_text_file(
    const char *sPath,
    uint64 uMaxFileBytes,
    char **psText,
    size_t *piSize,
    xllm_error *pError
)
{
    FILE *pFile = NULL;
    long iFileSize;
    size_t iRead;
    char *sBuffer = NULL;
    size_t i;

    if ( !psText || !sPath || !sPath[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory ingest file requires a path");
        return XRT_NET_ERROR;
    }

    *psText = NULL;
    if ( piSize ) {
        *piSize = 0u;
    }

    pFile = fopen(sPath, "rb");
    if ( !pFile ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "failed to open memory ingest file");
        return XRT_NET_ERROR;
    }
    if ( fseek(pFile, 0, SEEK_END) != 0 ) {
        fclose(pFile);
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "failed to seek memory ingest file");
        return XRT_NET_ERROR;
    }
    iFileSize = ftell(pFile);
    if ( iFileSize < 0 ) {
        fclose(pFile);
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "failed to stat memory ingest file");
        return XRT_NET_ERROR;
    }
    if ( uMaxFileBytes > 0u && (uint64)iFileSize > uMaxFileBytes ) {
        fclose(pFile);
        xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_INPUT_TYPE, "memory ingest file exceeds max_file_bytes");
        return XRT_NET_ERROR;
    }
    if ( fseek(pFile, 0, SEEK_SET) != 0 ) {
        fclose(pFile);
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "failed to rewind memory ingest file");
        return XRT_NET_ERROR;
    }

    sBuffer = (char *)xrtCalloc((size_t)iFileSize + 1u, sizeof(char));
    if ( !sBuffer ) {
        fclose(pFile);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory ingest buffer");
        return XRT_NET_ERROR;
    }

    iRead = fread(sBuffer, 1u, (size_t)iFileSize, pFile);
    fclose(pFile);
    if ( iRead != (size_t)iFileSize ) {
        xrtFree(sBuffer);
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "failed to read memory ingest file");
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < iRead; ++i ) {
        if ( sBuffer[i] == '\0' ) {
            xrtFree(sBuffer);
            xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_INPUT_TYPE, "memory ingest file does not accept binary content");
            return XRT_NET_ERROR;
        }
    }

    sBuffer[iRead] = '\0';
    *psText = sBuffer;
    if ( piSize ) {
        *piSize = iRead;
    }
    return XRT_NET_OK;
}

static bool xllm__memory_existing_record_matches_file_content(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId,
    const char *sPath,
    uint64 uMaxFileBytes,
    uint64 *puContentHash
)
{
    char *sText = NULL;
    size_t iTextSize = 0u;
    uint64 uContentHash;
    size_t iExisting;
    bool bMatches = false;

    if ( puContentHash ) {
        *puContentHash = 0u;
    }
    if ( !pMemory || !sRecordId || !sRecordId[0] || !sPath || !sPath[0] ) {
        return false;
    }
    if ( xllm__memory_read_text_file(sPath, uMaxFileBytes, &sText, &iTextSize, NULL) != XRT_NET_OK ) {
        return false;
    }
    uContentHash = xllm__memory_hash_bytes(sText, iTextSize);
    if ( puContentHash ) {
        *puContentHash = uContentHash;
    }

    xrtMutexLock(pMemory->pMutex);
    iExisting = xllm__memory_find_record_index_locked(pMemory, eScope, sRecordId);
    if ( iExisting != (size_t)-1 ) {
        bMatches = xllm__memory_record_matches_content_hash(&pMemory->pRecords[iExisting], uContentHash);
    }
    xrtMutexUnlock(pMemory->pMutex);

    xrtFree(sText);
    return bMatches;
}

static int xllm__memory_ingest_directory_callback(
    const char *sPath,
    size_t iPathLength,
    int bDir,
    void *pData,
    void *pParam
)
{
    xllm__memory_directory_ingest_state *pState = (xllm__memory_directory_ingest_state *)pParam;
    xllm_memory_ingest_file_options tFileOptions;
    const char *sAllowedExtensions;
    const char *sIgnoredDirectories;
    const char *sIgnoredExtensions;
    const char *sIgnoredPathPatterns;
    const char *sSourceUriPrefix;
    const char *sFilterPath = sPath;
    char *sRelativeTitle = NULL;
    char *sRecordId = NULL;
    char *sSourceUri = NULL;
    xvalue tMetadata = 0;
    uint64 uFileSize = 0u;
    int64 iMtimeUnix = 0;
    int iStatus;
    size_t iExisting = (size_t)-1;
    xllm_error tIngestError;

#define XLLM__MEMORY_CAPTURE_SKIP(reasonValue, fileBytesValue) \
    do { \
        ++pState->pResult->uSkippedFileCount; \
        (void)xllm__memory_append_skipped_file_info( \
            &pState->pResult->pSkippedFiles, \
            &pState->pResult->iSkippedDetailCount, \
            pState->sRootPath, \
            sPath, \
            sFilterPath, \
            sSourceUriPrefix, \
            (reasonValue), \
            (fileBytesValue) \
        ); \
        return 0; \
    } while (0)

#define XLLM__MEMORY_CAPTURE_FAIL(reasonValue, fileBytesValue, errorPtr) \
    do { \
        ++pState->pResult->uFailedFileCount; \
        (void)xllm__memory_append_failed_file_info( \
            &pState->pResult->pFailedFiles, \
            &pState->pResult->iFailedDetailCount, \
            pState->sRootPath, \
            sPath, \
            sFilterPath, \
            sSourceUriPrefix, \
            (reasonValue), \
            (fileBytesValue), \
            (errorPtr) \
        ); \
        return 0; \
    } while (0)

    (void)iPathLength;
    (void)pData;

    if ( !pState || !pState->pMemory || !pState->pOptions || !pState->pResult ) {
        return 1;
    }
    if ( bDir != 0 ) {
        return 0;
    }
    xllm_error_init(&tIngestError);

    sAllowedExtensions = pState->pOptions->sAllowedExtensions;
    sIgnoredDirectories = pState->pOptions->sIgnoredDirectories;
    sIgnoredExtensions = pState->pOptions->sIgnoredExtensions;
    sIgnoredPathPatterns = pState->pOptions->sIgnoredPathPatterns;
    sSourceUriPrefix = pState->pOptions->sSourceUriPrefix;
    if ( pState->pOptions->bUseWorkspaceDefaults ) {
        if ( !sAllowedExtensions || !sAllowedExtensions[0] ) {
            sAllowedExtensions = XLLM__MEMORY_WORKSPACE_ALLOWED_EXTENSIONS;
        }
        if ( !sIgnoredDirectories || !sIgnoredDirectories[0] ) {
            sIgnoredDirectories = XLLM__MEMORY_WORKSPACE_IGNORED_DIRECTORIES;
        }
        if ( !sIgnoredExtensions || !sIgnoredExtensions[0] ) {
            sIgnoredExtensions = XLLM__MEMORY_WORKSPACE_IGNORED_EXTENSIONS;
        }
        if ( !sSourceUriPrefix || !sSourceUriPrefix[0] ) {
            sSourceUriPrefix = XLLM__MEMORY_WORKSPACE_DEFAULT_SOURCE_URI_PREFIX;
        }
    }
    if ( pState->sRootPath && pState->sRootPath[0] ) {
        size_t iRootLength = strlen(pState->sRootPath);
        if ( xllm__memory_ascii_strnicmp(pState->sRootPath, sPath, iRootLength) == 0 ) {
            sFilterPath = sPath + iRootLength;
            while ( *sFilterPath == '\\' || *sFilterPath == '/' ) {
                ++sFilterPath;
            }
            if ( !sFilterPath[0] ) {
                sFilterPath = sPath;
            }
        }
    }

    ++pState->pResult->uVisitedFileCount;
    if ( pState->pOptions->bSkipHidden && xllm__memory_path_has_hidden_component(sFilterPath) ) {
        XLLM__MEMORY_CAPTURE_SKIP(XLLM_MEMORY_SKIP_HIDDEN, 0u);
    }
    if ( xllm__memory_path_has_ignored_directory(sFilterPath, sIgnoredDirectories) ) {
        XLLM__MEMORY_CAPTURE_SKIP(XLLM_MEMORY_SKIP_IGNORED_DIRECTORY, 0u);
    }
    if ( xllm__memory_path_matches_ignored_patterns(sIgnoredPathPatterns, sFilterPath) ) {
        XLLM__MEMORY_CAPTURE_SKIP(XLLM_MEMORY_SKIP_IGNORED_PATH_PATTERN, 0u);
    }
    if ( xllm__memory_extension_is_ignored(sIgnoredExtensions, sFilterPath) ) {
        XLLM__MEMORY_CAPTURE_SKIP(XLLM_MEMORY_SKIP_IGNORED_EXTENSION, 0u);
    }
    if ( !xllm__memory_extension_is_allowed(sAllowedExtensions, sFilterPath) ) {
        XLLM__MEMORY_CAPTURE_SKIP(XLLM_MEMORY_SKIP_DISALLOWED_EXTENSION, 0u);
    }
    if ( pState->pOptions->uMaxFileBytes > 0u ) {
        if ( xllm__memory_get_file_size(sPath, &uFileSize) != XRT_NET_OK ) {
            XLLM__MEMORY_CAPTURE_FAIL(XLLM_MEMORY_FAIL_GET_SIZE, 0u, NULL);
        }
        if ( uFileSize > pState->pOptions->uMaxFileBytes ) {
            XLLM__MEMORY_CAPTURE_SKIP(XLLM_MEMORY_SKIP_TOO_LARGE, uFileSize);
        }
    }
    if ( xllm__memory_get_file_mtime_unix(sPath, &iMtimeUnix) != XRT_NET_OK ) {
        XLLM__MEMORY_CAPTURE_FAIL(XLLM_MEMORY_FAIL_GET_MTIME, uFileSize, NULL);
    }

    xllm_memory_ingest_file_options_init(&tFileOptions);
    tFileOptions.eScope = pState->pOptions->eScope;
    tFileOptions.sPath = sPath;
    tFileOptions.bReplaceExisting = pState->pOptions->bReplaceExisting;
    tFileOptions.uMaxFileBytes = pState->pOptions->uMaxFileBytes;
    tFileOptions.uChunkChars = pState->pOptions->uChunkChars;
    tFileOptions.uChunkOverlapChars = pState->pOptions->uChunkOverlapChars;
    tFileOptions.tVendorExtra = pState->pOptions->tVendorExtra;

    sRelativeTitle = xllm__memory_dup_relative_path(pState->sRootPath, sPath);
    if ( sRelativeTitle ) {
        tFileOptions.sTitle = sRelativeTitle;
    }
    if ( pState->pOptions->sRecordIdPrefix && pState->pOptions->sRecordIdPrefix[0] ) {
        if ( xllm__memory_make_file_record_id_prefixed(pState->pOptions->sRecordIdPrefix, sPath, &sRecordId) == XRT_NET_OK ) {
            tFileOptions.sRecordId = sRecordId;
        }
    } else if ( xllm__memory_make_file_record_id(sPath, &sRecordId) == XRT_NET_OK ) {
        tFileOptions.sRecordId = sRecordId;
    }
    if ( sSourceUriPrefix && sSourceUriPrefix[0] ) {
        sSourceUri = xllm__memory_make_prefixed_relative_source_uri(sSourceUriPrefix, pState->sRootPath, sPath);
        if ( sSourceUri ) {
            tFileOptions.sSourceUri = sSourceUri;
        }
    }
    tMetadata = xllm__memory_make_file_metadata(pState->pOptions->tMetadata, pState->sRootPath, sPath, uFileSize, iMtimeUnix);
    if ( !tMetadata ) {
        xllm__free_cstr(&sRelativeTitle);
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sSourceUri);
        XLLM__MEMORY_CAPTURE_FAIL(XLLM_MEMORY_FAIL_BUILD_METADATA, uFileSize, NULL);
    }
    tFileOptions.tMetadata = tMetadata;
    if ( pState->pOptions->bSkipUnchanged && tFileOptions.sRecordId && tFileOptions.sRecordId[0] ) {
        bool bUnchanged = false;

        xrtMutexLock(pState->pMemory->pMutex);
        iExisting = xllm__memory_find_record_index_locked(pState->pMemory, tFileOptions.eScope, tFileOptions.sRecordId);
        if ( iExisting != (size_t)-1 &&
             xllm__memory_record_matches_file_fingerprint(&pState->pMemory->pRecords[iExisting], sPath, uFileSize, iMtimeUnix) ) {
            bUnchanged = true;
        }
        xrtMutexUnlock(pState->pMemory->pMutex);
        if ( !bUnchanged && iExisting != (size_t)-1 ) {
            bUnchanged = xllm__memory_existing_record_matches_file_content(
                pState->pMemory,
                tFileOptions.eScope,
                tFileOptions.sRecordId,
                sPath,
                pState->pOptions->uMaxFileBytes,
                NULL
            );
        }
        if ( bUnchanged ) {
            xvoUnref(tMetadata);
            xllm__free_cstr(&sRelativeTitle);
            xllm__free_cstr(&sRecordId);
            xllm__free_cstr(&sSourceUri);
            XLLM__MEMORY_CAPTURE_SKIP(XLLM_MEMORY_SKIP_UNCHANGED, uFileSize);
        }
    }

    iStatus = xllm_memory_ingest_file(pState->pMemory, &tFileOptions, &tIngestError);
    if ( iStatus == XRT_NET_OK ) {
        size_t iCurrent;

        ++pState->pResult->uIngestedFileCount;
        xrtMutexLock(pState->pMemory->pMutex);
        iCurrent = xllm__memory_find_record_index_locked(pState->pMemory, tFileOptions.eScope, tFileOptions.sRecordId);
        if ( iExisting != (size_t)-1 ) {
            ++pState->pResult->uUpdatedRecordCount;
            if ( iCurrent != (size_t)-1 ) {
                (void)xllm__memory_append_record_info_clone(
                    &pState->pResult->pUpdatedRecords,
                    &pState->pResult->iUpdatedDetailCount,
                    &pState->pMemory->pRecords[iCurrent]
                );
            }
        } else {
            ++pState->pResult->uCreatedRecordCount;
            if ( iCurrent != (size_t)-1 ) {
                (void)xllm__memory_append_record_info_clone(
                    &pState->pResult->pCreatedRecords,
                    &pState->pResult->iCreatedDetailCount,
                    &pState->pMemory->pRecords[iCurrent]
                );
            }
        }
        xrtMutexUnlock(pState->pMemory->pMutex);
    } else {
        ++pState->pResult->uFailedFileCount;
        (void)xllm__memory_append_failed_file_info(
            &pState->pResult->pFailedFiles,
            &pState->pResult->iFailedDetailCount,
            pState->sRootPath,
            sPath,
            sFilterPath,
            sSourceUriPrefix,
            XLLM_MEMORY_FAIL_INGEST,
            uFileSize,
            &tIngestError
        );
        xllm_error_free(&tIngestError);
        return 0;
    }

    xllm__free_cstr(&sRelativeTitle);
    xllm__free_cstr(&sRecordId);
    xllm__free_cstr(&sSourceUri);
    if ( tMetadata ) {
        xvoUnref(tMetadata);
    }
    xllm_error_free(&tIngestError);
#undef XLLM__MEMORY_CAPTURE_FAIL
#undef XLLM__MEMORY_CAPTURE_SKIP
    return 0;
}

static int xllm__memory_record_rechunk(
    xllm_memory *pMemory,
    xllm__memory_record_entry *pRecord,
    uint32 uChunkChars,
    uint32 uChunkOverlapChars
)
{
    xllm__chunk_entry *pChunks = NULL;
    size_t iChunkCount = 0u;
    size_t iChunkCapacity = 0u;
    size_t i;

    if ( !pMemory || !pRecord || !pRecord->sText ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < pRecord->iChunkCount; ++i ) {
        xllm__memory_chunk_free(&pRecord->pChunks[i]);
    }
    if ( pRecord->pChunks ) {
        xrtFree(pRecord->pChunks);
    }
    pRecord->pChunks = NULL;
    pRecord->iChunkCount = 0u;
    pRecord->iChunkCapacity = 0u;

    if ( xllm__chunk_text(
            pRecord->sText,
            uChunkChars > 0u ? uChunkChars : pMemory->uDefaultChunkChars,
            uChunkOverlapChars > 0u ? uChunkOverlapChars : pMemory->uDefaultChunkOverlapChars,
            &pChunks,
            &iChunkCount,
            &iChunkCapacity
         ) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < iChunkCount; ++i ) {
        xllm__memory_chunk_entry tChunk;

        memset(&tChunk, 0, sizeof(tChunk));
        tChunk.sText = xllm__dup_cstr(pChunks[i].sText);
        tChunk.uChunkIndex = pChunks[i].uChunkIndex;
        tChunk.iStartByte = pChunks[i].iStartByte;
        tChunk.iEndByte = pChunks[i].iEndByte;
        tChunk.uContentHash = xllm__memory_hash_text(pChunks[i].sText);
        if ( !tChunk.sText ) {
            xllm__chunk_entries_free(pChunks, iChunkCount);
            return XRT_NET_ERROR;
        }
        if ( xllm__memory_make_chunk_id(pMemory->sNamespace, pRecord->sRecordId, tChunk.uChunkIndex, &tChunk.sChunkId) != XRT_NET_OK ) {
            xllm__memory_chunk_free(&tChunk);
            xllm__chunk_entries_free(pChunks, iChunkCount);
            return XRT_NET_ERROR;
        }
        if ( xllm__memory_chunk_assign_default_profiles(pMemory, pRecord, &tChunk) != XRT_NET_OK ) {
            xllm__memory_chunk_free(&tChunk);
            xllm__chunk_entries_free(pChunks, iChunkCount);
            return XRT_NET_ERROR;
        }

        if ( xllm__append_buffer(
                (void **)&pRecord->pChunks,
                sizeof(tChunk),
                &pRecord->iChunkCount,
                &pRecord->iChunkCapacity,
                &tChunk
             ) != XRT_NET_OK ) {
            xllm__memory_chunk_free(&tChunk);
            xllm__chunk_entries_free(pChunks, iChunkCount);
            return XRT_NET_ERROR;
        }
    }
    if ( xllm__memory_record_assign_chunk_adjacency(pRecord) != XRT_NET_OK ) {
        xllm__chunk_entries_free(pChunks, iChunkCount);
        return XRT_NET_ERROR;
    }

    xllm__chunk_entries_free(pChunks, iChunkCount);
    return pRecord->iChunkCount > 0u ? XRT_NET_OK : XRT_NET_ERROR;
}

static int xllm__memory_record_embed_chunks(
    xllm_memory *pMemory,
    xllm__memory_record_entry *pRecord,
    xllm_error *pError
)
{
    size_t i;

    if ( !pMemory || !pRecord ) {
        return XRT_NET_ERROR;
    }
    if ( !pMemory->tEmbedder.pfnEmbedText ) {
        return XRT_NET_OK;
    }

    for ( i = 0u; i < pRecord->iChunkCount; ++i ) {
        xllm_memory_embedding tEmbedding;
        float *pfCopy;

        memset(&tEmbedding, 0, sizeof(tEmbedding));
        if ( xllm__memory_embed_text(
                &pMemory->tEmbedder,
                XLLM_MEMORY_EMBED_DOCUMENT,
                pRecord->pChunks[i].sText,
                &tEmbedding,
                pError
             ) != XRT_NET_OK ) {
            xllm__memory_embedding_reset_with_embedder(&pMemory->tEmbedder, &tEmbedding);
            return XRT_NET_ERROR;
        }
        pfCopy = (float *)xrtCalloc((size_t)tEmbedding.uValueCount, sizeof(float));
        if ( !pfCopy ) {
            xllm__memory_embedding_reset_with_embedder(&pMemory->tEmbedder, &tEmbedding);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate chunk embedding");
            return XRT_NET_ERROR;
        }
        memcpy(pfCopy, tEmbedding.pfValues, (size_t)tEmbedding.uValueCount * sizeof(float));
        pRecord->pChunks[i].pfEmbedding = pfCopy;
        pRecord->pChunks[i].uEmbeddingDim = tEmbedding.uValueCount;
        xllm__memory_embedding_reset_with_embedder(&pMemory->tEmbedder, &tEmbedding);
    }

    return XRT_NET_OK;
}

static char *xllm__memory_ascii_lower_copy(const char *sText)
{
    size_t i;
    size_t iLen;
    char *sCopy;

    if ( !sText ) {
        return NULL;
    }

    iLen = strlen(sText);
    sCopy = (char *)xrtCalloc(iLen + 1u, sizeof(char));
    if ( !sCopy ) {
        return NULL;
    }

    for ( i = 0u; i < iLen; ++i ) {
        unsigned char c = (unsigned char)sText[i];
        sCopy[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
    }
    sCopy[iLen] = '\0';
    return sCopy;
}

enum {
    XLLM__MEMORY_SPARSE_MAX_QUERY_TERMS = 32,
    XLLM__MEMORY_SPARSE_MAX_TERM_BYTES = 96
};

typedef struct {
    char sTerm[XLLM__MEMORY_SPARSE_MAX_TERM_BYTES];
    uint32 uQueryCount;
    uint32 uDocumentFrequency;
} xllm__memory_sparse_query_term;

typedef struct {
    xllm__memory_sparse_query_term pTerms[XLLM__MEMORY_SPARSE_MAX_QUERY_TERMS];
    size_t iTermCount;
    uint32 uDocumentCount;
    double fAverageDocumentLength;
} xllm__memory_sparse_query;

static bool xllm__memory_sparse_next_token(
    const char **ppText,
    char *sToken,
    size_t iTokenCapacity
)
{
    const char *p;
    size_t iTokenLength = 0u;

    if ( !ppText || !*ppText || !sToken || iTokenCapacity == 0u ) {
        return false;
    }

    p = *ppText;
    while ( *p ) {
        while ( *p && !isalnum((unsigned char)*p) ) {
            ++p;
        }
        while ( *p && isalnum((unsigned char)*p) ) {
            unsigned char c = (unsigned char)*p;
            if ( iTokenLength + 1u < iTokenCapacity ) {
                sToken[iTokenLength++] =
                    (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
            }
            ++p;
        }
        if ( iTokenLength >= 2u ) {
            sToken[iTokenLength] = '\0';
            *ppText = p;
            return true;
        }
        iTokenLength = 0u;
    }

    sToken[0] = '\0';
    *ppText = p;
    return false;
}

static uint32 xllm__memory_sparse_token_count(const char *sText)
{
    const char *p = sText;
    char sToken[XLLM__MEMORY_SPARSE_MAX_TERM_BYTES];
    uint32 uCount = 0u;

    while ( xllm__memory_sparse_next_token(&p, sToken, sizeof(sToken)) ) {
        ++uCount;
    }
    return uCount;
}

static uint32 xllm__memory_sparse_term_count(
    const char *sText,
    const char *sTerm
)
{
    const char *p = sText;
    char sToken[XLLM__MEMORY_SPARSE_MAX_TERM_BYTES];
    uint32 uCount = 0u;

    if ( !sText || !sTerm || !sTerm[0] ) {
        return 0u;
    }
    while ( xllm__memory_sparse_next_token(&p, sToken, sizeof(sToken)) ) {
        if ( strcmp(sToken, sTerm) == 0 ) {
            ++uCount;
        }
    }
    return uCount;
}

static bool xllm__memory_sparse_phrase_contains_ci(
    const char *sText,
    const char *sQuery
)
{
    char *sTextLower = NULL;
    char *sQueryLower = NULL;
    char *p;
    size_t iQueryLength;

    if ( !sText || !sText[0] || !sQuery || !sQuery[0] ) {
        return false;
    }

    sTextLower = xllm__memory_ascii_lower_copy(sText);
    sQueryLower = xllm__memory_ascii_lower_copy(sQuery);
    if ( !sTextLower || !sQueryLower ) {
        xllm__free_cstr(&sTextLower);
        xllm__free_cstr(&sQueryLower);
        return false;
    }

    iQueryLength = strlen(sQueryLower);
    p = sTextLower;
    while ( (p = strstr(p, sQueryLower)) != NULL ) {
        bool bStartBoundary = (p == sTextLower) || !isalnum((unsigned char)*(p - 1));
        bool bEndBoundary = !isalnum((unsigned char)p[iQueryLength]);
        if ( bStartBoundary && bEndBoundary ) {
            xllm__free_cstr(&sTextLower);
            xllm__free_cstr(&sQueryLower);
            return true;
        }
        ++p;
    }

    xllm__free_cstr(&sTextLower);
    xllm__free_cstr(&sQueryLower);
    return false;
}

static void xllm__memory_sparse_query_add_term(
    xllm__memory_sparse_query *pQuery,
    const char *sTerm
)
{
    size_t i;

    if ( !pQuery || !sTerm || !sTerm[0] ) {
        return;
    }
    for ( i = 0u; i < pQuery->iTermCount; ++i ) {
        if ( strcmp(pQuery->pTerms[i].sTerm, sTerm) == 0 ) {
            ++pQuery->pTerms[i].uQueryCount;
            return;
        }
    }
    if ( pQuery->iTermCount >= XLLM__MEMORY_SPARSE_MAX_QUERY_TERMS ) {
        return;
    }
    snprintf(
        pQuery->pTerms[pQuery->iTermCount].sTerm,
        sizeof(pQuery->pTerms[pQuery->iTermCount].sTerm),
        "%s",
        sTerm
    );
    pQuery->pTerms[pQuery->iTermCount].uQueryCount = 1u;
    ++pQuery->iTermCount;
}

static void xllm__memory_sparse_query_init(
    xllm__memory_sparse_query *pQuery,
    const char *sQuery
)
{
    const char *p = sQuery;
    char sToken[XLLM__MEMORY_SPARSE_MAX_TERM_BYTES];

    if ( !pQuery ) {
        return;
    }
    memset(pQuery, 0, sizeof(*pQuery));
    while ( xllm__memory_sparse_next_token(&p, sToken, sizeof(sToken)) ) {
        xllm__memory_sparse_query_add_term(pQuery, sToken);
    }
}

static void xllm__memory_sparse_query_prepare_corpus_locked(
    const xllm_memory *pMemory,
    xllm__memory_sparse_query *pQuery
)
{
    uint64 uTotalDocumentLength = 0u;
    size_t i;

    if ( !pMemory || !pQuery || pQuery->iTermCount == 0u ) {
        return;
    }

    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        const xllm__memory_record_entry *pRecord = &pMemory->pRecords[i];
        size_t j;

        for ( j = 0u; j < pRecord->iChunkCount; ++j ) {
            const xllm__memory_chunk_entry *pChunk = &pRecord->pChunks[j];
            size_t k;

            ++pQuery->uDocumentCount;
            uTotalDocumentLength += (uint64)xllm__memory_sparse_token_count(pChunk->sText);
            for ( k = 0u; k < pQuery->iTermCount; ++k ) {
                if ( xllm__memory_sparse_term_count(pChunk->sText, pQuery->pTerms[k].sTerm) > 0u ) {
                    ++pQuery->pTerms[k].uDocumentFrequency;
                }
            }
        }
    }

    if ( pQuery->uDocumentCount > 0u && uTotalDocumentLength > 0u ) {
        pQuery->fAverageDocumentLength = (double)uTotalDocumentLength / (double)pQuery->uDocumentCount;
    }
    if ( pQuery->fAverageDocumentLength <= 0.0 ) {
        pQuery->fAverageDocumentLength = 1.0;
    }
}

static double xllm__memory_score_sparse_chunk(
    const xllm__memory_sparse_query *pQuery,
    const xllm__memory_chunk_entry *pChunk
)
{
    const double fK1 = 1.2;
    const double fB = 0.75;
    double fScore = 0.0;
    uint32 uMatchedTermCount = 0u;
    uint32 uDocumentLength;
    size_t i;

    if ( !pQuery || !pChunk || !pChunk->sText || pQuery->iTermCount == 0u || pQuery->uDocumentCount == 0u ) {
        return 0.0;
    }

    uDocumentLength = xllm__memory_sparse_token_count(pChunk->sText);
    if ( uDocumentLength == 0u ) {
        uDocumentLength = 1u;
    }

    for ( i = 0u; i < pQuery->iTermCount; ++i ) {
        const xllm__memory_sparse_query_term *pTerm = &pQuery->pTerms[i];
        uint32 uTermFrequency = xllm__memory_sparse_term_count(pChunk->sText, pTerm->sTerm);
        double fIdf;
        double fDenominator;

        if ( uTermFrequency == 0u ) {
            continue;
        }
        ++uMatchedTermCount;
        fIdf = log(1.0 + (((double)pQuery->uDocumentCount - (double)pTerm->uDocumentFrequency + 0.5) /
                          ((double)pTerm->uDocumentFrequency + 0.5)));
        fDenominator =
            (double)uTermFrequency +
            fK1 * (1.0 - fB + (fB * ((double)uDocumentLength / pQuery->fAverageDocumentLength)));
        if ( fDenominator > 0.0 ) {
            fScore += fIdf * ((((double)uTermFrequency) * (fK1 + 1.0)) / fDenominator) * (double)pTerm->uQueryCount;
        }
    }

    if ( uMatchedTermCount > 0u ) {
        fScore += ((double)uMatchedTermCount / (double)pQuery->iTermCount);
    }
    return fScore;
}

static double xllm__memory_score_text(const char *sQuery, const char *sText)
{
    char *sQueryLower = NULL;
    char *sTextLower = NULL;
    const char *p;
    double fScore = 0.0;
    uint32 uTokenCount = 0u;
    uint32 uMatchedTokenCount = 0u;

    if ( !sQuery || !sQuery[0] || !sText || !sText[0] ) {
        return 0.0;
    }

    sQueryLower = xllm__memory_ascii_lower_copy(sQuery);
    sTextLower = xllm__memory_ascii_lower_copy(sText);
    if ( !sQueryLower || !sTextLower ) {
        xllm__free_cstr(&sQueryLower);
        xllm__free_cstr(&sTextLower);
        return 0.0;
    }

    if ( strstr(sTextLower, sQueryLower) ) {
        fScore += 2.5;
    }

    p = sQueryLower;
    while ( *p ) {
        char sToken[96];
        size_t iTokenLen = 0u;

        while ( *p && !isalnum((unsigned char)*p) ) {
            ++p;
        }
        while ( *p && isalnum((unsigned char)*p) ) {
            if ( iTokenLen + 1u < sizeof(sToken) ) {
                sToken[iTokenLen++] = *p;
            }
            ++p;
        }
        if ( iTokenLen < 2u ) {
            continue;
        }
        sToken[iTokenLen] = '\0';
        ++uTokenCount;
        if ( strstr(sTextLower, sToken) ) {
            ++uMatchedTokenCount;
            fScore += 1.0;
        }
    }

    if ( uTokenCount > 0u ) {
        fScore += ((double)uMatchedTokenCount / (double)uTokenCount);
    }

    xllm__free_cstr(&sQueryLower);
    xllm__free_cstr(&sTextLower);
    return fScore;
}

static int64 xllm__memory_record_priority(const xllm__memory_record_entry *pRecord)
{
    if ( !pRecord || !pRecord->tMetadata || xvoType(pRecord->tMetadata) != XVO_DT_TABLE ) {
        return 0;
    }

    return xvoTableGetInt(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_PRIORITY, 0u);
}

static double xllm__memory_score_priority_boost(
    const xllm__memory_record_entry *pRecord,
    const xllm_memory_search_options *pOptions
)
{
    double fWeight;
    int64 iPriority;

    if ( !pRecord || !pOptions || !pOptions->tPriorityWeight.bSet ) {
        return 0.0;
    }

    fWeight = pOptions->tPriorityWeight.fValue;
    if ( fWeight == 0.0 ) {
        return 0.0;
    }

    iPriority = xllm__memory_record_priority(pRecord);
    if ( iPriority == 0 ) {
        return 0.0;
    }

    return ((double)iPriority) * fWeight;
}

static int64 xllm__memory_record_updated_at(const xllm__memory_record_entry *pRecord)
{
    if ( !pRecord || !pRecord->tMetadata || xvoType(pRecord->tMetadata) != XVO_DT_TABLE ) {
        return 0;
    }

    return xvoTableGetInt(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_UPDATED_AT_UNIX, 0u);
}

static double xllm__memory_score_recency_boost(
    const xllm__memory_record_entry *pRecord,
    const xllm_memory_search_options *pOptions,
    int64 iNowUnix
)
{
    double fWeight;
    int64 iUpdatedAtUnix;
    double fAgeDays;

    if ( !pRecord || !pOptions || !pOptions->tRecencyWeight.bSet ) {
        return 0.0;
    }

    fWeight = pOptions->tRecencyWeight.fValue;
    if ( fWeight == 0.0 ) {
        return 0.0;
    }

    iUpdatedAtUnix = xllm__memory_record_updated_at(pRecord);
    if ( iUpdatedAtUnix <= 0 ) {
        return 0.0;
    }
    if ( iNowUnix <= 0 || iUpdatedAtUnix >= iNowUnix ) {
        return fWeight;
    }

    fAgeDays = ((double)(iNowUnix - iUpdatedAtUnix)) / 86400.0;
    if ( fAgeDays < 0.0 ) {
        fAgeDays = 0.0;
    }
    return fWeight / (1.0 + fAgeDays);
}

static double xllm__memory_score_metadata_boost(
    const xllm__memory_sparse_query *pSparseQuery,
    const char *sQuery,
    const xllm__memory_record_entry *pRecord
)
{
    double fScore = 0.0;
    const char *sPath = NULL;
    const char *sBasename = NULL;
    size_t i;

    if ( !pRecord || !sQuery || !sQuery[0] ) {
        return 0.0;
    }

    if ( pRecord->sTitle && xllm__memory_sparse_phrase_contains_ci(pRecord->sTitle, sQuery) ) {
        fScore += 0.75;
    }
    if ( pRecord->sSourceUri && xllm__memory_sparse_phrase_contains_ci(pRecord->sSourceUri, sQuery) ) {
        fScore += 0.50;
    }
    if ( pRecord->tMetadata && xvoType(pRecord->tMetadata) == XVO_DT_TABLE ) {
        sPath = (const char *)xvoTableGetText(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_PATH, 0u);
        sBasename = (const char *)xvoTableGetText(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_BASENAME, 0u);
    }
    if ( sPath && xllm__memory_sparse_phrase_contains_ci(sPath, sQuery) ) {
        fScore += 0.60;
    }
    if ( sBasename && xllm__memory_sparse_phrase_contains_ci(sBasename, sQuery) ) {
        fScore += 0.80;
    }
    if ( pSparseQuery && pSparseQuery->iTermCount > 0u ) {
        for ( i = 0u; i < pSparseQuery->iTermCount; ++i ) {
            const char *sTerm = pSparseQuery->pTerms[i].sTerm;
            if ( (pRecord->sTitle && xllm__memory_sparse_term_count(pRecord->sTitle, sTerm) > 0u) ||
                 (pRecord->sSourceUri && xllm__memory_sparse_term_count(pRecord->sSourceUri, sTerm) > 0u) ||
                 (sPath && xllm__memory_sparse_term_count(sPath, sTerm) > 0u) ||
                 (sBasename && xllm__memory_sparse_term_count(sBasename, sTerm) > 0u) ) {
                fScore += 0.10;
            }
        }
    }
    return fScore;
}

static bool xllm__memory_record_is_expired(
    const xllm__memory_record_entry *pRecord,
    int64 iNowUnix
)
{
    int64 iExpiresAtUnix;

    if ( !pRecord || !pRecord->tMetadata || xvoType(pRecord->tMetadata) != XVO_DT_TABLE ) {
        return false;
    }

    iExpiresAtUnix = xvoTableGetInt(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_EXPIRES_AT_UNIX, 0u);
    return iExpiresAtUnix > 0 && iExpiresAtUnix <= iNowUnix;
}

static double xllm__memory_score_chunk_lexical(
    const xllm__memory_sparse_query *pSparseQuery,
    const char *sQuery,
    const xllm__memory_record_entry *pRecord,
    const xllm__memory_chunk_entry *pChunk
)
{
    double fLexicalScore;

    if ( !pChunk ) {
        return 0.0;
    }
    fLexicalScore =
        (pSparseQuery && pSparseQuery->iTermCount > 0u)
            ? xllm__memory_score_sparse_chunk(pSparseQuery, pChunk)
            : xllm__memory_score_text(sQuery, pChunk->sText);
    if ( xllm__memory_sparse_phrase_contains_ci(pChunk->sText, sQuery) ) {
        fLexicalScore += 2.5;
    }
    fLexicalScore += xllm__memory_score_metadata_boost(pSparseQuery, sQuery, pRecord);
    return fLexicalScore;
}

static double xllm__memory_score_chunk_vector(
    const xllm_memory *pMemory,
    const xllm_memory_embedding *pQueryEmbedding,
    const xllm__memory_vector_candidate *pVectorCandidates,
    size_t iVectorCandidateCount,
    const xllm__memory_chunk_entry *pChunk
)
{
    size_t i;

    if ( pMemory->bEnableHybridSearch && pVectorCandidates && iVectorCandidateCount > 0u ) {
        for ( i = 0u; i < iVectorCandidateCount; ++i ) {
            if ( pVectorCandidates[i].iRowId == pChunk->iVectorRowId ) {
                return pVectorCandidates[i].fScore;
            }
        }
    } else if ( pMemory->bEnableHybridSearch &&
                pQueryEmbedding &&
                pQueryEmbedding->pfValues &&
                pQueryEmbedding->uValueCount > 0u &&
                pChunk->pfEmbedding &&
                pChunk->uEmbeddingDim == pQueryEmbedding->uValueCount ) {
        return xllm__memory_embedding_cosine_score(
            pQueryEmbedding->pfValues,
            pChunk->pfEmbedding,
            pQueryEmbedding->uValueCount
        );
    }

    return 0.0;
}

static uint32 xllm__memory_rank_chunk_lexical_locked(
    const xllm_memory *pMemory,
    const xllm__memory_sparse_query *pSparseQuery,
    const char *sQuery,
    double fChunkLexicalScore
)
{
    uint32 uRank = 1u;
    size_t i;

    if ( !pMemory || fChunkLexicalScore <= 0.0 ) {
        return 0u;
    }

    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        const xllm__memory_record_entry *pRecord = &pMemory->pRecords[i];
        size_t j;

        for ( j = 0u; j < pRecord->iChunkCount; ++j ) {
            double fOtherScore = xllm__memory_score_chunk_lexical(
                pSparseQuery,
                sQuery,
                pRecord,
                &pRecord->pChunks[j]
            );
            if ( fOtherScore > fChunkLexicalScore ) {
                ++uRank;
            }
        }
    }
    return uRank;
}

static uint32 xllm__memory_rank_chunk_vector_locked(
    const xllm_memory *pMemory,
    const xllm_memory_embedding *pQueryEmbedding,
    const xllm__memory_vector_candidate *pVectorCandidates,
    size_t iVectorCandidateCount,
    const xllm__memory_chunk_entry *pChunk,
    double fChunkVectorScore
)
{
    uint32 uRank = 1u;
    size_t i;

    if ( !pMemory || !pChunk || fChunkVectorScore <= 0.0 ) {
        return 0u;
    }
    if ( pVectorCandidates && iVectorCandidateCount > 0u ) {
        for ( i = 0u; i < iVectorCandidateCount; ++i ) {
            if ( pVectorCandidates[i].iRowId == pChunk->iVectorRowId ) {
                return (uint32)(i + 1u);
            }
        }
        return 0u;
    }

    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        const xllm__memory_record_entry *pRecord = &pMemory->pRecords[i];
        size_t j;

        for ( j = 0u; j < pRecord->iChunkCount; ++j ) {
            double fOtherScore = xllm__memory_score_chunk_vector(
                pMemory,
                pQueryEmbedding,
                NULL,
                0u,
                &pRecord->pChunks[j]
            );
            if ( fOtherScore > fChunkVectorScore ) {
                ++uRank;
            }
        }
    }
    return uRank;
}

static double xllm__memory_score_rrf(
    double fLexicalWeight,
    double fVectorWeight,
    uint32 uLexicalRank,
    uint32 uVectorRank
)
{
    const double fRankConstant = 60.0;
    double fScore = 0.0;

    if ( fLexicalWeight > 0.0 && uLexicalRank > 0u ) {
        fScore += fLexicalWeight / (fRankConstant + (double)uLexicalRank);
    }
    if ( fVectorWeight > 0.0 && uVectorRank > 0u ) {
        fScore += fVectorWeight / (fRankConstant + (double)uVectorRank);
    }
    return fScore * 100.0;
}

static double xllm__memory_score_chunk(
    const xllm_memory *pMemory,
    const xllm__memory_sparse_query *pSparseQuery,
    const xllm_memory_embedding *pQueryEmbedding,
    const xllm__memory_vector_candidate *pVectorCandidates,
    size_t iVectorCandidateCount,
    const char *sQuery,
    const xllm__memory_record_entry *pRecord,
    const xllm__memory_chunk_entry *pChunk,
    double *pfLexicalScore,
    double *pfVectorScore,
    double *pfRrfScore,
    uint32 *puLexicalRank,
    uint32 *puVectorRank
)
{
    double fLexicalWeight;
    double fVectorWeight;
    double fLexicalScore;
    double fVectorScore;
    double fRrfScore = 0.0;
    uint32 uLexicalRank = 0u;
    uint32 uVectorRank = 0u;

    if ( pfLexicalScore ) {
        *pfLexicalScore = 0.0;
    }
    if ( pfVectorScore ) {
        *pfVectorScore = 0.0;
    }
    if ( pfRrfScore ) {
        *pfRrfScore = 0.0;
    }
    if ( puLexicalRank ) {
        *puLexicalRank = 0u;
    }
    if ( puVectorRank ) {
        *puVectorRank = 0u;
    }
    if ( !pMemory || !pChunk ) {
        return 0.0;
    }

    fLexicalWeight = pMemory->fLexicalWeight;
    fVectorWeight = pMemory->fVectorWeight;
    fLexicalScore = xllm__memory_score_chunk_lexical(pSparseQuery, sQuery, pRecord, pChunk);
    fVectorScore = xllm__memory_score_chunk_vector(
        pMemory,
        pQueryEmbedding,
        pVectorCandidates,
        iVectorCandidateCount,
        pChunk
    );

    if ( pMemory->bEnableHybridSearch && fVectorWeight > 0.0 &&
         (fVectorScore > 0.0 || pVectorCandidates || (pQueryEmbedding && pQueryEmbedding->pfValues)) ) {
        uLexicalRank = xllm__memory_rank_chunk_lexical_locked(pMemory, pSparseQuery, sQuery, fLexicalScore);
        uVectorRank = xllm__memory_rank_chunk_vector_locked(
            pMemory,
            pQueryEmbedding,
            pVectorCandidates,
            iVectorCandidateCount,
            pChunk,
            fVectorScore
        );
        fRrfScore = xllm__memory_score_rrf(fLexicalWeight, fVectorWeight, uLexicalRank, uVectorRank);
        if ( pfLexicalScore ) {
            *pfLexicalScore = fLexicalScore;
        }
        if ( pfVectorScore ) {
            *pfVectorScore = fVectorScore;
        }
        if ( pfRrfScore ) {
            *pfRrfScore = fRrfScore;
        }
        if ( puLexicalRank ) {
            *puLexicalRank = uLexicalRank;
        }
        if ( puVectorRank ) {
            *puVectorRank = uVectorRank;
        }
        return fRrfScore + (fLexicalScore * 0.05);
    }

    if ( pfLexicalScore ) {
        *pfLexicalScore = fLexicalScore;
    }
    if ( pfVectorScore ) {
        *pfVectorScore = fVectorScore;
    }
    if ( fVectorWeight <= 0.0 ) {
        return fLexicalScore;
    }
    if ( fLexicalWeight <= 0.0 ) {
        return fVectorScore;
    }
    return (fLexicalScore * fLexicalWeight) + (fVectorScore * fVectorWeight);
}

static int xllm__memory_hit_clone_from_chunk(
    xllm_memory_hit *pHit,
    const xllm__memory_record_entry *pRecord,
    const xllm__memory_chunk_entry *pChunk,
    double fScore,
    double fLexicalScore,
    double fVectorScore,
    double fRrfScore,
    uint32 uLexicalRank,
    uint32 uVectorRank,
    uint32 uMaxCharsPerHit
)
{
    size_t iLen;

    if ( !pHit || !pRecord || !pChunk ) {
        return XRT_NET_ERROR;
    }

    memset(pHit, 0, sizeof(*pHit));
    pHit->eScope = pRecord->eScope;
    pHit->sRecordId = xllm__dup_cstr(pRecord->sRecordId);
    pHit->sChunkId = xllm__dup_cstr(pChunk->sChunkId);
    pHit->sTitle = xllm__dup_cstr(pRecord->sTitle);
    pHit->sSourceUri = xllm__dup_cstr(pRecord->sSourceUri);
    pHit->fScore = fScore;
    pHit->fLexicalScore = fLexicalScore;
    pHit->fVectorScore = fVectorScore;
    pHit->fRrfScore = fRrfScore;
    pHit->uChunkIndex = pChunk->uChunkIndex;
    pHit->uLexicalRank = uLexicalRank;
    pHit->uVectorRank = uVectorRank;
    pHit->sRetrievalProfileId = xllm__dup_cstr(pChunk->sRetrievalProfileId);
    pHit->sEmbedProfileId = xllm__dup_cstr(pChunk->sEmbedProfileId);
    pHit->sIndexProfileId = xllm__dup_cstr(pChunk->sIndexProfileId);
    pHit->tVendorExtra = pRecord->tVendorExtra;
    pHit->tMetadata = xllm__memory_clone_public_metadata(pRecord->tMetadata);
    xllm__xvalue_addref(pHit->tVendorExtra);
    if ( (pRecord->tMetadata && !pHit->tMetadata) ||
         (pChunk->sRetrievalProfileId && !pHit->sRetrievalProfileId) ||
         (pChunk->sEmbedProfileId && !pHit->sEmbedProfileId) ||
         (pChunk->sIndexProfileId && !pHit->sIndexProfileId) ) {
        xllm__memory_hit_reset(pHit);
        return XRT_NET_ERROR;
    }

    iLen = pChunk->sText ? strlen(pChunk->sText) : 0u;
    if ( uMaxCharsPerHit > 0u && iLen > (size_t)uMaxCharsPerHit ) {
        iLen = (size_t)uMaxCharsPerHit;
    }
    pHit->sText = (char *)xrtCalloc(iLen + 1u, sizeof(char));
    if ( !pHit->sText ) {
        xllm__memory_hit_reset(pHit);
        return XRT_NET_ERROR;
    }
    if ( iLen > 0u ) {
        memcpy((char *)pHit->sText, pChunk->sText, iLen);
    }
    ((char *)pHit->sText)[iLen] = '\0';
    return XRT_NET_OK;
}

static int xllm__memory_result_insert_sorted(
    xllm_memory_search_result *pResult,
    size_t iMaxHits,
    xllm_memory_hit *pCandidate
)
{
    size_t iInsertAt;
    size_t i;

    if ( !pResult || !pCandidate ) {
        return XRT_NET_ERROR;
    }

    iInsertAt = pResult->iHitCount;
    for ( i = 0u; i < pResult->iHitCount; ++i ) {
        if ( pCandidate->fScore > pResult->pHits[i].fScore ) {
            iInsertAt = i;
            break;
        }
    }

    if ( pResult->iHitCount < iMaxHits ) {
        xllm_memory_hit *pNewHits = (xllm_memory_hit *)xrtRealloc(
            pResult->pHits,
            (pResult->iHitCount + 1u) * sizeof(xllm_memory_hit)
        );
        if ( !pNewHits ) {
            return XRT_NET_ERROR;
        }
        pResult->pHits = pNewHits;
        for ( i = pResult->iHitCount; i > iInsertAt; --i ) {
            pResult->pHits[i] = pResult->pHits[i - 1u];
        }
        pResult->pHits[iInsertAt] = *pCandidate;
        ++pResult->iHitCount;
        memset(pCandidate, 0, sizeof(*pCandidate));
        return XRT_NET_OK;
    }

    if ( iInsertAt >= iMaxHits ) {
        return XRT_NET_OK;
    }

    xllm__memory_hit_reset(&pResult->pHits[iMaxHits - 1u]);
    for ( i = iMaxHits - 1u; i > iInsertAt; --i ) {
        pResult->pHits[i] = pResult->pHits[i - 1u];
    }
    pResult->pHits[iInsertAt] = *pCandidate;
    memset(pCandidate, 0, sizeof(*pCandidate));
    return XRT_NET_OK;
}

static bool xllm__memory_record_matches_filters(
    const xllm__memory_record_entry *pRecord,
    xllm_memory_scope eScope,
    const char *sConversationId,
    const char *sTurnId,
    const char *sRecordId,
    const char *sSourceUri,
    const char *sRecordIdContains,
    const char *sTitleContains,
    const char *sSourceUriContains,
    const char *sTextContains,
    const char *sMetadataKey,
    const char *sMetadataValue
)
{
    if ( !pRecord ) {
        return false;
    }
    if ( eScope != XLLM_MEMORY_SCOPE_ANY && pRecord->eScope != eScope ) {
        return false;
    }
    if ( sConversationId && sConversationId[0] ) {
        const char *sValue = NULL;

        if ( !pRecord->tMetadata || xvoType(pRecord->tMetadata) != XVO_DT_TABLE ) {
            return false;
        }
        sValue = (const char *)xvoTableGetText(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_CONVERSATION_ID, 0u);
        if ( !sValue || strcmp(sValue, sConversationId) != 0 ) {
            return false;
        }
    }
    if ( sTurnId && sTurnId[0] ) {
        const char *sValue = NULL;

        if ( !pRecord->tMetadata || xvoType(pRecord->tMetadata) != XVO_DT_TABLE ) {
            return false;
        }
        sValue = (const char *)xvoTableGetText(pRecord->tMetadata, (str)XLLM__MEMORY_METADATA_KEY_TURN_ID, 0u);
        if ( !sValue || strcmp(sValue, sTurnId) != 0 ) {
            return false;
        }
    }
    if ( sRecordId && sRecordId[0] ) {
        if ( !pRecord->sRecordId || strcmp(pRecord->sRecordId, sRecordId) != 0 ) {
            return false;
        }
    }
    if ( sSourceUri && sSourceUri[0] ) {
        if ( !pRecord->sSourceUri || strcmp(pRecord->sSourceUri, sSourceUri) != 0 ) {
            return false;
        }
    }
    if ( !xllm__memory_ascii_contains(pRecord->sRecordId, sRecordIdContains) ) {
        return false;
    }
    if ( !xllm__memory_ascii_contains(pRecord->sTitle, sTitleContains) ) {
        return false;
    }
    if ( !xllm__memory_ascii_contains(pRecord->sSourceUri, sSourceUriContains) ) {
        return false;
    }
    if ( !xllm__memory_ascii_contains(pRecord->sText, sTextContains) ) {
        return false;
    }
    if ( !xllm__memory_metadata_matches(pRecord->tMetadata, sMetadataKey, sMetadataValue) ) {
        return false;
    }
    return true;
}

static int xllm__memory_remove_record_at_locked(
    xllm_memory *pMemory,
    size_t iIndex,
    xllm_error *pError,
    const char *sErrorMessage
)
{
    size_t j;

    if ( !pMemory || iIndex >= pMemory->iRecordCount ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "invalid memory record removal index");
        return XRT_NET_ERROR;
    }

    if ( xllm__memory_sqlite_delete_record_locked(
            pMemory,
            pMemory->pRecords[iIndex].eScope,
            pMemory->pRecords[iIndex].sRecordId
         ) != SQLITE_OK ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INTERNAL,
            (sErrorMessage && sErrorMessage[0]) ? sErrorMessage : "failed to remove memory record from sqlite"
        );
        return XRT_NET_ERROR;
    }
    xllm__memory_record_free(&pMemory->pRecords[iIndex]);
    for ( j = iIndex + 1u; j < pMemory->iRecordCount; ++j ) {
        pMemory->pRecords[j - 1u] = pMemory->pRecords[j];
    }
    --pMemory->iRecordCount;
    return XRT_NET_OK;
}

static bool xllm__memory_chunk_matches_filters(
    const xllm__memory_record_entry *pRecord,
    const xllm__memory_chunk_entry *pChunk,
    const xllm_memory_list_options *pOptions
)
{
    if ( !pRecord || !pChunk || !pOptions ) {
        return false;
    }
        if ( !xllm__memory_record_matches_filters(
                pRecord,
                pOptions->eScope,
                pOptions->sConversationId,
                pOptions->sTurnId,
                pOptions->sRecordId,
                pOptions->sSourceUri,
                pOptions->sRecordIdContains,
                pOptions->sTitleContains,
                pOptions->sSourceUriContains,
            NULL,
            pOptions->sMetadataKey,
            pOptions->sMetadataValue
         ) ) {
        return false;
    }
    if ( pOptions->sChunkId && pOptions->sChunkId[0] ) {
        if ( !pChunk->sChunkId || strcmp(pChunk->sChunkId, pOptions->sChunkId) != 0 ) {
            return false;
        }
    }
    if ( !xllm__memory_ascii_contains(pChunk->sText, pOptions->sTextContains) ) {
        return false;
    }
    return true;
}

static int xllm__memory_record_info_clone(
    xllm_memory_record_info *pInfo,
    const xllm__memory_record_entry *pRecord
)
{
    if ( !pInfo || !pRecord ) {
        return XRT_NET_ERROR;
    }

    memset(pInfo, 0, sizeof(*pInfo));
    pInfo->eScope = pRecord->eScope;
    pInfo->sRecordId = xllm__dup_cstr(pRecord->sRecordId);
    pInfo->sTitle = xllm__dup_cstr(pRecord->sTitle);
    pInfo->sSourceUri = xllm__dup_cstr(pRecord->sSourceUri);
    pInfo->sMemoryProfileId = xllm__dup_cstr(pRecord->sMemoryProfileId);
    pInfo->sRetrievalProfileId = xllm__dup_cstr(pRecord->sRetrievalProfileId);
    pInfo->sEmbedProfileId = xllm__dup_cstr(pRecord->sEmbedProfileId);
    pInfo->sIndexProfileId = xllm__dup_cstr(pRecord->sIndexProfileId);
    pInfo->iTextLength = pRecord->sText ? strlen(pRecord->sText) : 0u;
    pInfo->uChunkCount = (uint32)pRecord->iChunkCount;
    pInfo->uProfileVersion = pRecord->uProfileVersion;
    pInfo->tVendorExtra = pRecord->tVendorExtra;
    pInfo->tMetadata = xllm__memory_clone_public_metadata(pRecord->tMetadata);
    xllm__xvalue_addref(pInfo->tVendorExtra);
    if ( (pRecord->sRecordId && !pInfo->sRecordId) ||
         (pRecord->sTitle && !pInfo->sTitle) ||
         (pRecord->sSourceUri && !pInfo->sSourceUri) ||
         (pRecord->sMemoryProfileId && !pInfo->sMemoryProfileId) ||
         (pRecord->sRetrievalProfileId && !pInfo->sRetrievalProfileId) ||
         (pRecord->sEmbedProfileId && !pInfo->sEmbedProfileId) ||
         (pRecord->sIndexProfileId && !pInfo->sIndexProfileId) ||
         (pRecord->tMetadata && !pInfo->tMetadata) ) {
        xllm__memory_record_info_reset(pInfo);
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static void xllm__memory_record_info_array_reset(
    xllm_memory_record_info *pInfos,
    size_t iInfoCount
)
{
    size_t i;

    if ( !pInfos ) {
        return;
    }

    for ( i = 0u; i < iInfoCount; ++i ) {
        xllm__memory_record_info_reset(&pInfos[i]);
    }
    xrtFree(pInfos);
}

static void xllm__memory_skipped_file_info_array_reset(
    xllm_memory_skipped_file_info *pInfos,
    size_t iInfoCount
)
{
    size_t i;

    if ( !pInfos ) {
        return;
    }
    for ( i = 0u; i < iInfoCount; ++i ) {
        xllm__memory_skipped_file_info_reset(&pInfos[i]);
    }
    xrtFree(pInfos);
}

static void xllm__memory_failed_file_info_array_reset(
    xllm_memory_failed_file_info *pInfos,
    size_t iInfoCount
)
{
    size_t i;

    if ( !pInfos ) {
        return;
    }
    for ( i = 0u; i < iInfoCount; ++i ) {
        xllm__memory_failed_file_info_reset(&pInfos[i]);
    }
    xrtFree(pInfos);
}

static void xllm__memory_change_info_array_reset(
    xllm_memory_change_info *pInfos,
    size_t iInfoCount
)
{
    size_t i;

    if ( !pInfos ) {
        return;
    }
    for ( i = 0u; i < iInfoCount; ++i ) {
        xllm__memory_change_info_reset(&pInfos[i]);
    }
    xrtFree(pInfos);
}

static int xllm__memory_append_record_info_clone(
    xllm_memory_record_info **ppInfos,
    size_t *piInfoCount,
    const xllm__memory_record_entry *pRecord
)
{
    xllm_memory_record_info tInfo;
    xllm_memory_record_info *pNewInfos;

    if ( !ppInfos || !piInfoCount || !pRecord ) {
        return XRT_NET_ERROR;
    }

    memset(&tInfo, 0, sizeof(tInfo));
    if ( xllm__memory_record_info_clone(&tInfo, pRecord) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    pNewInfos = (xllm_memory_record_info *)xrtRealloc(*ppInfos, (*piInfoCount + 1u) * sizeof(*pNewInfos));
    if ( !pNewInfos ) {
        xllm__memory_record_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewInfos[*piInfoCount] = tInfo;
    *ppInfos = pNewInfos;
    ++(*piInfoCount);
    return XRT_NET_OK;
}

static int xllm__memory_record_info_copy_public(
    xllm_memory_record_info *pDest,
    const xllm_memory_record_info *pSrc
)
{
    if ( !pDest || !pSrc ) {
        return XRT_NET_ERROR;
    }

    memset(pDest, 0, sizeof(*pDest));
    pDest->eScope = pSrc->eScope;
    pDest->iTextLength = pSrc->iTextLength;
    pDest->uChunkCount = pSrc->uChunkCount;
    pDest->uProfileVersion = pSrc->uProfileVersion;
    pDest->sRecordId = xllm__dup_cstr(pSrc->sRecordId);
    pDest->sTitle = xllm__dup_cstr(pSrc->sTitle);
    pDest->sSourceUri = xllm__dup_cstr(pSrc->sSourceUri);
    pDest->sMemoryProfileId = xllm__dup_cstr(pSrc->sMemoryProfileId);
    pDest->sRetrievalProfileId = xllm__dup_cstr(pSrc->sRetrievalProfileId);
    pDest->sEmbedProfileId = xllm__dup_cstr(pSrc->sEmbedProfileId);
    pDest->sIndexProfileId = xllm__dup_cstr(pSrc->sIndexProfileId);
    pDest->tVendorExtra = pSrc->tVendorExtra;
    pDest->tMetadata = xllm__memory_clone_public_metadata(pSrc->tMetadata);
    xllm__xvalue_addref(pDest->tVendorExtra);
    if ( (pSrc->sRecordId && !pDest->sRecordId) ||
         (pSrc->sTitle && !pDest->sTitle) ||
         (pSrc->sSourceUri && !pDest->sSourceUri) ||
         (pSrc->sMemoryProfileId && !pDest->sMemoryProfileId) ||
         (pSrc->sRetrievalProfileId && !pDest->sRetrievalProfileId) ||
         (pSrc->sEmbedProfileId && !pDest->sEmbedProfileId) ||
         (pSrc->sIndexProfileId && !pDest->sIndexProfileId) ||
         (pSrc->tMetadata && !pDest->tMetadata) ) {
        xllm__memory_record_info_reset(pDest);
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static int xllm__memory_skipped_file_info_copy(
    xllm_memory_skipped_file_info *pDest,
    const xllm_memory_skipped_file_info *pSrc
)
{
    if ( !pDest || !pSrc ) {
        return XRT_NET_ERROR;
    }

    memset(pDest, 0, sizeof(*pDest));
    pDest->eReason = pSrc->eReason;
    pDest->uFileBytes = pSrc->uFileBytes;
    pDest->sPath = xllm__dup_cstr(pSrc->sPath);
    pDest->sRelativePath = xllm__dup_cstr(pSrc->sRelativePath);
    pDest->sSourceUri = xllm__dup_cstr(pSrc->sSourceUri);
    pDest->tVendorExtra = pSrc->tVendorExtra;
    xllm__xvalue_addref(pDest->tVendorExtra);
    if ( (pSrc->sPath && !pDest->sPath) ||
         (pSrc->sRelativePath && !pDest->sRelativePath) ||
         (pSrc->sSourceUri && !pDest->sSourceUri) ) {
        xllm__memory_skipped_file_info_reset(pDest);
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static int xllm__memory_failed_file_info_copy(
    xllm_memory_failed_file_info *pDest,
    const xllm_memory_failed_file_info *pSrc
)
{
    if ( !pDest || !pSrc ) {
        return XRT_NET_ERROR;
    }

    memset(pDest, 0, sizeof(*pDest));
    pDest->eReason = pSrc->eReason;
    pDest->eErrorCode = pSrc->eErrorCode;
    pDest->iStatus = pSrc->iStatus;
    pDest->uFileBytes = pSrc->uFileBytes;
    pDest->sPath = xllm__dup_cstr(pSrc->sPath);
    pDest->sRelativePath = xllm__dup_cstr(pSrc->sRelativePath);
    pDest->sSourceUri = xllm__dup_cstr(pSrc->sSourceUri);
    pDest->sMessage = xllm__dup_cstr(pSrc->sMessage);
    pDest->tVendorExtra = pSrc->tVendorExtra;
    xllm__xvalue_addref(pDest->tVendorExtra);
    if ( (pSrc->sPath && !pDest->sPath) ||
         (pSrc->sRelativePath && !pDest->sRelativePath) ||
         (pSrc->sSourceUri && !pDest->sSourceUri) ||
         (pSrc->sMessage && !pDest->sMessage) ) {
        xllm__memory_failed_file_info_reset(pDest);
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static int xllm__memory_append_change_record(
    xllm_memory_change_info **ppChanges,
    size_t *piChangeCount,
    xllm_memory_change_kind eKind,
    const xllm_memory_record_info *pRecord
)
{
    xllm_memory_change_info tInfo;
    xllm_memory_change_info *pNewItems;

    if ( !ppChanges || !piChangeCount || !pRecord ) {
        return XRT_NET_ERROR;
    }

    memset(&tInfo, 0, sizeof(tInfo));
    tInfo.eKind = eKind;
    if ( xllm__memory_record_info_copy_public(&tInfo.tRecord, pRecord) != XRT_NET_OK ) {
        xllm__memory_change_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewItems = (xllm_memory_change_info *)xrtRealloc(*ppChanges, (*piChangeCount + 1u) * sizeof(*pNewItems));
    if ( !pNewItems ) {
        xllm__memory_change_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewItems[*piChangeCount] = tInfo;
    *ppChanges = pNewItems;
    ++(*piChangeCount);
    return XRT_NET_OK;
}

static int xllm__memory_append_change_skipped(
    xllm_memory_change_info **ppChanges,
    size_t *piChangeCount,
    const xllm_memory_skipped_file_info *pSkipped
)
{
    xllm_memory_change_info tInfo;
    xllm_memory_change_info *pNewItems;

    if ( !ppChanges || !piChangeCount || !pSkipped ) {
        return XRT_NET_ERROR;
    }

    memset(&tInfo, 0, sizeof(tInfo));
    tInfo.eKind = XLLM_MEMORY_CHANGE_SKIPPED;
    if ( xllm__memory_skipped_file_info_copy(&tInfo.tSkipped, pSkipped) != XRT_NET_OK ) {
        xllm__memory_change_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewItems = (xllm_memory_change_info *)xrtRealloc(*ppChanges, (*piChangeCount + 1u) * sizeof(*pNewItems));
    if ( !pNewItems ) {
        xllm__memory_change_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewItems[*piChangeCount] = tInfo;
    *ppChanges = pNewItems;
    ++(*piChangeCount);
    return XRT_NET_OK;
}

static int xllm__memory_append_change_failed(
    xllm_memory_change_info **ppChanges,
    size_t *piChangeCount,
    const xllm_memory_failed_file_info *pFailed
)
{
    xllm_memory_change_info tInfo;
    xllm_memory_change_info *pNewItems;

    if ( !ppChanges || !piChangeCount || !pFailed ) {
        return XRT_NET_ERROR;
    }

    memset(&tInfo, 0, sizeof(tInfo));
    tInfo.eKind = XLLM_MEMORY_CHANGE_FAILED;
    if ( xllm__memory_failed_file_info_copy(&tInfo.tFailed, pFailed) != XRT_NET_OK ) {
        xllm__memory_change_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewItems = (xllm_memory_change_info *)xrtRealloc(*ppChanges, (*piChangeCount + 1u) * sizeof(*pNewItems));
    if ( !pNewItems ) {
        xllm__memory_change_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewItems[*piChangeCount] = tInfo;
    *ppChanges = pNewItems;
    ++(*piChangeCount);
    return XRT_NET_OK;
}

static int xllm__memory_append_change_copy(
    xllm_memory_change_info **ppChanges,
    size_t *piChangeCount,
    const xllm_memory_change_info *pChange
)
{
    if ( !ppChanges || !piChangeCount || !pChange ) {
        return XRT_NET_ERROR;
    }

    switch ( pChange->eKind ) {
        case XLLM_MEMORY_CHANGE_CREATED:
        case XLLM_MEMORY_CHANGE_UPDATED:
        case XLLM_MEMORY_CHANGE_REMOVED:
            return xllm__memory_append_change_record(ppChanges, piChangeCount, pChange->eKind, &pChange->tRecord);
        case XLLM_MEMORY_CHANGE_SKIPPED:
            return xllm__memory_append_change_skipped(ppChanges, piChangeCount, &pChange->tSkipped);
        case XLLM_MEMORY_CHANGE_FAILED:
            return xllm__memory_append_change_failed(ppChanges, piChangeCount, &pChange->tFailed);
        default:
            return XRT_NET_ERROR;
    }
}

static int xllm__memory_append_change_set_copy(
    xllm_memory_change_set *pDest,
    const xllm_memory_change_set *pSrc
)
{
    size_t i;

    if ( !pDest || !pSrc ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < pSrc->iChangeCount; ++i ) {
        if ( xllm__memory_append_change_copy(&pDest->pChanges, &pDest->iChangeCount, &pSrc->pChanges[i]) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
    }
    return XRT_NET_OK;
}

static int xllm__memory_append_sync_file_failure_change(
    xllm_memory_change_set *pResult,
    const xllm_memory_sync_file_options *pOptions,
    int iStatus,
    const xllm_error *pError
)
{
    xllm_memory_failed_file_info tInfo;
    const char *sSourceUriPrefix = NULL;

    if ( !pResult ) {
        return XRT_NET_ERROR;
    }

    memset(&tInfo, 0, sizeof(tInfo));
    tInfo.eReason = XLLM_MEMORY_FAIL_SYNC_FILE;
    tInfo.eErrorCode = pError ? pError->eCode : XLLM_ERROR_INTERNAL;
    tInfo.iStatus = iStatus;

    if ( pOptions ) {
        if ( pOptions->bUseWorkspaceDefaults &&
             (!pOptions->sSourceUriPrefix || !pOptions->sSourceUriPrefix[0]) ) {
            sSourceUriPrefix = XLLM__MEMORY_WORKSPACE_DEFAULT_SOURCE_URI_PREFIX;
        } else {
            sSourceUriPrefix = pOptions->sSourceUriPrefix;
        }

        tInfo.sPath = xllm__dup_cstr(pOptions->sPath);
        if ( pOptions->sPath && pOptions->sPath[0] ) {
            if ( pOptions->sRootPath && pOptions->sRootPath[0] ) {
                tInfo.sRelativePath = xllm__memory_dup_relative_path(pOptions->sRootPath, pOptions->sPath);
            }
            if ( !tInfo.sRelativePath ) {
                tInfo.sRelativePath = xllm__dup_cstr(pOptions->sPath);
            }
        }
        if ( pOptions->sSourceUri && pOptions->sSourceUri[0] ) {
            tInfo.sSourceUri = xllm__dup_cstr(pOptions->sSourceUri);
        } else if ( pOptions->sPath && pOptions->sPath[0] && sSourceUriPrefix && sSourceUriPrefix[0] ) {
            tInfo.sSourceUri = xllm__memory_make_prefixed_relative_source_uri(
                sSourceUriPrefix,
                pOptions->sRootPath,
                pOptions->sPath
            );
        } else if ( pOptions->sPath && pOptions->sPath[0] ) {
            tInfo.sSourceUri = xllm__memory_make_file_source_uri(pOptions->sPath);
        }
    }
    tInfo.sMessage = xllm__dup_cstr((pError && pError->sMessage) ? pError->sMessage : "memory sync file batch item failed");
    if ( (pOptions && pOptions->sPath && pOptions->sPath[0] && !tInfo.sPath) ||
         (pOptions && pOptions->sPath && pOptions->sPath[0] && !tInfo.sRelativePath) ||
         ((pOptions && pOptions->sSourceUri && pOptions->sSourceUri[0]) && !tInfo.sSourceUri) ||
         !tInfo.sMessage ) {
        xllm__memory_failed_file_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    if ( xllm__memory_append_change_failed(&pResult->pChanges, &pResult->iChangeCount, &tInfo) != XRT_NET_OK ) {
        xllm__memory_failed_file_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    xllm__memory_failed_file_info_reset(&tInfo);
    return XRT_NET_OK;
}

static int xllm__memory_sync_file_batch_handle_failure(
    xllm_memory_change_set *pAccumulated,
    const xllm_memory_sync_file_options *pOptions,
    bool bContinueOnError,
    int iStatus,
    const xllm_error *pItemError,
    xllm_error *pError
)
{
    if ( !bContinueOnError ) {
        if ( pItemError && (pItemError->eCode != XLLM_ERROR_NONE || (pItemError->sMessage && pItemError->sMessage[0])) ) {
            xllm__error_set(pError,
                            pItemError->eCode != XLLM_ERROR_NONE ? pItemError->eCode : XLLM_ERROR_INTERNAL,
                            pItemError->sMessage ? pItemError->sMessage : "memory sync item failed");
        } else {
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "memory sync item failed");
        }
        return iStatus;
    }

    if ( xllm__memory_append_sync_file_failure_change(pAccumulated, pOptions, iStatus, pItemError) != XRT_NET_OK ) {
        xllm_memory_change_set_reset(pAccumulated);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to append memory sync item failure entry");
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static int xllm__memory_sync_file_batch_run_one(
    xllm_memory *pMemory,
    const xllm_memory_sync_file_options *pOptions,
    bool bContinueOnError,
    xllm_memory_change_set *pAccumulated,
    xllm_error *pError
)
{
    xllm_memory_change_set tItemChanges;
    xllm_error tItemError;
    int iStatus;

    xllm_memory_change_set_init(&tItemChanges);
    xllm_error_init(&tItemError);

    iStatus = xllm_memory_sync_file(pMemory, pOptions, &tItemChanges, &tItemError);
    if ( iStatus != XRT_NET_OK ) {
        iStatus = xllm__memory_sync_file_batch_handle_failure(
            pAccumulated,
            pOptions,
            bContinueOnError,
            iStatus,
            &tItemError,
            pError
        );
        xllm_memory_change_set_reset(&tItemChanges);
        xllm_error_free(&tItemError);
        return iStatus;
    }

    if ( xllm__memory_append_change_set_copy(pAccumulated, &tItemChanges) != XRT_NET_OK ) {
        xllm_memory_change_set_reset(&tItemChanges);
        xllm_error_free(&tItemError);
        xllm_memory_change_set_reset(pAccumulated);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to append memory sync item change set");
        return XRT_NET_ERROR;
    }

    xllm_memory_change_set_reset(&tItemChanges);
    xllm_error_free(&tItemError);
    return XRT_NET_OK;
}

static int xllm__memory_append_skipped_file_info(
    xllm_memory_skipped_file_info **ppInfos,
    size_t *piInfoCount,
    const char *sRootPath,
    const char *sPath,
    const char *sRelativePathHint,
    const char *sSourceUriPrefix,
    xllm_memory_skip_reason eReason,
    uint64 uFileBytes
)
{
    xllm_memory_skipped_file_info tInfo;
    xllm_memory_skipped_file_info *pNewInfos;

    if ( !ppInfos || !piInfoCount || !sPath || !sPath[0] ) {
        return XRT_NET_ERROR;
    }

    memset(&tInfo, 0, sizeof(tInfo));
    tInfo.sPath = xllm__dup_cstr(sPath);
    if ( !tInfo.sPath ) {
        return XRT_NET_ERROR;
    }
    if ( sRelativePathHint && sRelativePathHint[0] ) {
        tInfo.sRelativePath = xllm__dup_cstr(sRelativePathHint);
    } else {
        tInfo.sRelativePath = xllm__memory_dup_relative_path(sRootPath, sPath);
    }
    if ( !tInfo.sRelativePath ) {
        xllm__memory_skipped_file_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }
    if ( sSourceUriPrefix && sSourceUriPrefix[0] ) {
        tInfo.sSourceUri = xllm__memory_make_prefixed_relative_source_uri(sSourceUriPrefix, sRootPath, sPath);
        if ( !tInfo.sSourceUri ) {
            xllm__memory_skipped_file_info_reset(&tInfo);
            return XRT_NET_ERROR;
        }
    }
    tInfo.eReason = eReason;
    tInfo.uFileBytes = uFileBytes;

    pNewInfos = (xllm_memory_skipped_file_info *)xrtRealloc(*ppInfos, (*piInfoCount + 1u) * sizeof(*pNewInfos));
    if ( !pNewInfos ) {
        xllm__memory_skipped_file_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewInfos[*piInfoCount] = tInfo;
    *ppInfos = pNewInfos;
    ++(*piInfoCount);
    return XRT_NET_OK;
}

static int xllm__memory_append_failed_file_info(
    xllm_memory_failed_file_info **ppInfos,
    size_t *piInfoCount,
    const char *sRootPath,
    const char *sPath,
    const char *sRelativePathHint,
    const char *sSourceUriPrefix,
    xllm_memory_fail_reason eReason,
    uint64 uFileBytes,
    const xllm_error *pError
)
{
    xllm_memory_failed_file_info tInfo;
    xllm_memory_failed_file_info *pNewInfos;

    if ( !ppInfos || !piInfoCount || !sPath || !sPath[0] ) {
        return XRT_NET_ERROR;
    }

    memset(&tInfo, 0, sizeof(tInfo));
    tInfo.sPath = xllm__dup_cstr(sPath);
    if ( !tInfo.sPath ) {
        return XRT_NET_ERROR;
    }
    if ( sRelativePathHint && sRelativePathHint[0] ) {
        tInfo.sRelativePath = xllm__dup_cstr(sRelativePathHint);
    } else {
        tInfo.sRelativePath = xllm__memory_dup_relative_path(sRootPath, sPath);
    }
    if ( !tInfo.sRelativePath ) {
        xllm__memory_failed_file_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }
    if ( sSourceUriPrefix && sSourceUriPrefix[0] ) {
        tInfo.sSourceUri = xllm__memory_make_prefixed_relative_source_uri(sSourceUriPrefix, sRootPath, sPath);
        if ( !tInfo.sSourceUri ) {
            xllm__memory_failed_file_info_reset(&tInfo);
            return XRT_NET_ERROR;
        }
    }
    tInfo.eReason = eReason;
    tInfo.uFileBytes = uFileBytes;
    if ( pError ) {
        tInfo.eErrorCode = pError->eCode;
        tInfo.iStatus = pError->iStatus;
        if ( pError->sMessage && pError->sMessage[0] ) {
            tInfo.sMessage = xllm__dup_cstr(pError->sMessage);
            if ( !tInfo.sMessage ) {
                xllm__memory_failed_file_info_reset(&tInfo);
                return XRT_NET_ERROR;
            }
        }
    }

    pNewInfos = (xllm_memory_failed_file_info *)xrtRealloc(*ppInfos, (*piInfoCount + 1u) * sizeof(*pNewInfos));
    if ( !pNewInfos ) {
        xllm__memory_failed_file_info_reset(&tInfo);
        return XRT_NET_ERROR;
    }

    pNewInfos[*piInfoCount] = tInfo;
    *ppInfos = pNewInfos;
    ++(*piInfoCount);
    return XRT_NET_OK;
}

static int xllm__memory_chunk_info_clone(
    xllm_memory_chunk_info *pInfo,
    const xllm__memory_record_entry *pRecord,
    const xllm__memory_chunk_entry *pChunk,
    uint32 uMaxCharsPerText
)
{
    size_t iLength;

    if ( !pInfo || !pRecord || !pChunk ) {
        return XRT_NET_ERROR;
    }

    memset(pInfo, 0, sizeof(*pInfo));
    pInfo->eScope = pRecord->eScope;
    pInfo->sRecordId = xllm__dup_cstr(pRecord->sRecordId);
    pInfo->sChunkId = xllm__dup_cstr(pChunk->sChunkId);
    pInfo->sTitle = xllm__dup_cstr(pRecord->sTitle);
    pInfo->sSourceUri = xllm__dup_cstr(pRecord->sSourceUri);
    pInfo->sMemoryProfileId = xllm__dup_cstr(pChunk->sMemoryProfileId);
    pInfo->sChunkProfileId = xllm__dup_cstr(pChunk->sChunkProfileId);
    pInfo->sRetrievalProfileId = xllm__dup_cstr(pChunk->sRetrievalProfileId);
    pInfo->sEmbedProfileId = xllm__dup_cstr(pChunk->sEmbedProfileId);
    pInfo->sIndexProfileId = xllm__dup_cstr(pChunk->sIndexProfileId);
    pInfo->sPreviousChunkId = xllm__dup_cstr(pChunk->sPreviousChunkId);
    pInfo->sNextChunkId = xllm__dup_cstr(pChunk->sNextChunkId);
    pInfo->iStartByte = pChunk->iStartByte;
    pInfo->iEndByte = pChunk->iEndByte;
    pInfo->uContentHash = pChunk->uContentHash;
    pInfo->uChunkIndex = pChunk->uChunkIndex;
    pInfo->uEmbeddingDim = pChunk->uEmbeddingDim;
    pInfo->uProfileVersion = pChunk->uProfileVersion;
    pInfo->tVendorExtra = pRecord->tVendorExtra;
    pInfo->tMetadata = xllm__memory_clone_public_metadata(pRecord->tMetadata);
    xllm__xvalue_addref(pInfo->tVendorExtra);

    iLength = pChunk->sText ? strlen(pChunk->sText) : 0u;
    pInfo->iTextLength = iLength;
    if ( uMaxCharsPerText > 0u && iLength > (size_t)uMaxCharsPerText ) {
        iLength = (size_t)uMaxCharsPerText;
    }
    pInfo->sText = (char *)xrtCalloc(iLength + 1u, sizeof(char));
    if ( !pInfo->sText ) {
        xllm__memory_chunk_info_reset(pInfo);
        return XRT_NET_ERROR;
    }
    if ( iLength > 0u && pChunk->sText ) {
        memcpy((char *)pInfo->sText, pChunk->sText, iLength);
    }
    if ( (pRecord->sRecordId && !pInfo->sRecordId) ||
         (pChunk->sChunkId && !pInfo->sChunkId) ||
         (pRecord->sTitle && !pInfo->sTitle) ||
         (pRecord->sSourceUri && !pInfo->sSourceUri) ||
         (pChunk->sMemoryProfileId && !pInfo->sMemoryProfileId) ||
         (pChunk->sChunkProfileId && !pInfo->sChunkProfileId) ||
         (pChunk->sRetrievalProfileId && !pInfo->sRetrievalProfileId) ||
         (pChunk->sEmbedProfileId && !pInfo->sEmbedProfileId) ||
         (pChunk->sIndexProfileId && !pInfo->sIndexProfileId) ||
         (pChunk->sPreviousChunkId && !pInfo->sPreviousChunkId) ||
         (pChunk->sNextChunkId && !pInfo->sNextChunkId) ||
         (pRecord->tMetadata && !pInfo->tMetadata) ) {
        xllm__memory_chunk_info_reset(pInfo);
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

#include "xllm_memory_sqlite.c"
#include "../xllm_chunk/xllm_chunk.c"
#include "../xllm_embed/xllm_embed.c"
#if XLLM__MEMORY_HAS_SCHEME_ONNX_E5
#include "../xllm_embed/xllm_embed_e5_onnx.c"
#include "../xllm_embed/xllm_embed_builtin.c"
#else
static void xllm__memory_builtin_embedder_options_init(
    xllm_memory_builtin_embedder_options *pOptions
)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eKind = XLLM_MEMORY_BUILTIN_EMBEDDER_NONE;
    pOptions->bAutoDiscoverAssets = true;
    pOptions->uHashDimensions = 16u;
}

static void xllm__memory_builtin_embedder_probe_reset(
    xllm_memory_builtin_embedder_probe *pProbe
)
{
    if ( !pProbe ) {
        return;
    }

    xllm__free_cstr(&pProbe->sResolvedRuntimeDllPath);
    xllm__free_cstr(&pProbe->sResolvedModelPath);
    xllm__free_cstr(&pProbe->sResolvedTokenizerPath);
    xllm__free_cstr(&pProbe->sMessage);
    xllm__xvalue_release(&pProbe->tVendorExtra);
    memset(pProbe, 0, sizeof(*pProbe));
}

static int xllm__memory_probe_builtin_embedder(
    const xllm_memory_builtin_embedder_options *pOptions,
    xllm_memory_builtin_embedder_probe *pProbe,
    xllm_error *pError
)
{
    xllm_memory_builtin_embedder_options tDefaultOptions;
    const xllm_memory_builtin_embedder_options *pUseOptions = pOptions;

    if ( !pProbe ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "builtin embedder probe output is required");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm__memory_builtin_embedder_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    xllm__memory_builtin_embedder_probe_reset(pProbe);
    pProbe->eKind = pUseOptions->eKind;
    pProbe->tVendorExtra = pUseOptions->tVendorExtra;
    xllm__xvalue_addref(pProbe->tVendorExtra);
    pProbe->sMessage = xllm__dup_cstr("builtin embedders are unavailable in this build");
    xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "builtin embedders are unavailable in this build");
    return XRT_NET_ERROR;
}

static int xllm__memory_make_builtin_embedder(
    const xllm_memory_builtin_embedder_options *pOptions,
    xllm_memory_embedder *pEmbedder,
    xllm_error *pError
)
{
    (void)pOptions;

    if ( pEmbedder ) {
        xllm_memory_embedder_reset(pEmbedder);
    }
    xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "builtin embedders are unavailable in this build");
    return XRT_NET_ERROR;
}
#endif

XLLM_API void xllm_memory_embedder_init(xllm_memory_embedder *pEmbedder)
{
    if ( !pEmbedder ) {
        return;
    }
    memset(pEmbedder, 0, sizeof(*pEmbedder));
}

XLLM_API void xllm_memory_embedder_reset(xllm_memory_embedder *pEmbedder)
{
    xllm__memory_embedder_release(pEmbedder, true);
}

XLLM_API void xllm_memory_builtin_embedder_options_init(
    xllm_memory_builtin_embedder_options *pOptions
)
{
    xllm__memory_builtin_embedder_options_init(pOptions);
}

XLLM_API void xllm_memory_builtin_embedder_probe_reset(
    xllm_memory_builtin_embedder_probe *pProbe
)
{
    xllm__memory_builtin_embedder_probe_reset(pProbe);
}

XLLM_API int xllm_memory_probe_builtin_embedder(
    const xllm_memory_builtin_embedder_options *pOptions,
    xllm_memory_builtin_embedder_probe *pProbe,
    xllm_error *pError
)
{
    return xllm__memory_probe_builtin_embedder(pOptions, pProbe, pError);
}

XLLM_API int xllm_memory_make_builtin_embedder(
    const xllm_memory_builtin_embedder_options *pOptions,
    xllm_memory_embedder *pEmbedder,
    xllm_error *pError
)
{
    return xllm__memory_make_builtin_embedder(pOptions, pEmbedder, pError);
}

XLLM_API void xllm_memory_options_init(xllm_memory_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScheme = XLLM_MEMORY_SCHEME_AUTO;
    pOptions->bEnableHybridSearch = true;
    pOptions->tLexicalWeight.bSet = true;
    pOptions->tLexicalWeight.fValue = 1.0;
    pOptions->tVectorWeight.bSet = true;
    pOptions->tVectorWeight.fValue = 1.0;
    pOptions->uDefaultChunkChars = 800u;
    pOptions->uDefaultChunkOverlapChars = 120u;
    pOptions->uDefaultMaxHits = 5u;
}

XLLM_API void xllm_memory_diagnostics_init(xllm_memory_diagnostics *pDiagnostics)
{
    if ( !pDiagnostics ) {
        return;
    }

    memset(pDiagnostics, 0, sizeof(*pDiagnostics));
    pDiagnostics->eScheme = XLLM_MEMORY_SCHEME_AUTO;
    pDiagnostics->eBuiltinEmbedderKind = XLLM_MEMORY_BUILTIN_EMBEDDER_NONE;
}

XLLM_API void xllm_memory_ingest_options_init(xllm_memory_ingest_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
    pOptions->bReplaceExisting = true;
}

XLLM_API void xllm_memory_ingest_turn_response_options_init(xllm_memory_ingest_turn_response_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_MEMORY;
    pOptions->eExtractionPolicy = XLLM_MEMORY_EXTRACTION_POLICY_TURN_RESPONSE;
    pOptions->bReplaceExisting = true;
    pOptions->bUseStableIdentity = false;
    pOptions->iPriority = 0;
    pOptions->iExpiresAtUnix = 0;
    pOptions->iUpdatedAtUnix = 0;
    pOptions->bIncludeSystemPrompt = false;
    pOptions->bIncludeContextBlocks = false;
    pOptions->bIncludeThinking = false;
}

XLLM_API void xllm_memory_remove_expired_options_init(xllm_memory_remove_expired_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_MEMORY;
    pOptions->sSourceUriPrefix = XLLM__MEMORY_CONVERSATION_SOURCE_URI_PREFIX;
    pOptions->sMetadataKey = XLLM__MEMORY_METADATA_KEY_EXPIRES_AT_UNIX;
}

XLLM_API void xllm_memory_remove_by_metadata_options_init(xllm_memory_remove_by_metadata_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_ANY;
}

XLLM_API void xllm_memory_trim_conversation_options_init(xllm_memory_trim_conversation_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_MEMORY;
    pOptions->uKeepLatestRecords = 32u;
}

XLLM_API void xllm_memory_ingest_file_options_init(xllm_memory_ingest_file_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
    pOptions->bReplaceExisting = true;
}

XLLM_API void xllm_memory_ingest_directory_options_init(xllm_memory_ingest_directory_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
    pOptions->bRecursive = true;
    pOptions->bReplaceExisting = true;
    pOptions->bSkipHidden = true;
    pOptions->bSkipUnchanged = false;
}

XLLM_API void xllm_memory_ingest_workspace_options_init(xllm_memory_ingest_workspace_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
    pOptions->bRecursive = true;
    pOptions->bReplaceExisting = true;
    pOptions->bSkipHidden = true;
    pOptions->bSkipUnchanged = true;
    pOptions->bLoadGitIgnore = true;
    pOptions->sSourceUriPrefix = XLLM__MEMORY_WORKSPACE_DEFAULT_SOURCE_URI_PREFIX;
    pOptions->uMaxFileBytes = XLLM__MEMORY_WORKSPACE_DEFAULT_MAX_FILE_BYTES;
}

XLLM_API void xllm_memory_sync_file_options_init(xllm_memory_sync_file_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_KNOWLEDGE;
    pOptions->bReplaceExisting = true;
    pOptions->bSkipHidden = true;
    pOptions->bSkipUnchanged = true;
}

XLLM_API void xllm_memory_sync_files_options_init(xllm_memory_sync_files_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->bContinueOnError = true;
}

XLLM_API void xllm_memory_sync_file_event_init(xllm_memory_file_event *pEvent)
{
    if ( !pEvent ) {
        return;
    }

    memset(pEvent, 0, sizeof(*pEvent));
    pEvent->eKind = XLLM_MEMORY_FILE_EVENT_UPDATED;
}

XLLM_API void xllm_memory_sync_file_events_options_init(xllm_memory_sync_file_events_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    xllm_memory_sync_file_options_init(&pOptions->tBaseOptions);
    pOptions->bContinueOnError = true;
}

XLLM_API void xllm_memory_file_event_queue_drain_options_init(xllm_memory_file_event_queue_drain_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    xllm_memory_sync_file_options_init(&pOptions->tBaseOptions);
    pOptions->bContinueOnError = true;
}

XLLM_API void xllm_memory_watcher_bridge_options_init(xllm_memory_watcher_bridge_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    xllm_memory_sync_file_options_init(&pOptions->tBaseOptions);
    pOptions->bContinueOnError = true;
}

XLLM_API void xllm_memory_watcher_pump_options_init(xllm_memory_watcher_pump_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    xllm_memory_watcher_bridge_options_init(&pOptions->tBridgeOptions);
}

XLLM_API void xllm_memory_watcher_worker_options_init(xllm_memory_watcher_worker_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    xllm_memory_watcher_pump_options_init(&pOptions->tPumpOptions);
}

XLLM_API void xllm_memory_watcher_worker_run_options_init(xllm_memory_watcher_worker_run_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
}

XLLM_API void xllm_memory_watcher_worker_run_result_init(xllm_memory_watcher_worker_run_result *pResult)
{
    if ( !pResult ) {
        return;
    }

    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_watcher_worker_loop_options_init(xllm_memory_watcher_worker_loop_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    xllm_memory_watcher_worker_run_options_init(&pOptions->tRunOptions);
}

XLLM_API void xllm_memory_watcher_worker_loop_result_init(xllm_memory_watcher_worker_loop_result *pResult)
{
    if ( !pResult ) {
        return;
    }

    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_watcher_worker_state_init(xllm_memory_watcher_worker_state *pState)
{
    if ( !pState ) {
        return;
    }

    memset(pState, 0, sizeof(*pState));
}

XLLM_API void xllm_memory_ingest_directory_result_init(xllm_memory_ingest_directory_result *pResult)
{
    if ( !pResult ) {
        return;
    }

    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_sync_workspace_result_init(xllm_memory_sync_workspace_result *pResult)
{
    if ( !pResult ) {
        return;
    }

    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_change_set_init(xllm_memory_change_set *pResult)
{
    if ( !pResult ) {
        return;
    }

    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_ingest_directory_result_reset(xllm_memory_ingest_directory_result *pResult)
{
    if ( !pResult ) {
        return;
    }

    xllm__memory_record_info_array_reset(pResult->pCreatedRecords, pResult->iCreatedDetailCount);
    xllm__memory_record_info_array_reset(pResult->pUpdatedRecords, pResult->iUpdatedDetailCount);
    xllm__memory_skipped_file_info_array_reset(pResult->pSkippedFiles, pResult->iSkippedDetailCount);
    xllm__memory_failed_file_info_array_reset(pResult->pFailedFiles, pResult->iFailedDetailCount);
    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_sync_workspace_result_reset(xllm_memory_sync_workspace_result *pResult)
{
    if ( !pResult ) {
        return;
    }

    xllm_memory_ingest_directory_result_reset(&pResult->tIngest);
    xllm__memory_record_info_array_reset(pResult->pRemovedRecords, pResult->iRemovedDetailCount);
    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_change_set_reset(xllm_memory_change_set *pResult)
{
    if ( !pResult ) {
        return;
    }

    xllm__memory_change_info_array_reset(pResult->pChanges, pResult->iChangeCount);
    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_search_options_init(xllm_memory_search_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_ANY;
    pOptions->uMaxHits = 5u;
    pOptions->uMaxCharsPerHit = 800u;
}

XLLM_API void xllm_memory_list_options_init(xllm_memory_list_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eScope = XLLM_MEMORY_SCOPE_ANY;
    pOptions->uMaxItems = 32u;
    pOptions->uMaxCharsPerText = 800u;
}

XLLM_API void xllm_memory_context_options_init(xllm_memory_context_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->iPriority = 10;
    pOptions->uMaxHits = 4u;
    pOptions->uMaxCharsPerHit = 600u;
    pOptions->uMaxTotalChars = 0u;
    pOptions->bDistinctByRecord = false;
}

XLLM_API void xllm_memory_turn_search_apply_options_init(xllm_memory_turn_search_apply_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    memset(pOptions, 0, sizeof(*pOptions));
    xllm_memory_search_options_init(&pOptions->tSearchOptions);
    xllm_memory_context_options_init(&pOptions->tContextOptions);
    pOptions->eQueryMode = XLLM_MEMORY_TURN_QUERY_LAST_USER_TEXT;
    pOptions->bIncludeSystemPrompt = false;
    pOptions->bIncludeContextBlocks = false;
    pOptions->uMaxQueryChars = 0u;
}

XLLM_API int xllm_memory_create(
    xllm_runtime *pRuntime,
    const xllm_memory_options *pOptions,
    xllm_memory **ppMemory
)
{
    xllm_memory_options tDefaultOptions;
    const xllm_memory_options *pUseOptions = pOptions;
    xllm_memory *pMemory;
    xllm__memory_scheme_selection tScheme;
    xllm_memory_embedder tResolvedEmbedder;
    bool bHasResolvedEmbedder = false;
    bool bResolvedEmbedderOwned = false;

    if ( !pRuntime || !ppMemory ) {
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    memset(&tScheme, 0, sizeof(tScheme));
    xllm_memory_embedder_init(&tResolvedEmbedder);
    if ( xllm__memory_resolve_scheme(pUseOptions, &tScheme, NULL) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( tScheme.bAutoCreateBuiltinEmbedder ) {
#if XLLM__MEMORY_HAS_SCHEME_ONNX_E5
        xllm_memory_builtin_embedder_options tBuiltinOptions;

        xllm_memory_builtin_embedder_options_init(&tBuiltinOptions);
        tBuiltinOptions.eKind = XLLM_MEMORY_BUILTIN_EMBEDDER_MULTILINGUAL_E5_SMALL_ONNX;
        if ( xllm__memory_make_builtin_embedder(&tBuiltinOptions, &tResolvedEmbedder, NULL) != XRT_NET_OK ) {
            xllm_memory_embedder_reset(&tResolvedEmbedder);
            return XRT_NET_ERROR;
        }
        bHasResolvedEmbedder = true;
        bResolvedEmbedderOwned = true;
#else
        return XRT_NET_ERROR;
#endif
    } else if ( xllm__memory_embedder_is_configured(&pUseOptions->tEmbedder) ) {
        tResolvedEmbedder = pUseOptions->tEmbedder;
        bHasResolvedEmbedder = true;
    }

    pMemory = (xllm_memory *)xrtCalloc(1u, sizeof(*pMemory));
    if ( !pMemory ) {
        if ( bResolvedEmbedderOwned ) {
            xllm_memory_embedder_reset(&tResolvedEmbedder);
        }
        return XRT_NET_ERROR;
    }

    pMemory->pRuntime = pRuntime;
    pMemory->eScheme = tScheme.eScheme;
    pMemory->uDefaultChunkChars = pUseOptions->uDefaultChunkChars > 0u ? pUseOptions->uDefaultChunkChars : 800u;
    pMemory->uDefaultChunkOverlapChars = pUseOptions->uDefaultChunkOverlapChars;
    pMemory->uDefaultMaxHits = pUseOptions->uDefaultMaxHits > 0u ? pUseOptions->uDefaultMaxHits : 5u;
    pMemory->sNamespace = xllm__dup_cstr(pUseOptions->sNamespace);
    pMemory->sMemoryProfileId = xllm__dup_cstr(tScheme.sResolvedProfileId);
    pMemory->sSqlitePath = xllm__dup_cstr(pUseOptions->sSqlitePath);
    pMemory->sSqliteVectorExtensionPath = xllm__dup_cstr(pUseOptions->sSqliteVectorExtensionPath);
    pMemory->sVectorTableName = xllm__memory_make_vector_table_name(pUseOptions->sNamespace);
    pMemory->bLoadSqliteVectorExtension = pUseOptions->bLoadSqliteVectorExtension;
    pMemory->bEnableHybridSearch = pUseOptions->bEnableHybridSearch;
    pMemory->fLexicalWeight = pUseOptions->tLexicalWeight.bSet ? pUseOptions->tLexicalWeight.fValue : 1.0;
    pMemory->fVectorWeight = pUseOptions->tVectorWeight.bSet ? pUseOptions->tVectorWeight.fValue : 1.0;
    if ( pMemory->eScheme == XLLM_MEMORY_SCHEME_BUILTIN_SPARSE ) {
        pMemory->bLoadSqliteVectorExtension = false;
        pMemory->bEnableHybridSearch = false;
        pMemory->fVectorWeight = 0.0;
    }
    if ( bHasResolvedEmbedder ) {
        pMemory->tEmbedder = tResolvedEmbedder;
    }
    if ( bHasResolvedEmbedder && !bResolvedEmbedderOwned &&
         tResolvedEmbedder.pfnCloneCtx && tResolvedEmbedder.pCtx ) {
        void *pClonedCtx = NULL;
        if ( tResolvedEmbedder.pfnCloneCtx(
                tResolvedEmbedder.pCtx,
                &pClonedCtx,
                NULL
             ) != XRT_NET_OK ) {
            xllm_memory_destroy(pMemory);
            return XRT_NET_ERROR;
        }
        pMemory->tEmbedder.pCtx = pClonedCtx;
        pMemory->bOwnsEmbedderCtx = true;
    } else {
        pMemory->bOwnsEmbedderCtx = bResolvedEmbedderOwned;
    }
    if ( bHasResolvedEmbedder && !bResolvedEmbedderOwned ) {
        xllm__xvalue_addref(pMemory->tEmbedder.tVendorExtra);
    }
    pMemory->tVendorExtra = pUseOptions->tVendorExtra;
    xllm__xvalue_addref(pMemory->tVendorExtra);
    pMemory->pMutex = xrtMutexCreate();
    if ( !pMemory->pMutex ) {
        xllm_memory_destroy(pMemory);
        return XRT_NET_ERROR;
    }
    if ( xllm__memory_sqlite_open(pMemory) != SQLITE_OK ) {
        xllm_memory_destroy(pMemory);
        return XRT_NET_ERROR;
    }

    *ppMemory = pMemory;
    return XRT_NET_OK;
}

XLLM_API void xllm_memory_destroy(xllm_memory *pMemory)
{
    size_t i;

    if ( !pMemory ) {
        return;
    }

    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        xllm__memory_record_free(&pMemory->pRecords[i]);
    }
    if ( pMemory->pRecords ) {
        xrtFree(pMemory->pRecords);
    }
    xllm__free_cstr(&pMemory->sNamespace);
    xllm__free_cstr(&pMemory->sMemoryProfileId);
    xllm__free_cstr(&pMemory->sSqlitePath);
    xllm__free_cstr(&pMemory->sSqliteVectorExtensionPath);
    xllm__free_cstr(&pMemory->sStoredMemoryProfileId);
    xllm__free_cstr(&pMemory->sVectorTableName);
    xllm__memory_embedder_release(&pMemory->tEmbedder, pMemory->bOwnsEmbedderCtx);
    xllm__xvalue_release(&pMemory->tVendorExtra);
    xllm__memory_sqlite_close(pMemory);
    if ( pMemory->pMutex ) {
        xrtMutexDestroy(pMemory->pMutex);
    }
    xrtFree(pMemory);
}

XLLM_API int xllm_memory_ingest_text(
    xllm_memory *pMemory,
    const xllm_memory_ingest_options *pOptions,
    xllm_error *pError
)
{
    xllm_memory_ingest_options tDefaultOptions;
    const xllm_memory_ingest_options *pUseOptions = pOptions;
    xllm__memory_record_entry tRecord;
    size_t iExisting = (size_t)-1;
    int iPersistRc = SQLITE_OK;
    size_t i;

    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory handle is required");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_ingest_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sRecordId || !pUseOptions->sRecordId[0] || !pUseOptions->sText || !pUseOptions->sText[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "record_id and text are required for memory ingest");
        return XRT_NET_ERROR;
    }
    if ( pUseOptions->eScope != XLLM_MEMORY_SCOPE_MEMORY && pUseOptions->eScope != XLLM_MEMORY_SCOPE_KNOWLEDGE ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory ingest scope must be memory or knowledge");
        return XRT_NET_ERROR;
    }

    memset(&tRecord, 0, sizeof(tRecord));
    tRecord.eScope = pUseOptions->eScope;
    tRecord.sRecordId = xllm__dup_cstr(pUseOptions->sRecordId);
    tRecord.sTitle = xllm__dup_cstr(pUseOptions->sTitle);
    tRecord.sSourceUri = xllm__dup_cstr(pUseOptions->sSourceUri);
    tRecord.sText = xllm__dup_cstr(pUseOptions->sText);
    tRecord.tMetadata = pUseOptions->tMetadata;
    tRecord.tVendorExtra = pUseOptions->tVendorExtra;
    xllm__xvalue_addref(tRecord.tMetadata);
    xllm__xvalue_addref(tRecord.tVendorExtra);
    if ( !tRecord.sRecordId || !tRecord.sText ) {
        xllm__memory_record_free(&tRecord);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory record");
        return XRT_NET_ERROR;
    }
    if ( xllm__memory_record_assign_default_profiles(pMemory, &tRecord) != XRT_NET_OK ) {
        xllm__memory_record_free(&tRecord);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory record profiles");
        return XRT_NET_ERROR;
    }
    if ( xllm__memory_record_rechunk(pMemory, &tRecord, pUseOptions->uChunkChars, pUseOptions->uChunkOverlapChars) != XRT_NET_OK ) {
        xllm__memory_record_free(&tRecord);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to chunk memory record");
        return XRT_NET_ERROR;
    }
    if ( xllm__memory_record_embed_chunks(pMemory, &tRecord, pError) != XRT_NET_OK ) {
        xllm__memory_record_free(&tRecord);
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        if ( pMemory->pRecords[i].eScope == pUseOptions->eScope &&
             strcmp(pMemory->pRecords[i].sRecordId, pUseOptions->sRecordId) == 0 ) {
            iExisting = i;
            break;
        }
    }

    if ( iExisting != (size_t)-1 ) {
        if ( !pUseOptions->bReplaceExisting ) {
            xrtMutexUnlock(pMemory->pMutex);
            xllm__memory_record_free(&tRecord);
            xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory record already exists");
            return XRT_NET_ERROR;
        }
        iPersistRc = xllm__memory_sqlite_persist_record_locked(pMemory, &tRecord);
        if ( iPersistRc != SQLITE_OK ) {
            char sBuffer[512];
            const char *sSqliteMessage = (pMemory->pSqliteDb != NULL) ? sqlite3_errmsg(pMemory->pSqliteDb) : NULL;
            xrtMutexUnlock(pMemory->pMutex);
            xllm__memory_record_free(&tRecord);
            snprintf(
                sBuffer,
                sizeof(sBuffer),
                "failed to persist memory record to sqlite rc=%d%s%s",
                iPersistRc,
                (sSqliteMessage && sSqliteMessage[0]) ? " msg=" : "",
                (sSqliteMessage && sSqliteMessage[0]) ? sSqliteMessage : ""
            );
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, sBuffer);
            return XRT_NET_ERROR;
        }
        xllm__memory_record_free(&pMemory->pRecords[iExisting]);
        pMemory->pRecords[iExisting] = tRecord;
    } else {
        iPersistRc = xllm__memory_sqlite_persist_record_locked(pMemory, &tRecord);
        if ( iPersistRc != SQLITE_OK ) {
            char sBuffer[512];
            const char *sSqliteMessage = (pMemory->pSqliteDb != NULL) ? sqlite3_errmsg(pMemory->pSqliteDb) : NULL;
            xrtMutexUnlock(pMemory->pMutex);
            xllm__memory_record_free(&tRecord);
            snprintf(
                sBuffer,
                sizeof(sBuffer),
                "failed to persist memory record to sqlite rc=%d%s%s",
                iPersistRc,
                (sSqliteMessage && sSqliteMessage[0]) ? " msg=" : "",
                (sSqliteMessage && sSqliteMessage[0]) ? sSqliteMessage : ""
            );
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, sBuffer);
            return XRT_NET_ERROR;
        }
        if ( xllm__append_buffer(
                    (void **)&pMemory->pRecords,
                    sizeof(tRecord),
                    &pMemory->iRecordCount,
                    &pMemory->iRecordCapacity,
                    &tRecord
                ) != XRT_NET_OK ) {
            xrtMutexUnlock(pMemory->pMutex);
            xllm__memory_record_free(&tRecord);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to append memory record");
            return XRT_NET_ERROR;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_ingest_turn_response(
    xllm_memory *pMemory,
    const xllm_memory_ingest_turn_response_options *pOptions,
    xllm_error *pError
)
{
    xllm_memory_ingest_turn_response_options tDefaultOptions;
    const xllm_memory_ingest_turn_response_options *pUseOptions = pOptions;
    xllm_memory_ingest_options tIngestOptions;
    char *sRecordId = NULL;
    char *sTitle = NULL;
    char *sSourceUri = NULL;
    char *sTranscript = NULL;
    xvalue tMetadata = 0;
    int iStatus;
    xllm_memory_extraction_policy eExtractionPolicy;

    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory handle is required");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_ingest_turn_response_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    eExtractionPolicy = xllm__memory_resolve_extraction_policy(pUseOptions->eExtractionPolicy);
    if ( pUseOptions->eScope != XLLM_MEMORY_SCOPE_MEMORY &&
         pUseOptions->eScope != XLLM_MEMORY_SCOPE_KNOWLEDGE ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "turn_response ingest scope must be memory or knowledge");
        return XRT_NET_ERROR;
    }
    if ( eExtractionPolicy == XLLM_MEMORY_EXTRACTION_POLICY_NONE ) {
        return XRT_NET_OK;
    }
    if ( eExtractionPolicy != XLLM_MEMORY_EXTRACTION_POLICY_TURN_RESPONSE ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "unsupported turn_response extraction policy");
        return XRT_NET_ERROR;
    }
    if ( !pUseOptions->pTurn && !pUseOptions->pResponse ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "turn_response ingest requires a turn, a response, or both");
        return XRT_NET_ERROR;
    }

    sTitle = (pUseOptions->sTitle && pUseOptions->sTitle[0])
        ? xllm__dup_cstr(pUseOptions->sTitle)
        : xllm__dup_cstr("Conversation memory");
    sSourceUri = xllm__memory_make_turn_response_source_uri(pUseOptions, pUseOptions->sRecordId);
    sRecordId = xllm__memory_make_turn_response_record_id(pUseOptions, sSourceUri);
    if ( !sTitle || !sRecordId ) {
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate turn_response ingest record metadata");
        return XRT_NET_ERROR;
    }
    if ( !sSourceUri ) {
        sSourceUri = xllm__memory_make_turn_response_source_uri(pUseOptions, sRecordId);
    }
    if ( !sSourceUri ) {
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate turn_response ingest source uri");
        return XRT_NET_ERROR;
    }

    sTranscript = xllm__memory_build_turn_response_transcript(pUseOptions, pError);
    if ( !sTranscript ) {
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        return XRT_NET_ERROR;
    }

    {
        int64 iCreatedAtUnix = xllm__memory_lookup_record_metadata_int(
            pMemory,
            pUseOptions->eScope,
            sRecordId,
            XLLM__MEMORY_METADATA_KEY_CREATED_AT_UNIX
        );
        int64 iUpdatedAtUnix = (pUseOptions->iUpdatedAtUnix > 0) ? pUseOptions->iUpdatedAtUnix : xrtToUnixTime(xrtNow());

        if ( iCreatedAtUnix <= 0 ) {
            iCreatedAtUnix = iUpdatedAtUnix;
        }
        tMetadata = xllm__memory_make_turn_response_metadata(
            pUseOptions->tMetadata,
            pUseOptions,
            iCreatedAtUnix,
            iUpdatedAtUnix
        );
    }
    if ( !tMetadata ) {
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        xrtFree(sTranscript);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build turn_response metadata");
        return XRT_NET_ERROR;
    }

    xllm_memory_ingest_options_init(&tIngestOptions);
    tIngestOptions.eScope = pUseOptions->eScope;
    tIngestOptions.sRecordId = sRecordId;
    tIngestOptions.sTitle = sTitle;
    tIngestOptions.sSourceUri = sSourceUri;
    tIngestOptions.sText = sTranscript;
    tIngestOptions.bReplaceExisting = pUseOptions->bReplaceExisting;
    tIngestOptions.uChunkChars = pUseOptions->uChunkChars;
    tIngestOptions.uChunkOverlapChars = pUseOptions->uChunkOverlapChars;
    tIngestOptions.tMetadata = tMetadata;
    tIngestOptions.tVendorExtra = pUseOptions->tVendorExtra;
    iStatus = xllm_memory_ingest_text(pMemory, &tIngestOptions, pError);

    xvoUnref(tMetadata);
    xllm__free_cstr(&sRecordId);
    xllm__free_cstr(&sTitle);
    xllm__free_cstr(&sSourceUri);
    if ( sTranscript ) {
        xrtFree(sTranscript);
    }
    return iStatus;
}

XLLM_API int xllm_memory_ingest_file(
    xllm_memory *pMemory,
    const xllm_memory_ingest_file_options *pOptions,
    xllm_error *pError
)
{
    xllm_memory_ingest_file_options tDefaultOptions;
    const xllm_memory_ingest_file_options *pUseOptions = pOptions;
    xllm_memory_ingest_options tTextOptions;
    char *sText = NULL;
    char *sRecordId = NULL;
    char *sTitle = NULL;
    char *sSourceUri = NULL;
    xvalue tMetadata = 0;
    size_t iSize = 0u;
    uint64 uContentHash = 0u;
    int iStatus;

    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory handle is required");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_ingest_file_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sPath || !pUseOptions->sPath[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory ingest file requires a path");
        return XRT_NET_ERROR;
    }

    iStatus = xllm__memory_read_text_file(pUseOptions->sPath, pUseOptions->uMaxFileBytes, &sText, &iSize, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }
    if ( iSize == 0u ) {
        xrtFree(sText);
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory ingest file is empty");
        return XRT_NET_ERROR;
    }
    uContentHash = xllm__memory_hash_bytes(sText, iSize);

    if ( pUseOptions->sRecordId && pUseOptions->sRecordId[0] ) {
        sRecordId = xllm__dup_cstr(pUseOptions->sRecordId);
    } else {
        iStatus = xllm__memory_make_file_record_id(pUseOptions->sPath, &sRecordId);
        if ( iStatus != XRT_NET_OK ) {
            xrtFree(sText);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build memory file record id");
            return XRT_NET_ERROR;
        }
    }
    sTitle = (pUseOptions->sTitle && pUseOptions->sTitle[0])
        ? xllm__dup_cstr(pUseOptions->sTitle)
        : xllm__memory_dup_file_basename(pUseOptions->sPath);
    if ( pUseOptions->sSourceUri && pUseOptions->sSourceUri[0] ) {
        sSourceUri = xllm__dup_cstr(pUseOptions->sSourceUri);
    } else {
        sSourceUri = xllm__memory_make_file_source_uri(pUseOptions->sPath);
    }
    if ( !sRecordId || !sTitle || !sSourceUri ) {
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        xrtFree(sText);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to prepare memory file ingest metadata");
        return XRT_NET_ERROR;
    }

    if ( xllm__memory_make_file_content_metadata(pUseOptions->tMetadata, uContentHash, &tMetadata) != XRT_NET_OK ) {
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        xrtFree(sText);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to prepare memory file content metadata");
        return XRT_NET_ERROR;
    }

    xllm_memory_ingest_options_init(&tTextOptions);
    tTextOptions.eScope = pUseOptions->eScope;
    tTextOptions.sRecordId = sRecordId;
    tTextOptions.sTitle = sTitle;
    tTextOptions.sSourceUri = sSourceUri;
    tTextOptions.sText = sText;
    tTextOptions.bReplaceExisting = pUseOptions->bReplaceExisting;
    tTextOptions.uChunkChars = pUseOptions->uChunkChars;
    tTextOptions.uChunkOverlapChars = pUseOptions->uChunkOverlapChars;
    tTextOptions.tMetadata = tMetadata;
    tTextOptions.tVendorExtra = pUseOptions->tVendorExtra;
    iStatus = xllm_memory_ingest_text(pMemory, &tTextOptions, pError);

    xvoUnref(tMetadata);
    xllm__free_cstr(&sRecordId);
    xllm__free_cstr(&sTitle);
    xllm__free_cstr(&sSourceUri);
    if ( sText ) {
        xrtFree(sText);
    }
    return iStatus;
}

XLLM_API int xllm_memory_ingest_directory(
    xllm_memory *pMemory,
    const xllm_memory_ingest_directory_options *pOptions,
    xllm_memory_ingest_directory_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_ingest_directory_options tDefaultOptions;
    const xllm_memory_ingest_directory_options *pUseOptions = pOptions;
    xllm_memory_ingest_directory_result tLocalResult;
    xllm_memory_ingest_directory_result *pUseResult = pResult;
    xllm__memory_directory_ingest_state tState;

    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory handle is required");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_ingest_directory_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sPath || !pUseOptions->sPath[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory ingest directory requires a path");
        return XRT_NET_ERROR;
    }
    if ( !xrtDirExists((str)pUseOptions->sPath) ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory ingest directory path does not exist");
        return XRT_NET_ERROR;
    }

    if ( !pUseResult ) {
        pUseResult = &tLocalResult;
        xllm_memory_ingest_directory_result_init(pUseResult);
    } else {
        xllm_memory_ingest_directory_result_reset(pUseResult);
    }

    memset(&tState, 0, sizeof(tState));
    tState.pMemory = pMemory;
    tState.pOptions = pUseOptions;
    tState.pResult = pUseResult;
    tState.sRootPath = pUseOptions->sPath;

    xrtDirScan(
        (str)pUseOptions->sPath,
        pUseOptions->bRecursive ? 1 : 0,
        xllm__memory_ingest_directory_callback,
        &tState
    );

    if ( pUseResult->uIngestedFileCount == 0u && pUseResult->uFailedFileCount > 0u ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory ingest directory completed without ingesting any files");
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_ingest_workspace(
    xllm_memory *pMemory,
    const xllm_memory_ingest_workspace_options *pOptions,
    xllm_memory_ingest_directory_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_ingest_workspace_options tDefaultOptions;
    const xllm_memory_ingest_workspace_options *pUseOptions = pOptions;
    xllm_memory_ingest_directory_options tDirectoryOptions;
    char *sMergedIgnoredPatterns = NULL;
    int iStatus;

    if ( !pUseOptions ) {
        xllm_memory_ingest_workspace_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    xllm_memory_ingest_directory_options_init(&tDirectoryOptions);
    tDirectoryOptions.eScope = pUseOptions->eScope;
    tDirectoryOptions.sPath = pUseOptions->sPath;
    tDirectoryOptions.sRecordIdPrefix = pUseOptions->sRecordIdPrefix;
    tDirectoryOptions.sAllowedExtensions = pUseOptions->sAllowedExtensions;
    tDirectoryOptions.bRecursive = pUseOptions->bRecursive;
    tDirectoryOptions.bReplaceExisting = pUseOptions->bReplaceExisting;
    tDirectoryOptions.bSkipHidden = pUseOptions->bSkipHidden;
    tDirectoryOptions.bUseWorkspaceDefaults = true;
    tDirectoryOptions.bSkipUnchanged = pUseOptions->bSkipUnchanged;
    tDirectoryOptions.sIgnoredDirectories = pUseOptions->sIgnoredDirectories;
    tDirectoryOptions.sIgnoredExtensions = pUseOptions->sIgnoredExtensions;
    tDirectoryOptions.sSourceUriPrefix = pUseOptions->sSourceUriPrefix;
    tDirectoryOptions.uMaxFileBytes = pUseOptions->uMaxFileBytes;
    tDirectoryOptions.uChunkChars = pUseOptions->uChunkChars;
    tDirectoryOptions.uChunkOverlapChars = pUseOptions->uChunkOverlapChars;
    tDirectoryOptions.tMetadata = pUseOptions->tMetadata;
    tDirectoryOptions.tVendorExtra = pUseOptions->tVendorExtra;
    iStatus = xllm__memory_build_workspace_ignore_patterns(pUseOptions, &sMergedIgnoredPatterns, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }
    tDirectoryOptions.sIgnoredPathPatterns = sMergedIgnoredPatterns ? sMergedIgnoredPatterns : pUseOptions->sIgnoredPathPatterns;
    iStatus = xllm_memory_ingest_directory(pMemory, &tDirectoryOptions, pResult, pError);
    if ( sMergedIgnoredPatterns ) {
        xrtFree(sMergedIgnoredPatterns);
    }
    return iStatus;
}

XLLM_API int xllm_memory_sync_workspace(
    xllm_memory *pMemory,
    const xllm_memory_ingest_workspace_options *pOptions,
    xllm_memory_sync_workspace_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_ingest_workspace_options tDefaultOptions;
    const xllm_memory_ingest_workspace_options *pUseOptions = pOptions;
    xllm_memory_sync_workspace_result tLocalResult;
    xllm_memory_sync_workspace_result *pUseResult = pResult;
    xllm_memory_ingest_directory_options tDirectoryOptions;
    char *sMergedIgnoredPatterns = NULL;
    char **ppRemoveIds = NULL;
    size_t iRemoveCount = 0u;
    size_t iRemoveCapacity = 0u;
    const char *sSourceUriPrefix;
    size_t i;
    int iStatus;

    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory handle is required");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_ingest_workspace_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sPath || !pUseOptions->sPath[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory sync workspace requires a path");
        return XRT_NET_ERROR;
    }

    if ( !pUseResult ) {
        pUseResult = &tLocalResult;
        xllm_memory_sync_workspace_result_init(pUseResult);
    } else {
        xllm_memory_sync_workspace_result_reset(pUseResult);
    }

    xllm_memory_ingest_directory_options_init(&tDirectoryOptions);
    tDirectoryOptions.eScope = pUseOptions->eScope;
    tDirectoryOptions.sPath = pUseOptions->sPath;
    tDirectoryOptions.sRecordIdPrefix = pUseOptions->sRecordIdPrefix;
    tDirectoryOptions.sAllowedExtensions = pUseOptions->sAllowedExtensions;
    tDirectoryOptions.bRecursive = pUseOptions->bRecursive;
    tDirectoryOptions.bReplaceExisting = pUseOptions->bReplaceExisting;
    tDirectoryOptions.bSkipHidden = pUseOptions->bSkipHidden;
    tDirectoryOptions.bUseWorkspaceDefaults = true;
    tDirectoryOptions.bSkipUnchanged = pUseOptions->bSkipUnchanged;
    tDirectoryOptions.sIgnoredDirectories = pUseOptions->sIgnoredDirectories;
    tDirectoryOptions.sIgnoredExtensions = pUseOptions->sIgnoredExtensions;
    tDirectoryOptions.sSourceUriPrefix = pUseOptions->sSourceUriPrefix;
    tDirectoryOptions.uMaxFileBytes = pUseOptions->uMaxFileBytes;
    tDirectoryOptions.uChunkChars = pUseOptions->uChunkChars;
    tDirectoryOptions.uChunkOverlapChars = pUseOptions->uChunkOverlapChars;
    tDirectoryOptions.tMetadata = pUseOptions->tMetadata;
    tDirectoryOptions.tVendorExtra = pUseOptions->tVendorExtra;

    iStatus = xllm__memory_build_workspace_ignore_patterns(pUseOptions, &sMergedIgnoredPatterns, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }
    tDirectoryOptions.sIgnoredPathPatterns = sMergedIgnoredPatterns ? sMergedIgnoredPatterns : pUseOptions->sIgnoredPathPatterns;

    iStatus = xllm_memory_ingest_directory(pMemory, &tDirectoryOptions, &pUseResult->tIngest, pError);
    if ( iStatus != XRT_NET_OK ) {
        if ( sMergedIgnoredPatterns ) {
            xrtFree(sMergedIgnoredPatterns);
        }
        return iStatus;
    }

    sSourceUriPrefix = (pUseOptions->sSourceUriPrefix && pUseOptions->sSourceUriPrefix[0])
        ? pUseOptions->sSourceUriPrefix
        : XLLM__MEMORY_WORKSPACE_DEFAULT_SOURCE_URI_PREFIX;

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        const xllm__memory_record_entry *pRecord = &pMemory->pRecords[i];
        const char *sPath;
        const char *sSourceUri;
        char *sRecordIdCopy;
        bool bManagedByWorkspaceSync;

        if ( pRecord->eScope != pUseOptions->eScope ) {
            continue;
        }
        if ( !pRecord->sRecordId || !pRecord->sRecordId[0] ) {
            continue;
        }
        if ( pUseOptions->sRecordIdPrefix && pUseOptions->sRecordIdPrefix[0] ) {
            size_t iPrefixLength = strlen(pUseOptions->sRecordIdPrefix);
            if ( xllm__memory_ascii_strnicmp(pRecord->sRecordId, pUseOptions->sRecordIdPrefix, iPrefixLength) != 0 ) {
                continue;
            }
        }

        sPath = (const char *)xvoTableGetText(pRecord->tMetadata, XLLM__MEMORY_METADATA_KEY_PATH, 0u);
        sSourceUri = pRecord->sSourceUri;
        bManagedByWorkspaceSync = false;
        if ( sPath && sPath[0] && xllm__memory_path_is_under_root_ci(pUseOptions->sPath, sPath, NULL) ) {
            bManagedByWorkspaceSync = true;
        } else if ( sSourceUri && sSourceUri[0] && sSourceUriPrefix && sSourceUriPrefix[0] ) {
            size_t iPrefixLength = strlen(sSourceUriPrefix);
            if ( xllm__memory_ascii_strnicmp(sSourceUri, sSourceUriPrefix, iPrefixLength) == 0 ) {
                bManagedByWorkspaceSync = true;
            }
        }
        if ( !bManagedByWorkspaceSync ) {
            continue;
        }

        ++pUseResult->uExaminedRecordCount;
        if ( sPath && sPath[0] && xllm__memory_directory_path_should_be_ingested(&tDirectoryOptions, sPath) ) {
            continue;
        }

        sRecordIdCopy = xllm__dup_cstr(pRecord->sRecordId);
        if ( !sRecordIdCopy ) {
            xrtMutexUnlock(pMemory->pMutex);
            if ( ppRemoveIds ) {
                size_t j;
                for ( j = 0u; j < iRemoveCount; ++j ) {
                    xllm__free_cstr(&ppRemoveIds[j]);
                }
                xrtFree(ppRemoveIds);
            }
            if ( sMergedIgnoredPatterns ) {
                xrtFree(sMergedIgnoredPatterns);
            }
            xllm_memory_sync_workspace_result_reset(pUseResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to collect stale workspace records");
            return XRT_NET_ERROR;
        }
        if ( xllm__append_buffer(
                (void **)&ppRemoveIds,
                sizeof(char *),
                &iRemoveCount,
                &iRemoveCapacity,
                &sRecordIdCopy
             ) != XRT_NET_OK ) {
            xllm__free_cstr(&sRecordIdCopy);
            xrtMutexUnlock(pMemory->pMutex);
            if ( ppRemoveIds ) {
                size_t j;
                for ( j = 0u; j < iRemoveCount; ++j ) {
                    xllm__free_cstr(&ppRemoveIds[j]);
                }
                xrtFree(ppRemoveIds);
            }
            if ( sMergedIgnoredPatterns ) {
                xrtFree(sMergedIgnoredPatterns);
            }
            xllm_memory_sync_workspace_result_reset(pUseResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to collect stale workspace records");
            return XRT_NET_ERROR;
        }
        if ( xllm__memory_append_record_info_clone(
                &pUseResult->pRemovedRecords,
                &pUseResult->iRemovedDetailCount,
                pRecord
             ) != XRT_NET_OK ) {
            xrtMutexUnlock(pMemory->pMutex);
            if ( ppRemoveIds ) {
                size_t j;
                for ( j = 0u; j < iRemoveCount; ++j ) {
                    xllm__free_cstr(&ppRemoveIds[j]);
                }
                xrtFree(ppRemoveIds);
            }
            if ( sMergedIgnoredPatterns ) {
                xrtFree(sMergedIgnoredPatterns);
            }
            xllm_memory_sync_workspace_result_reset(pUseResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to collect stale workspace records");
            return XRT_NET_ERROR;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);

    for ( i = 0u; i < iRemoveCount; ++i ) {
        iStatus = xllm_memory_remove(pMemory, pUseOptions->eScope, ppRemoveIds[i], pError);
        if ( iStatus != XRT_NET_OK ) {
            size_t j;
            for ( j = i; j < iRemoveCount; ++j ) {
                xllm__free_cstr(&ppRemoveIds[j]);
            }
            xrtFree(ppRemoveIds);
            if ( sMergedIgnoredPatterns ) {
                xrtFree(sMergedIgnoredPatterns);
            }
            return iStatus;
        }
        ++pUseResult->uRemovedRecordCount;
        xllm__free_cstr(&ppRemoveIds[i]);
    }
    if ( ppRemoveIds ) {
        xrtFree(ppRemoveIds);
    }
    if ( sMergedIgnoredPatterns ) {
        xrtFree(sMergedIgnoredPatterns);
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_sync_file(
    xllm_memory *pMemory,
    const xllm_memory_sync_file_options *pOptions,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    xllm_memory_sync_file_options tDefaultOptions;
    const xllm_memory_sync_file_options *pUseOptions = pOptions;
    xllm_memory_sync_workspace_result tSyncResult;
    xllm_memory_ingest_file_options tFileOptions;
    const char *sAllowedExtensions;
    const char *sIgnoredDirectories;
    const char *sIgnoredExtensions;
    const char *sIgnoredPathPatterns;
    const char *sSourceUriPrefix;
    uint64 uEffectiveMaxFileBytes;
    const char *sRelativePath = NULL;
    char *sRecordId = NULL;
    char *sTitle = NULL;
    char *sSourceUri = NULL;
    xvalue tMetadata = 0;
    uint64 uFileSize = 0u;
    int64 iMtimeUnix = 0;
    size_t iExistingByRecordId = (size_t)-1;
    bool bHadExistingRecord = false;
    size_t i;
    int iStatus;
    struct _stat64 tStat;

    if ( !pMemory || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory sync file requires memory handle and output");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_sync_file_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sPath || !pUseOptions->sPath[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory sync file requires a path");
        return XRT_NET_ERROR;
    }

    xllm_memory_change_set_reset(pResult);
    xllm_memory_sync_workspace_result_init(&tSyncResult);
    xllm_memory_ingest_file_options_init(&tFileOptions);

    sAllowedExtensions = pUseOptions->sAllowedExtensions;
    sIgnoredDirectories = pUseOptions->sIgnoredDirectories;
    sIgnoredExtensions = pUseOptions->sIgnoredExtensions;
    sIgnoredPathPatterns = pUseOptions->sIgnoredPathPatterns;
    sSourceUriPrefix = pUseOptions->sSourceUriPrefix;
    uEffectiveMaxFileBytes = pUseOptions->uMaxFileBytes;
    if ( pUseOptions->bUseWorkspaceDefaults ) {
        if ( !sAllowedExtensions || !sAllowedExtensions[0] ) {
            sAllowedExtensions = XLLM__MEMORY_WORKSPACE_ALLOWED_EXTENSIONS;
        }
        if ( !sIgnoredDirectories || !sIgnoredDirectories[0] ) {
            sIgnoredDirectories = XLLM__MEMORY_WORKSPACE_IGNORED_DIRECTORIES;
        }
        if ( !sIgnoredExtensions || !sIgnoredExtensions[0] ) {
            sIgnoredExtensions = XLLM__MEMORY_WORKSPACE_IGNORED_EXTENSIONS;
        }
        if ( !sSourceUriPrefix || !sSourceUriPrefix[0] ) {
            sSourceUriPrefix = XLLM__MEMORY_WORKSPACE_DEFAULT_SOURCE_URI_PREFIX;
        }
        if ( uEffectiveMaxFileBytes == 0u ) {
            uEffectiveMaxFileBytes = XLLM__MEMORY_WORKSPACE_DEFAULT_MAX_FILE_BYTES;
        }
    }

    if ( pUseOptions->sRootPath && pUseOptions->sRootPath[0] &&
         xllm__memory_path_is_under_root_ci(pUseOptions->sRootPath, pUseOptions->sPath, &sRelativePath) ) {
        if ( !sRelativePath || !sRelativePath[0] ) {
            sRelativePath = pUseOptions->sPath;
        }
    } else {
        sRelativePath = pUseOptions->sPath;
    }

    if ( pUseOptions->sRecordId && pUseOptions->sRecordId[0] ) {
        sRecordId = xllm__dup_cstr(pUseOptions->sRecordId);
    } else if ( pUseOptions->sRecordIdPrefix && pUseOptions->sRecordIdPrefix[0] ) {
        iStatus = xllm__memory_make_file_record_id_prefixed(pUseOptions->sRecordIdPrefix, pUseOptions->sPath, &sRecordId);
        if ( iStatus != XRT_NET_OK ) {
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build memory sync file record id");
            return XRT_NET_ERROR;
        }
    } else {
        iStatus = xllm__memory_make_file_record_id(pUseOptions->sPath, &sRecordId);
        if ( iStatus != XRT_NET_OK ) {
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build memory sync file record id");
            return XRT_NET_ERROR;
        }
    }

    if ( pUseOptions->sTitle && pUseOptions->sTitle[0] ) {
        sTitle = xllm__dup_cstr(pUseOptions->sTitle);
    } else if ( pUseOptions->sRootPath && pUseOptions->sRootPath[0] ) {
        sTitle = xllm__memory_dup_relative_path(pUseOptions->sRootPath, pUseOptions->sPath);
    } else {
        sTitle = xllm__memory_dup_file_basename(pUseOptions->sPath);
    }

    if ( pUseOptions->sSourceUri && pUseOptions->sSourceUri[0] ) {
        sSourceUri = xllm__dup_cstr(pUseOptions->sSourceUri);
    } else if ( sSourceUriPrefix && sSourceUriPrefix[0] ) {
        sSourceUri = xllm__memory_make_prefixed_relative_source_uri(
            sSourceUriPrefix,
            pUseOptions->sRootPath,
            pUseOptions->sPath
        );
    } else {
        sSourceUri = xllm__memory_make_file_source_uri(pUseOptions->sPath);
    }

    if ( !sRecordId || !sTitle || !sSourceUri ) {
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to prepare memory sync file metadata");
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pMemory->pMutex);
    iExistingByRecordId = xllm__memory_find_record_index_locked(pMemory, pUseOptions->eScope, sRecordId);
    xrtMutexUnlock(pMemory->pMutex);
    bHadExistingRecord = (iExistingByRecordId != (size_t)-1);

    if ( _stat64(pUseOptions->sPath, &tStat) != 0 || !(tStat.st_mode & _S_IFREG) ) {
        xrtMutexLock(pMemory->pMutex);
        for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
            bool bScopeMatches = (pMemory->pRecords[i].eScope == pUseOptions->eScope);
            bool bMatch = false;
            if ( !bScopeMatches ) {
                continue;
            }
            if ( sSourceUri && pMemory->pRecords[i].sSourceUri &&
                 strcmp(pMemory->pRecords[i].sSourceUri, sSourceUri) == 0 ) {
                bMatch = true;
            } else if ( sRecordId && pMemory->pRecords[i].sRecordId &&
                        strcmp(pMemory->pRecords[i].sRecordId, sRecordId) == 0 ) {
                bMatch = true;
            }
            if ( bMatch ) {
                (void)xllm__memory_append_record_info_clone(
                    &tSyncResult.pRemovedRecords,
                    &tSyncResult.iRemovedDetailCount,
                    &pMemory->pRecords[i]
                );
            }
        }
        xrtMutexUnlock(pMemory->pMutex);

        if ( tSyncResult.iRemovedDetailCount > 0u ) {
            uint32 uRemovedCount = 0u;
            iStatus = xllm_memory_remove_by_source_uri(pMemory, pUseOptions->eScope, sSourceUri, &uRemovedCount, pError);
            if ( iStatus == XRT_NET_OK && uRemovedCount == 0u && bHadExistingRecord ) {
                iStatus = xllm_memory_remove(pMemory, pUseOptions->eScope, sRecordId, pError);
                if ( iStatus == XRT_NET_OK ) {
                    uRemovedCount = 1u;
                }
            }
            if ( iStatus != XRT_NET_OK ) {
                if ( sRecordId ) xllm__free_cstr(&sRecordId);
                if ( sTitle ) xllm__free_cstr(&sTitle);
                if ( sSourceUri ) xllm__free_cstr(&sSourceUri);
                xllm_memory_sync_workspace_result_reset(&tSyncResult);
                return iStatus;
            }
            tSyncResult.uRemovedRecordCount = uRemovedCount;
        }

        iStatus = xllm_memory_make_change_set_from_sync(&tSyncResult, pResult, pError);
        xllm_memory_sync_workspace_result_reset(&tSyncResult);
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        return iStatus;
    }

    if ( pUseOptions->bSkipHidden && xllm__memory_path_has_hidden_component(sRelativePath) ) {
        (void)xllm__memory_append_skipped_file_info(&tSyncResult.tIngest.pSkippedFiles,
                                                    &tSyncResult.tIngest.iSkippedDetailCount,
                                                    pUseOptions->sRootPath,
                                                    pUseOptions->sPath,
                                                    sRelativePath,
                                                    sSourceUriPrefix,
                                                    XLLM_MEMORY_SKIP_HIDDEN,
                                                    0u);
        ++tSyncResult.tIngest.uSkippedFileCount;
    } else if ( xllm__memory_path_has_ignored_directory(sRelativePath, sIgnoredDirectories) ) {
        (void)xllm__memory_append_skipped_file_info(&tSyncResult.tIngest.pSkippedFiles,
                                                    &tSyncResult.tIngest.iSkippedDetailCount,
                                                    pUseOptions->sRootPath,
                                                    pUseOptions->sPath,
                                                    sRelativePath,
                                                    sSourceUriPrefix,
                                                    XLLM_MEMORY_SKIP_IGNORED_DIRECTORY,
                                                    0u);
        ++tSyncResult.tIngest.uSkippedFileCount;
    } else if ( xllm__memory_path_matches_ignored_patterns(sIgnoredPathPatterns, sRelativePath) ) {
        (void)xllm__memory_append_skipped_file_info(&tSyncResult.tIngest.pSkippedFiles,
                                                    &tSyncResult.tIngest.iSkippedDetailCount,
                                                    pUseOptions->sRootPath,
                                                    pUseOptions->sPath,
                                                    sRelativePath,
                                                    sSourceUriPrefix,
                                                    XLLM_MEMORY_SKIP_IGNORED_PATH_PATTERN,
                                                    0u);
        ++tSyncResult.tIngest.uSkippedFileCount;
    } else if ( xllm__memory_extension_is_ignored(sIgnoredExtensions, sRelativePath) ) {
        (void)xllm__memory_append_skipped_file_info(&tSyncResult.tIngest.pSkippedFiles,
                                                    &tSyncResult.tIngest.iSkippedDetailCount,
                                                    pUseOptions->sRootPath,
                                                    pUseOptions->sPath,
                                                    sRelativePath,
                                                    sSourceUriPrefix,
                                                    XLLM_MEMORY_SKIP_IGNORED_EXTENSION,
                                                    0u);
        ++tSyncResult.tIngest.uSkippedFileCount;
    } else if ( !xllm__memory_extension_is_allowed(sAllowedExtensions, sRelativePath) ) {
        (void)xllm__memory_append_skipped_file_info(&tSyncResult.tIngest.pSkippedFiles,
                                                    &tSyncResult.tIngest.iSkippedDetailCount,
                                                    pUseOptions->sRootPath,
                                                    pUseOptions->sPath,
                                                    sRelativePath,
                                                    sSourceUriPrefix,
                                                    XLLM_MEMORY_SKIP_DISALLOWED_EXTENSION,
                                                    0u);
        ++tSyncResult.tIngest.uSkippedFileCount;
    } else if ( xllm__memory_get_file_size(pUseOptions->sPath, &uFileSize) != XRT_NET_OK ) {
        (void)xllm__memory_append_failed_file_info(&tSyncResult.tIngest.pFailedFiles,
                                                   &tSyncResult.tIngest.iFailedDetailCount,
                                                   pUseOptions->sRootPath,
                                                   pUseOptions->sPath,
                                                   sRelativePath,
                                                   sSourceUriPrefix,
                                                   XLLM_MEMORY_FAIL_GET_SIZE,
                                                   0u,
                                                   NULL);
        ++tSyncResult.tIngest.uFailedFileCount;
    } else if ( uEffectiveMaxFileBytes > 0u && uFileSize > uEffectiveMaxFileBytes ) {
        (void)xllm__memory_append_skipped_file_info(&tSyncResult.tIngest.pSkippedFiles,
                                                    &tSyncResult.tIngest.iSkippedDetailCount,
                                                    pUseOptions->sRootPath,
                                                    pUseOptions->sPath,
                                                    sRelativePath,
                                                    sSourceUriPrefix,
                                                    XLLM_MEMORY_SKIP_TOO_LARGE,
                                                    uFileSize);
        ++tSyncResult.tIngest.uSkippedFileCount;
    }

    if ( tSyncResult.tIngest.uSkippedFileCount > 0u || tSyncResult.tIngest.uFailedFileCount > 0u ) {
        if ( tSyncResult.tIngest.uSkippedFileCount > 0u && iExistingByRecordId != (size_t)-1 ) {
            xrtMutexLock(pMemory->pMutex);
            if ( iExistingByRecordId < pMemory->iRecordCount &&
                 pMemory->pRecords[iExistingByRecordId].sRecordId &&
                 strcmp(pMemory->pRecords[iExistingByRecordId].sRecordId, sRecordId) == 0 ) {
                (void)xllm__memory_append_record_info_clone(
                    &tSyncResult.pRemovedRecords,
                    &tSyncResult.iRemovedDetailCount,
                    &pMemory->pRecords[iExistingByRecordId]
                );
            }
            xrtMutexUnlock(pMemory->pMutex);
            if ( tSyncResult.iRemovedDetailCount > 0u ) {
                iStatus = xllm_memory_remove(pMemory, pUseOptions->eScope, sRecordId, pError);
                if ( iStatus != XRT_NET_OK ) {
                    uint32 uRemovedCount = 0u;
                    iStatus = xllm_memory_remove_by_source_uri(pMemory, pUseOptions->eScope, sSourceUri, &uRemovedCount, pError);
                }
                if ( iStatus != XRT_NET_OK ) {
                    xllm_memory_sync_workspace_result_reset(&tSyncResult);
                    xllm__free_cstr(&sRecordId);
                    xllm__free_cstr(&sTitle);
                    xllm__free_cstr(&sSourceUri);
                    return iStatus;
                }
                tSyncResult.uRemovedRecordCount = (uint32)tSyncResult.iRemovedDetailCount;
            }
        }
        iStatus = xllm_memory_make_change_set_from_sync(&tSyncResult, pResult, pError);
        xllm_memory_sync_workspace_result_reset(&tSyncResult);
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        return iStatus;
    }

    if ( xllm__memory_get_file_mtime_unix(pUseOptions->sPath, &iMtimeUnix) != XRT_NET_OK ) {
        (void)xllm__memory_append_failed_file_info(&tSyncResult.tIngest.pFailedFiles,
                                                   &tSyncResult.tIngest.iFailedDetailCount,
                                                   pUseOptions->sRootPath,
                                                   pUseOptions->sPath,
                                                   sRelativePath,
                                                   sSourceUriPrefix,
                                                   XLLM_MEMORY_FAIL_GET_MTIME,
                                                   uFileSize,
                                                   NULL);
        ++tSyncResult.tIngest.uFailedFileCount;
        iStatus = xllm_memory_make_change_set_from_sync(&tSyncResult, pResult, pError);
        xllm_memory_sync_workspace_result_reset(&tSyncResult);
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        return iStatus;
    }

    tMetadata = xllm__memory_make_file_metadata(pUseOptions->tMetadata, pUseOptions->sRootPath, pUseOptions->sPath, uFileSize, iMtimeUnix);
    if ( !tMetadata ) {
        (void)xllm__memory_append_failed_file_info(&tSyncResult.tIngest.pFailedFiles,
                                                   &tSyncResult.tIngest.iFailedDetailCount,
                                                   pUseOptions->sRootPath,
                                                   pUseOptions->sPath,
                                                   sRelativePath,
                                                   sSourceUriPrefix,
                                                   XLLM_MEMORY_FAIL_BUILD_METADATA,
                                                   uFileSize,
                                                   NULL);
        ++tSyncResult.tIngest.uFailedFileCount;
        iStatus = xllm_memory_make_change_set_from_sync(&tSyncResult, pResult, pError);
        xllm_memory_sync_workspace_result_reset(&tSyncResult);
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        return iStatus;
    }

    if ( pUseOptions->bSkipUnchanged && iExistingByRecordId != (size_t)-1 ) {
        bool bUnchanged = false;
        xrtMutexLock(pMemory->pMutex);
        if ( iExistingByRecordId < pMemory->iRecordCount &&
             pMemory->pRecords[iExistingByRecordId].sRecordId &&
             strcmp(pMemory->pRecords[iExistingByRecordId].sRecordId, sRecordId) == 0 &&
             xllm__memory_record_matches_file_fingerprint(&pMemory->pRecords[iExistingByRecordId],
                                                          pUseOptions->sPath,
                                                          uFileSize,
                                                          iMtimeUnix) ) {
            bUnchanged = true;
        }
        xrtMutexUnlock(pMemory->pMutex);
        if ( !bUnchanged ) {
            bUnchanged = xllm__memory_existing_record_matches_file_content(
                pMemory,
                pUseOptions->eScope,
                sRecordId,
                pUseOptions->sPath,
                uEffectiveMaxFileBytes,
                NULL
            );
        }
        if ( bUnchanged ) {
            xvoUnref(tMetadata);
            (void)xllm__memory_append_skipped_file_info(&tSyncResult.tIngest.pSkippedFiles,
                                                        &tSyncResult.tIngest.iSkippedDetailCount,
                                                        pUseOptions->sRootPath,
                                                        pUseOptions->sPath,
                                                        sRelativePath,
                                                        sSourceUriPrefix,
                                                        XLLM_MEMORY_SKIP_UNCHANGED,
                                                        uFileSize);
            ++tSyncResult.tIngest.uSkippedFileCount;
            iStatus = xllm_memory_make_change_set_from_sync(&tSyncResult, pResult, pError);
            xllm_memory_sync_workspace_result_reset(&tSyncResult);
            xllm__free_cstr(&sRecordId);
            xllm__free_cstr(&sTitle);
            xllm__free_cstr(&sSourceUri);
            return iStatus;
        }
    }

    tFileOptions.eScope = pUseOptions->eScope;
    tFileOptions.sPath = pUseOptions->sPath;
    tFileOptions.sRecordId = sRecordId;
    tFileOptions.sTitle = sTitle;
    tFileOptions.sSourceUri = sSourceUri;
    tFileOptions.bReplaceExisting = pUseOptions->bReplaceExisting;
    tFileOptions.uMaxFileBytes = uEffectiveMaxFileBytes;
    tFileOptions.uChunkChars = pUseOptions->uChunkChars;
    tFileOptions.uChunkOverlapChars = pUseOptions->uChunkOverlapChars;
    tFileOptions.tMetadata = tMetadata;
    tFileOptions.tVendorExtra = pUseOptions->tVendorExtra;

    iStatus = xllm_memory_ingest_file(pMemory, &tFileOptions, pError);
    xvoUnref(tMetadata);
    if ( iStatus != XRT_NET_OK ) {
        (void)xllm__memory_append_failed_file_info(&tSyncResult.tIngest.pFailedFiles,
                                                   &tSyncResult.tIngest.iFailedDetailCount,
                                                   pUseOptions->sRootPath,
                                                   pUseOptions->sPath,
                                                   sRelativePath,
                                                   sSourceUriPrefix,
                                                   XLLM_MEMORY_FAIL_INGEST,
                                                   uFileSize,
                                                   pError);
        ++tSyncResult.tIngest.uFailedFileCount;
        iStatus = xllm_memory_make_change_set_from_sync(&tSyncResult, pResult, pError);
        xllm_memory_sync_workspace_result_reset(&tSyncResult);
        xllm__free_cstr(&sRecordId);
        xllm__free_cstr(&sTitle);
        xllm__free_cstr(&sSourceUri);
        return iStatus;
    }

    xrtMutexLock(pMemory->pMutex);
    iExistingByRecordId = xllm__memory_find_record_index_locked(pMemory, pUseOptions->eScope, sRecordId);
    if ( iExistingByRecordId != (size_t)-1 ) {
        if ( xllm__memory_append_record_info_clone(
                (bHadExistingRecord ? &tSyncResult.tIngest.pUpdatedRecords : &tSyncResult.tIngest.pCreatedRecords),
                (bHadExistingRecord ? &tSyncResult.tIngest.iUpdatedDetailCount : &tSyncResult.tIngest.iCreatedDetailCount),
                &pMemory->pRecords[iExistingByRecordId]
             ) == XRT_NET_OK ) {
            if ( bHadExistingRecord ) {
                ++tSyncResult.tIngest.uUpdatedRecordCount;
            } else {
                ++tSyncResult.tIngest.uCreatedRecordCount;
            }
            ++tSyncResult.tIngest.uIngestedFileCount;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);

    if ( tSyncResult.tIngest.uIngestedFileCount == 0u ) {
        xrtMutexLock(pMemory->pMutex);
        iExistingByRecordId = xllm__memory_find_record_index_locked(pMemory, pUseOptions->eScope, sRecordId);
        if ( iExistingByRecordId != (size_t)-1 ) {
            (void)xllm__memory_append_record_info_clone(&tSyncResult.tIngest.pCreatedRecords,
                                                        &tSyncResult.tIngest.iCreatedDetailCount,
                                                        &pMemory->pRecords[iExistingByRecordId]);
            ++tSyncResult.tIngest.uCreatedRecordCount;
            ++tSyncResult.tIngest.uIngestedFileCount;
        }
        xrtMutexUnlock(pMemory->pMutex);
    }

    iStatus = xllm_memory_make_change_set_from_sync(&tSyncResult, pResult, pError);
    xllm_memory_sync_workspace_result_reset(&tSyncResult);
    xllm__free_cstr(&sRecordId);
    xllm__free_cstr(&sTitle);
    xllm__free_cstr(&sSourceUri);
    return iStatus;
}

static int xllm__memory_validate_file_event(
    const xllm_memory_file_event *pEvent,
    xllm_error *pError
)
{
    if ( !pEvent ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event is required");
        return XRT_NET_ERROR;
    }

    switch ( pEvent->eKind ) {
        case XLLM_MEMORY_FILE_EVENT_CREATED:
        case XLLM_MEMORY_FILE_EVENT_UPDATED:
        case XLLM_MEMORY_FILE_EVENT_DELETED:
            if ( !pEvent->sPath || !pEvent->sPath[0] ) {
                xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event requires path");
                return XRT_NET_ERROR;
            }
            return XRT_NET_OK;
        case XLLM_MEMORY_FILE_EVENT_RENAMED:
            if ( !pEvent->sPreviousPath || !pEvent->sPreviousPath[0] ||
                 !pEvent->sPath || !pEvent->sPath[0] ) {
                xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory rename event requires previous and current path");
                return XRT_NET_ERROR;
            }
            return XRT_NET_OK;
        default:
            xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event kind is unsupported");
            return XRT_NET_ERROR;
    }
}

XLLM_API int xllm_memory_sync_files(
    xllm_memory *pMemory,
    const xllm_memory_sync_files_options *pOptions,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    xllm_memory_sync_files_options tDefaultOptions;
    const xllm_memory_sync_files_options *pUseOptions = pOptions;
    size_t i;

    if ( !pMemory || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory sync files requires memory handle and output");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_sync_files_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->pItems || pUseOptions->iItemCount == 0u ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory sync files requires at least one item");
        return XRT_NET_ERROR;
    }

    xllm_memory_change_set_reset(pResult);

    for ( i = 0u; i < pUseOptions->iItemCount; ++i ) {
        if ( xllm__memory_sync_file_batch_run_one(
                pMemory,
                &pUseOptions->pItems[i],
                pUseOptions->bContinueOnError,
                pResult,
                pError
             ) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_memory_sync_file_events(
    xllm_memory *pMemory,
    const xllm_memory_sync_file_events_options *pOptions,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    xllm_memory_sync_file_events_options tDefaultOptions;
    const xllm_memory_sync_file_events_options *pUseOptions = pOptions;
    xllm_memory_sync_file_options tSyncOptions;
    size_t i;

    if ( !pMemory || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory sync file events requires memory handle and output");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_sync_file_events_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->pItems || pUseOptions->iItemCount == 0u ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory sync file events requires at least one item");
        return XRT_NET_ERROR;
    }

    xllm_memory_change_set_reset(pResult);

    for ( i = 0u; i < pUseOptions->iItemCount; ++i ) {
        const xllm_memory_file_event *pEvent = &pUseOptions->pItems[i];

        tSyncOptions = pUseOptions->tBaseOptions;
        if ( pEvent->eKind != XLLM_MEMORY_FILE_EVENT_RENAMED &&
             (!pEvent->sPath || !pEvent->sPath[0]) ) {
            xllm_error tItemError;
            xllm_error_init(&tItemError);
            xllm__error_set(&tItemError, XLLM_ERROR_INVALID_REQUEST, "memory sync file event requires path");
            if ( xllm__memory_sync_file_batch_handle_failure(
                    pResult,
                    &tSyncOptions,
                    pUseOptions->bContinueOnError,
                    XRT_NET_ERROR,
                    &tItemError,
                    pError
                 ) != XRT_NET_OK ) {
                xllm_error_free(&tItemError);
                return XRT_NET_ERROR;
            }
            xllm_error_free(&tItemError);
            continue;
        }

        switch ( pEvent->eKind ) {
            case XLLM_MEMORY_FILE_EVENT_CREATED:
            case XLLM_MEMORY_FILE_EVENT_UPDATED:
            case XLLM_MEMORY_FILE_EVENT_DELETED:
                tSyncOptions.sPath = pEvent->sPath;
                if ( xllm__memory_sync_file_batch_run_one(
                        pMemory,
                        &tSyncOptions,
                        pUseOptions->bContinueOnError,
                        pResult,
                        pError
                     ) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                break;
            case XLLM_MEMORY_FILE_EVENT_RENAMED:
                if ( !pEvent->sPreviousPath || !pEvent->sPreviousPath[0] ||
                     !pEvent->sPath || !pEvent->sPath[0] ) {
                    xllm_error tItemError;
                    xllm_error_init(&tItemError);
                    xllm__error_set(&tItemError, XLLM_ERROR_INVALID_REQUEST, "memory rename event requires previous and current path");
                    tSyncOptions.sPath = pEvent->sPreviousPath ? pEvent->sPreviousPath : pEvent->sPath;
                    if ( xllm__memory_sync_file_batch_handle_failure(
                            pResult,
                            &tSyncOptions,
                            pUseOptions->bContinueOnError,
                            XRT_NET_ERROR,
                            &tItemError,
                            pError
                         ) != XRT_NET_OK ) {
                        xllm_error_free(&tItemError);
                        return XRT_NET_ERROR;
                    }
                    xllm_error_free(&tItemError);
                    break;
                }
                tSyncOptions.sPath = pEvent->sPreviousPath;
                if ( xllm__memory_sync_file_batch_run_one(
                        pMemory,
                        &tSyncOptions,
                        pUseOptions->bContinueOnError,
                        pResult,
                        pError
                     ) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                tSyncOptions.sPath = pEvent->sPath;
                if ( xllm__memory_sync_file_batch_run_one(
                        pMemory,
                        &tSyncOptions,
                        pUseOptions->bContinueOnError,
                        pResult,
                        pError
                     ) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                break;
            default:
            {
                xllm_error tItemError;
                xllm_error_init(&tItemError);
                tSyncOptions.sPath = pEvent->sPath;
                xllm__error_set(&tItemError, XLLM_ERROR_INVALID_REQUEST, "memory sync file event kind is unsupported");
                if ( xllm__memory_sync_file_batch_handle_failure(
                        pResult,
                        &tSyncOptions,
                        pUseOptions->bContinueOnError,
                        XRT_NET_ERROR,
                        &tItemError,
                        pError
                     ) != XRT_NET_OK ) {
                    xllm_error_free(&tItemError);
                    return XRT_NET_ERROR;
                }
                xllm_error_free(&tItemError);
                break;
            }
        }
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_memory_file_event_queue_create(
    xllm_memory_file_event_queue **ppQueue
)
{
    xllm_memory_file_event_queue *pQueue;

    if ( !ppQueue ) {
        return XRT_NET_ERROR;
    }

    *ppQueue = NULL;
    pQueue = (xllm_memory_file_event_queue *)xrtCalloc(1u, sizeof(*pQueue));
    if ( !pQueue ) {
        return XRT_NET_ERROR;
    }
    pQueue->pMutex = xrtMutexCreate();
    if ( !pQueue->pMutex ) {
        xrtFree(pQueue);
        return XRT_NET_ERROR;
    }

    *ppQueue = pQueue;
    return XRT_NET_OK;
}

XLLM_API void xllm_memory_file_event_queue_destroy(
    xllm_memory_file_event_queue *pQueue
)
{
    if ( !pQueue ) {
        return;
    }

    if ( pQueue->pMutex ) {
        xrtMutexLock(pQueue->pMutex);
    }
    xllm__memory_file_event_array_reset(pQueue->pItems, pQueue->iItemCount);
    pQueue->pItems = NULL;
    pQueue->iItemCount = 0u;
    pQueue->iItemCapacity = 0u;
    if ( pQueue->pMutex ) {
        xrtMutexUnlock(pQueue->pMutex);
        xrtMutexDestroy(pQueue->pMutex);
    }
    xrtFree(pQueue);
}

XLLM_API void xllm_memory_file_event_queue_clear(
    xllm_memory_file_event_queue *pQueue
)
{
    if ( !pQueue || !pQueue->pMutex ) {
        return;
    }

    xrtMutexLock(pQueue->pMutex);
    xllm__memory_file_event_array_reset(pQueue->pItems, pQueue->iItemCount);
    pQueue->pItems = NULL;
    pQueue->iItemCount = 0u;
    pQueue->iItemCapacity = 0u;
    xrtMutexUnlock(pQueue->pMutex);
}

XLLM_API size_t xllm_memory_file_event_queue_count(
    const xllm_memory_file_event_queue *pQueue
)
{
    size_t iCount = 0u;
    xllm_memory_file_event_queue *pMutableQueue = (xllm_memory_file_event_queue *)pQueue;

    if ( !pMutableQueue || !pMutableQueue->pMutex ) {
        return 0u;
    }

    xrtMutexLock(pMutableQueue->pMutex);
    iCount = pMutableQueue->iItemCount;
    xrtMutexUnlock(pMutableQueue->pMutex);
    return iCount;
}

XLLM_API int xllm_memory_file_event_queue_compact(
    xllm_memory_file_event_queue *pQueue,
    xllm_error *pError
)
{
    xllm_memory_file_event *pCompacted = NULL;
    size_t iCompactedCount = 0u;
    size_t i;
    size_t j;

    if ( !pQueue || !pQueue->pMutex ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event queue compact requires queue");
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pQueue->pMutex);
    if ( pQueue->iItemCount <= 1u ) {
        xrtMutexUnlock(pQueue->pMutex);
        return XRT_NET_OK;
    }

    pCompacted = (xllm_memory_file_event *)xrtCalloc(
        pQueue->iItemCount,
        sizeof(*pCompacted)
    );
    if ( !pCompacted ) {
        xrtMutexUnlock(pQueue->pMutex);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate compacted memory file event queue");
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < pQueue->iItemCount; ++i ) {
        bool bHandled = false;

        for ( j = iCompactedCount; j > 0u; --j ) {
            bool bRemoveExisting = false;

            if ( xllm__memory_file_event_try_merge(
                    &pCompacted[j - 1u],
                    &pQueue->pItems[i],
                    &bHandled,
                    &bRemoveExisting,
                    pError
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pQueue->pMutex);
                xllm__memory_file_event_array_reset(pCompacted, iCompactedCount);
                return XRT_NET_ERROR;
            }
            if ( bHandled ) {
                if ( bRemoveExisting ) {
                    xllm__memory_file_event_array_remove_at(pCompacted, &iCompactedCount, j - 1u);
                }
                break;
            }
        }

        if ( !bHandled ) {
            if ( xllm__memory_file_event_copy(&pCompacted[iCompactedCount], &pQueue->pItems[i]) != XRT_NET_OK ) {
                xrtMutexUnlock(pQueue->pMutex);
                xllm__memory_file_event_array_reset(pCompacted, iCompactedCount);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to compact memory file event queue");
                return XRT_NET_ERROR;
            }
            ++iCompactedCount;
        }
    }

    xllm__memory_file_event_array_reset(pQueue->pItems, pQueue->iItemCount);
    pQueue->pItems = pCompacted;
    pQueue->iItemCount = iCompactedCount;
    pQueue->iItemCapacity = iCompactedCount;
    xrtMutexUnlock(pQueue->pMutex);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_file_event_queue_push(
    xllm_memory_file_event_queue *pQueue,
    const xllm_memory_file_event *pEvent,
    xllm_error *pError
)
{
    xllm_memory_file_event tCopy;
    xllm_memory_file_event *pLast;
    xllm_memory_file_event *pNewItems;
    size_t iNewCapacity;

    if ( !pQueue || !pQueue->pMutex ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event queue is required");
        return XRT_NET_ERROR;
    }
    if ( xllm__memory_validate_file_event(pEvent, pError) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pQueue->pMutex);
    if ( pQueue->iItemCount > 0u ) {
        pLast = &pQueue->pItems[pQueue->iItemCount - 1u];
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_CREATED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPath) ) {
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPath) ) {
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_CREATED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPath) ) {
            xllm__memory_file_event_reset(pLast);
            --pQueue->iItemCount;
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPath) ) {
            xllm_memory_file_event tDelete;

            if ( xllm__memory_file_event_copy(&tDelete, pEvent) != XRT_NET_OK ) {
                xrtMutexUnlock(pQueue->pMutex);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to coalesce memory file delete event");
                return XRT_NET_ERROR;
            }
            xllm__memory_file_event_reset(pLast);
            *pLast = tDelete;
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_CREATED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_RENAMED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPreviousPath) ) {
            char *sNewPath = xllm__dup_cstr(pEvent->sPath);
            if ( !sNewPath ) {
                xrtMutexUnlock(pQueue->pMutex);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to coalesce memory file rename event");
                return XRT_NET_ERROR;
            }
            xllm__free_cstr((char **)&pLast->sPath);
            pLast->sPath = sNewPath;
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_RENAMED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPreviousPath) ) {
            xllm_memory_file_event tRename;

            if ( xllm__memory_file_event_copy(&tRename, pEvent) != XRT_NET_OK ) {
                xrtMutexUnlock(pQueue->pMutex);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to coalesce memory file rename event");
                return XRT_NET_ERROR;
            }
            xllm__memory_file_event_reset(pLast);
            *pLast = tRename;
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_RENAMED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_UPDATED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPath) ) {
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
        if ( pLast->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
             pEvent->eKind == XLLM_MEMORY_FILE_EVENT_DELETED &&
             xllm__memory_path_equal_ci(pLast->sPath, pEvent->sPath) ) {
            xrtMutexUnlock(pQueue->pMutex);
            return XRT_NET_OK;
        }
    }

    if ( xllm__memory_file_event_copy(&tCopy, pEvent) != XRT_NET_OK ) {
        xrtMutexUnlock(pQueue->pMutex);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to copy memory file event");
        return XRT_NET_ERROR;
    }
    if ( pQueue->iItemCount == pQueue->iItemCapacity ) {
        iNewCapacity = pQueue->iItemCapacity > 0u ? (pQueue->iItemCapacity * 2u) : 8u;
        pNewItems = (xllm_memory_file_event *)xrtRealloc(
            pQueue->pItems,
            iNewCapacity * sizeof(*pNewItems)
        );
        if ( !pNewItems ) {
            xrtMutexUnlock(pQueue->pMutex);
            xllm__memory_file_event_reset(&tCopy);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to grow memory file event queue");
            return XRT_NET_ERROR;
        }
        pQueue->pItems = pNewItems;
        pQueue->iItemCapacity = iNewCapacity;
    }
    pQueue->pItems[pQueue->iItemCount++] = tCopy;
    xrtMutexUnlock(pQueue->pMutex);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_file_event_queue_push_created(
    xllm_memory_file_event_queue *pQueue,
    const char *sPath,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_CREATED;
    tEvent.sPath = sPath;
    return xllm_memory_file_event_queue_push(pQueue, &tEvent, pError);
}

XLLM_API int xllm_memory_file_event_queue_push_updated(
    xllm_memory_file_event_queue *pQueue,
    const char *sPath,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_UPDATED;
    tEvent.sPath = sPath;
    return xllm_memory_file_event_queue_push(pQueue, &tEvent, pError);
}

XLLM_API int xllm_memory_file_event_queue_push_deleted(
    xllm_memory_file_event_queue *pQueue,
    const char *sPath,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_DELETED;
    tEvent.sPath = sPath;
    return xllm_memory_file_event_queue_push(pQueue, &tEvent, pError);
}

XLLM_API int xllm_memory_file_event_queue_push_renamed(
    xllm_memory_file_event_queue *pQueue,
    const char *sPreviousPath,
    const char *sPath,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_RENAMED;
    tEvent.sPreviousPath = sPreviousPath;
    tEvent.sPath = sPath;
    return xllm_memory_file_event_queue_push(pQueue, &tEvent, pError);
}

XLLM_API int xllm_memory_file_event_queue_drain(
    xllm_memory *pMemory,
    xllm_memory_file_event_queue *pQueue,
    const xllm_memory_file_event_queue_drain_options *pOptions,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    xllm_memory_file_event_queue_drain_options tDefaultOptions;
    const xllm_memory_file_event_queue_drain_options *pUseOptions = pOptions;
    xllm_memory_sync_file_events_options tSyncOptions;
    xllm_memory_file_event *pDrainedItems = NULL;
    size_t iDrainCount = 0u;
    int iStatus;

    if ( !pMemory || !pQueue || !pQueue->pMutex || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory file event queue drain requires memory, queue, and output");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_file_event_queue_drain_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    xllm_memory_change_set_reset(pResult);
    if ( xllm_memory_file_event_queue_compact(pQueue, pError) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pQueue->pMutex);
    iDrainCount = pQueue->iItemCount;
    if ( pUseOptions->iMaxItems > 0u && iDrainCount > pUseOptions->iMaxItems ) {
        iDrainCount = pUseOptions->iMaxItems;
    }
    if ( iDrainCount > 0u ) {
        size_t iRemaining;

        pDrainedItems = (xllm_memory_file_event *)xrtCalloc(iDrainCount, sizeof(*pDrainedItems));
        if ( !pDrainedItems ) {
            xrtMutexUnlock(pQueue->pMutex);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate drained memory file events");
            return XRT_NET_ERROR;
        }
        memcpy(pDrainedItems, pQueue->pItems, iDrainCount * sizeof(*pDrainedItems));
        memset(pQueue->pItems, 0, iDrainCount * sizeof(*pDrainedItems));
        iRemaining = pQueue->iItemCount - iDrainCount;
        if ( iRemaining > 0u ) {
            memmove(
                pQueue->pItems,
                pQueue->pItems + iDrainCount,
                iRemaining * sizeof(*pQueue->pItems)
            );
            memset(
                pQueue->pItems + iRemaining,
                0,
                iDrainCount * sizeof(*pQueue->pItems)
            );
        }
        pQueue->iItemCount = iRemaining;
    }
    xrtMutexUnlock(pQueue->pMutex);

    if ( iDrainCount == 0u ) {
        return XRT_NET_OK;
    }

    xllm_memory_sync_file_events_options_init(&tSyncOptions);
    tSyncOptions.tBaseOptions = pUseOptions->tBaseOptions;
    tSyncOptions.pItems = pDrainedItems;
    tSyncOptions.iItemCount = iDrainCount;
    tSyncOptions.bContinueOnError = pUseOptions->bContinueOnError;
    tSyncOptions.tVendorExtra = pUseOptions->tVendorExtra;

    iStatus = xllm_memory_sync_file_events(pMemory, &tSyncOptions, pResult, pError);
    xllm__memory_file_event_array_reset(pDrainedItems, iDrainCount);
    return iStatus;
}

XLLM_API int xllm_memory_watcher_bridge_create(
    xllm_memory *pMemory,
    const xllm_memory_watcher_bridge_options *pOptions,
    xllm_memory_watcher_bridge **ppBridge,
    xllm_error *pError
)
{
    xllm_memory_watcher_bridge_options tDefaultOptions;
    const xllm_memory_watcher_bridge_options *pUseOptions = pOptions;
    xllm_memory_watcher_bridge *pBridge;
    int iStatus;

    if ( !pMemory || !ppBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge create requires memory handle and output");
        return XRT_NET_ERROR;
    }

    *ppBridge = NULL;
    if ( !pUseOptions ) {
        xllm_memory_watcher_bridge_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    pBridge = (xllm_memory_watcher_bridge *)xrtCalloc(1u, sizeof(*pBridge));
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory watcher bridge");
        return XRT_NET_ERROR;
    }

    iStatus = xllm_memory_file_event_queue_create(&pBridge->pQueue);
    if ( iStatus != XRT_NET_OK ) {
        xrtFree(pBridge);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to create memory watcher bridge queue");
        return iStatus;
    }

    pBridge->pMemory = pMemory;
    xllm_memory_file_event_queue_drain_options_init(&pBridge->tDrainOptions);
    pBridge->tDrainOptions.tBaseOptions = pUseOptions->tBaseOptions;
    pBridge->tDrainOptions.iMaxItems = pUseOptions->iDefaultMaxItems;
    pBridge->tDrainOptions.bContinueOnError = pUseOptions->bContinueOnError;
    pBridge->tDrainOptions.tVendorExtra = pUseOptions->tVendorExtra;
    *ppBridge = pBridge;
    return XRT_NET_OK;
}

XLLM_API void xllm_memory_watcher_bridge_destroy(
    xllm_memory_watcher_bridge *pBridge
)
{
    if ( !pBridge ) {
        return;
    }

    xllm_memory_file_event_queue_destroy(pBridge->pQueue);
    xrtFree(pBridge);
}

XLLM_API void xllm_memory_watcher_bridge_clear(
    xllm_memory_watcher_bridge *pBridge
)
{
    if ( !pBridge ) {
        return;
    }

    xllm_memory_file_event_queue_clear(pBridge->pQueue);
}

XLLM_API size_t xllm_memory_watcher_bridge_pending_count(
    const xllm_memory_watcher_bridge *pBridge
)
{
    if ( !pBridge ) {
        return 0u;
    }

    return xllm_memory_file_event_queue_count(pBridge->pQueue);
}

XLLM_API int xllm_memory_watcher_bridge_compact_pending(
    xllm_memory_watcher_bridge *pBridge,
    xllm_error *pError
)
{
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge compact requires bridge");
        return XRT_NET_ERROR;
    }

    return xllm_memory_file_event_queue_compact(pBridge->pQueue, pError);
}

XLLM_API int xllm_memory_watcher_bridge_push(
    xllm_memory_watcher_bridge *pBridge,
    const xllm_memory_file_event *pEvent,
    xllm_error *pError
)
{
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge push requires bridge");
        return XRT_NET_ERROR;
    }

    return xllm_memory_file_event_queue_push(pBridge->pQueue, pEvent, pError);
}

XLLM_API int xllm_memory_watcher_bridge_push_created(
    xllm_memory_watcher_bridge *pBridge,
    const char *sPath,
    xllm_error *pError
)
{
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge push created requires bridge");
        return XRT_NET_ERROR;
    }

    return xllm_memory_file_event_queue_push_created(pBridge->pQueue, sPath, pError);
}

XLLM_API int xllm_memory_watcher_bridge_push_updated(
    xllm_memory_watcher_bridge *pBridge,
    const char *sPath,
    xllm_error *pError
)
{
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge push updated requires bridge");
        return XRT_NET_ERROR;
    }

    return xllm_memory_file_event_queue_push_updated(pBridge->pQueue, sPath, pError);
}

XLLM_API int xllm_memory_watcher_bridge_push_deleted(
    xllm_memory_watcher_bridge *pBridge,
    const char *sPath,
    xllm_error *pError
)
{
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge push deleted requires bridge");
        return XRT_NET_ERROR;
    }

    return xllm_memory_file_event_queue_push_deleted(pBridge->pQueue, sPath, pError);
}

XLLM_API int xllm_memory_watcher_bridge_push_renamed(
    xllm_memory_watcher_bridge *pBridge,
    const char *sPreviousPath,
    const char *sPath,
    xllm_error *pError
)
{
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge push renamed requires bridge");
        return XRT_NET_ERROR;
    }

    return xllm_memory_file_event_queue_push_renamed(pBridge->pQueue, sPreviousPath, sPath, pError);
}

XLLM_API int xllm_memory_watcher_bridge_flush(
    xllm_memory_watcher_bridge *pBridge,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge flush requires bridge");
        return XRT_NET_ERROR;
    }

    return xllm_memory_file_event_queue_drain(
        pBridge->pMemory,
        pBridge->pQueue,
        &pBridge->tDrainOptions,
        pResult,
        pError
    );
}

XLLM_API int xllm_memory_watcher_bridge_flush_max(
    xllm_memory_watcher_bridge *pBridge,
    size_t iMaxItems,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    xllm_memory_file_event_queue_drain_options tDrainOptions;

    if ( !pBridge ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher bridge flush max requires bridge");
        return XRT_NET_ERROR;
    }

    tDrainOptions = pBridge->tDrainOptions;
    tDrainOptions.iMaxItems = iMaxItems;
    return xllm_memory_file_event_queue_drain(
        pBridge->pMemory,
        pBridge->pQueue,
        &tDrainOptions,
        pResult,
        pError
    );
}

XLLM_API int xllm_memory_watcher_pump_create(
    xllm_memory *pMemory,
    const xllm_memory_watcher_pump_options *pOptions,
    xllm_memory_watcher_pump **ppPump,
    xllm_error *pError
)
{
    xllm_memory_watcher_pump_options tDefaultOptions;
    const xllm_memory_watcher_pump_options *pUseOptions = pOptions;
    xllm_memory_watcher_pump *pPump;
    int iStatus;

    if ( !pMemory || !ppPump ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher pump create requires memory handle and output");
        return XRT_NET_ERROR;
    }

    *ppPump = NULL;
    if ( !pUseOptions ) {
        xllm_memory_watcher_pump_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    pPump = (xllm_memory_watcher_pump *)xrtCalloc(1u, sizeof(*pPump));
    if ( !pPump ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory watcher pump");
        return XRT_NET_ERROR;
    }

    iStatus = xllm_memory_watcher_bridge_create(
        pMemory,
        &pUseOptions->tBridgeOptions,
        &pPump->pBridge,
        pError
    );
    if ( iStatus != XRT_NET_OK ) {
        xrtFree(pPump);
        return iStatus;
    }

    pPump->iAutoFlushThreshold = pUseOptions->iAutoFlushThreshold;
    *ppPump = pPump;
    return XRT_NET_OK;
}

XLLM_API void xllm_memory_watcher_pump_destroy(
    xllm_memory_watcher_pump *pPump
)
{
    if ( !pPump ) {
        return;
    }

    xllm_memory_watcher_bridge_destroy(pPump->pBridge);
    xrtFree(pPump);
}

XLLM_API void xllm_memory_watcher_pump_clear(
    xllm_memory_watcher_pump *pPump
)
{
    if ( !pPump ) {
        return;
    }

    xllm_memory_watcher_bridge_clear(pPump->pBridge);
}

XLLM_API size_t xllm_memory_watcher_pump_pending_count(
    const xllm_memory_watcher_pump *pPump
)
{
    if ( !pPump ) {
        return 0u;
    }

    return xllm_memory_watcher_bridge_pending_count(pPump->pBridge);
}

XLLM_API int xllm_memory_watcher_pump_compact_pending(
    xllm_memory_watcher_pump *pPump,
    xllm_error *pError
)
{
    if ( !pPump ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher pump compact requires pump");
        return XRT_NET_ERROR;
    }

    return xllm_memory_watcher_bridge_compact_pending(pPump->pBridge, pError);
}

static int xllm__memory_watcher_pump_maybe_flush(
    xllm_memory_watcher_pump *pPump,
    bool *pbFlushed,
    xllm_memory_change_set *pAutoFlushResult,
    xllm_error *pError
)
{
    bool bShouldFlush;
    xllm_memory_change_set tTempChanges;

    if ( pbFlushed ) {
        *pbFlushed = false;
    }
    if ( pAutoFlushResult ) {
        xllm_memory_change_set_reset(pAutoFlushResult);
    }
    if ( !pPump ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher pump requires pump");
        return XRT_NET_ERROR;
    }

    bShouldFlush = (pPump->iAutoFlushThreshold > 0u) &&
                   (xllm_memory_watcher_bridge_pending_count(pPump->pBridge) >= pPump->iAutoFlushThreshold);
    if ( !bShouldFlush ) {
        return XRT_NET_OK;
    }

    if ( pbFlushed ) {
        *pbFlushed = true;
    }
    if ( pAutoFlushResult ) {
        return xllm_memory_watcher_bridge_flush(pPump->pBridge, pAutoFlushResult, pError);
    }
    xllm_memory_change_set_init(&tTempChanges);
    if ( xllm_memory_watcher_bridge_flush(pPump->pBridge, &tTempChanges, pError) != XRT_NET_OK ) {
        xllm_memory_change_set_reset(&tTempChanges);
        return XRT_NET_ERROR;
    }
    xllm_memory_change_set_reset(&tTempChanges);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_watcher_pump_push(
    xllm_memory_watcher_pump *pPump,
    const xllm_memory_file_event *pEvent,
    bool *pbFlushed,
    xllm_memory_change_set *pAutoFlushResult,
    xllm_error *pError
)
{
    int iStatus;

    if ( !pPump ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher pump push requires pump");
        return XRT_NET_ERROR;
    }
    if ( pAutoFlushResult ) {
        xllm_memory_change_set_reset(pAutoFlushResult);
    }
    if ( pbFlushed ) {
        *pbFlushed = false;
    }

    iStatus = xllm_memory_watcher_bridge_push(pPump->pBridge, pEvent, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }
    return xllm__memory_watcher_pump_maybe_flush(pPump, pbFlushed, pAutoFlushResult, pError);
}

XLLM_API int xllm_memory_watcher_pump_push_created(
    xllm_memory_watcher_pump *pPump,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pAutoFlushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_CREATED;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_pump_push(pPump, &tEvent, pbFlushed, pAutoFlushResult, pError);
}

XLLM_API int xllm_memory_watcher_pump_push_updated(
    xllm_memory_watcher_pump *pPump,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pAutoFlushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_UPDATED;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_pump_push(pPump, &tEvent, pbFlushed, pAutoFlushResult, pError);
}

XLLM_API int xllm_memory_watcher_pump_push_deleted(
    xllm_memory_watcher_pump *pPump,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pAutoFlushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_DELETED;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_pump_push(pPump, &tEvent, pbFlushed, pAutoFlushResult, pError);
}

XLLM_API int xllm_memory_watcher_pump_push_renamed(
    xllm_memory_watcher_pump *pPump,
    const char *sPreviousPath,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pAutoFlushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_RENAMED;
    tEvent.sPreviousPath = sPreviousPath;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_pump_push(pPump, &tEvent, pbFlushed, pAutoFlushResult, pError);
}

XLLM_API int xllm_memory_watcher_pump_flush(
    xllm_memory_watcher_pump *pPump,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    if ( !pPump ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher pump flush requires pump");
        return XRT_NET_ERROR;
    }

    return xllm_memory_watcher_bridge_flush(pPump->pBridge, pResult, pError);
}

XLLM_API int xllm_memory_watcher_pump_flush_max(
    xllm_memory_watcher_pump *pPump,
    size_t iMaxItems,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    if ( !pPump ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher pump flush max requires pump");
        return XRT_NET_ERROR;
    }

    return xllm_memory_watcher_bridge_flush_max(pPump->pBridge, iMaxItems, pResult, pError);
}

static void xllm__memory_watcher_worker_after_flush(
    xllm_memory_watcher_worker *pWorker
)
{
    if ( !pWorker ) {
        return;
    }

    if ( xllm_memory_watcher_pump_pending_count(pWorker->pPump) > 0u ) {
        pWorker->uLastActivityAtMs = 0u;
    } else {
        pWorker->uLastActivityAtMs = 0u;
    }
}

static void xllm__memory_watcher_worker_after_push(
    xllm_memory_watcher_worker *pWorker
)
{
    if ( !pWorker ) {
        return;
    }

    if ( xllm_memory_watcher_pump_pending_count(pWorker->pPump) > 0u ) {
        pWorker->uLastActivityAtMs = xllm__memory_now_ms();
    } else {
        pWorker->uLastActivityAtMs = 0u;
    }
}

static void xllm__memory_watcher_worker_get_timing(
    const xllm_memory_watcher_worker *pWorker,
    uint32 *puElapsedMs,
    uint32 *puWaitMsRemaining
)
{
    uint64 uNowMs;
    uint64 uElapsedMs = 0u;
    uint64 uWaitMsRemaining = 0u;

    if ( puElapsedMs ) {
        *puElapsedMs = 0u;
    }
    if ( puWaitMsRemaining ) {
        *puWaitMsRemaining = 0u;
    }
    if ( !pWorker ||
         pWorker->uDebounceMs == 0u ||
         pWorker->uLastActivityAtMs == 0u ||
         xllm_memory_watcher_pump_pending_count(pWorker->pPump) == 0u ) {
        return;
    }

    uNowMs = xllm__memory_now_ms();
    if ( uNowMs > pWorker->uLastActivityAtMs ) {
        uElapsedMs = uNowMs - pWorker->uLastActivityAtMs;
    }
    if ( uElapsedMs < (uint64)pWorker->uDebounceMs ) {
        uWaitMsRemaining = (uint64)pWorker->uDebounceMs - uElapsedMs;
    }

    if ( puElapsedMs ) {
        *puElapsedMs = (uint32)((uElapsedMs > 0xffffffffu) ? 0xffffffffu : uElapsedMs);
    }
    if ( puWaitMsRemaining ) {
        *puWaitMsRemaining = (uint32)((uWaitMsRemaining > 0xffffffffu) ? 0xffffffffu : uWaitMsRemaining);
    }
}

XLLM_API int xllm_memory_watcher_worker_create(
    xllm_memory *pMemory,
    const xllm_memory_watcher_worker_options *pOptions,
    xllm_memory_watcher_worker **ppWorker,
    xllm_error *pError
)
{
    xllm_memory_watcher_worker_options tDefaultOptions;
    const xllm_memory_watcher_worker_options *pUseOptions = pOptions;
    xllm_memory_watcher_worker *pWorker;
    int iStatus;

    if ( !pMemory || !ppWorker ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker create requires memory handle and output");
        return XRT_NET_ERROR;
    }

    *ppWorker = NULL;
    if ( !pUseOptions ) {
        xllm_memory_watcher_worker_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    pWorker = (xllm_memory_watcher_worker *)xrtCalloc(1u, sizeof(*pWorker));
    if ( !pWorker ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory watcher worker");
        return XRT_NET_ERROR;
    }

    iStatus = xllm_memory_watcher_pump_create(pMemory, &pUseOptions->tPumpOptions, &pWorker->pPump, pError);
    if ( iStatus != XRT_NET_OK ) {
        xrtFree(pWorker);
        return iStatus;
    }

    pWorker->uDebounceMs = pUseOptions->uDebounceMs;
    pWorker->iDefaultMaxItems = pUseOptions->iDefaultMaxItems;
    pWorker->uLastActivityAtMs = 0u;
    *ppWorker = pWorker;
    return XRT_NET_OK;
}

XLLM_API void xllm_memory_watcher_worker_destroy(
    xllm_memory_watcher_worker *pWorker
)
{
    if ( !pWorker ) {
        return;
    }

    xllm_memory_watcher_pump_destroy(pWorker->pPump);
    xrtFree(pWorker);
}

XLLM_API void xllm_memory_watcher_worker_clear(
    xllm_memory_watcher_worker *pWorker
)
{
    if ( !pWorker ) {
        return;
    }

    xllm_memory_watcher_pump_clear(pWorker->pPump);
    pWorker->uLastActivityAtMs = 0u;
}

XLLM_API size_t xllm_memory_watcher_worker_pending_count(
    const xllm_memory_watcher_worker *pWorker
)
{
    if ( !pWorker ) {
        return 0u;
    }

    return xllm_memory_watcher_pump_pending_count(pWorker->pPump);
}

XLLM_API int xllm_memory_watcher_worker_compact_pending(
    xllm_memory_watcher_worker *pWorker,
    xllm_error *pError
)
{
    if ( !pWorker ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker compact requires worker");
        return XRT_NET_ERROR;
    }

    return xllm_memory_watcher_pump_compact_pending(pWorker->pPump, pError);
}

XLLM_API int xllm_memory_watcher_worker_get_state(
    const xllm_memory_watcher_worker *pWorker,
    xllm_memory_watcher_worker_state *pState,
    xllm_error *pError
)
{
    uint32 uElapsedMs = 0u;
    uint32 uWaitMsRemaining = 0u;

    if ( !pWorker || !pState ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker state requires worker and output");
        return XRT_NET_ERROR;
    }

    xllm_memory_watcher_worker_state_init(pState);
    pState->iPendingCount = xllm_memory_watcher_pump_pending_count(pWorker->pPump);
    pState->uDebounceMs = pWorker->uDebounceMs;
    xllm__memory_watcher_worker_get_timing(pWorker, &uElapsedMs, &uWaitMsRemaining);
    pState->uElapsedSinceActivityMs = uElapsedMs;
    pState->uWaitMsRemaining = uWaitMsRemaining;
    pState->bBlockedByDebounce = (pState->iPendingCount > 0u && uWaitMsRemaining > 0u);
    pState->bReady = (pState->iPendingCount > 0u && !pState->bBlockedByDebounce);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_watcher_worker_push(
    xllm_memory_watcher_worker *pWorker,
    const xllm_memory_file_event *pEvent,
    bool *pbFlushed,
    xllm_memory_change_set *pPushResult,
    xllm_error *pError
)
{
    int iStatus;

    if ( !pWorker ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker push requires worker");
        return XRT_NET_ERROR;
    }

    iStatus = xllm_memory_watcher_pump_push(pWorker->pPump, pEvent, pbFlushed, pPushResult, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    if ( pbFlushed && *pbFlushed ) {
        xllm__memory_watcher_worker_after_flush(pWorker);
    } else {
        xllm__memory_watcher_worker_after_push(pWorker);
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_watcher_worker_push_created(
    xllm_memory_watcher_worker *pWorker,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pPushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_CREATED;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_worker_push(pWorker, &tEvent, pbFlushed, pPushResult, pError);
}

XLLM_API int xllm_memory_watcher_worker_push_updated(
    xllm_memory_watcher_worker *pWorker,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pPushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_UPDATED;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_worker_push(pWorker, &tEvent, pbFlushed, pPushResult, pError);
}

XLLM_API int xllm_memory_watcher_worker_push_deleted(
    xllm_memory_watcher_worker *pWorker,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pPushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_DELETED;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_worker_push(pWorker, &tEvent, pbFlushed, pPushResult, pError);
}

XLLM_API int xllm_memory_watcher_worker_push_renamed(
    xllm_memory_watcher_worker *pWorker,
    const char *sPreviousPath,
    const char *sPath,
    bool *pbFlushed,
    xllm_memory_change_set *pPushResult,
    xllm_error *pError
)
{
    xllm_memory_file_event tEvent;

    xllm_memory_sync_file_event_init(&tEvent);
    tEvent.eKind = XLLM_MEMORY_FILE_EVENT_RENAMED;
    tEvent.sPreviousPath = sPreviousPath;
    tEvent.sPath = sPath;
    return xllm_memory_watcher_worker_push(pWorker, &tEvent, pbFlushed, pPushResult, pError);
}

XLLM_API int xllm_memory_watcher_worker_poll_max(
    xllm_memory_watcher_worker *pWorker,
    size_t iMaxItems,
    bool *pbFlushed,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    uint32 uWaitMsRemaining;
    int iStatus;

    if ( pbFlushed ) {
        *pbFlushed = false;
    }
    if ( !pWorker || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker poll requires worker and output");
        return XRT_NET_ERROR;
    }

    xllm_memory_change_set_reset(pResult);
    if ( xllm_memory_watcher_pump_pending_count(pWorker->pPump) == 0u ) {
        pWorker->uLastActivityAtMs = 0u;
        return XRT_NET_OK;
    }

    xllm__memory_watcher_worker_get_timing(pWorker, NULL, &uWaitMsRemaining);
    if ( uWaitMsRemaining > 0u ) {
        return XRT_NET_OK;
    }

    if ( iMaxItems > 0u ) {
        iStatus = xllm_memory_watcher_pump_flush_max(pWorker->pPump, iMaxItems, pResult, pError);
    } else {
        iStatus = xllm_memory_watcher_pump_flush(pWorker->pPump, pResult, pError);
    }
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    if ( pbFlushed ) {
        *pbFlushed = (pResult->iChangeCount > 0u);
    }
    xllm__memory_watcher_worker_after_flush(pWorker);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_watcher_worker_poll(
    xllm_memory_watcher_worker *pWorker,
    bool *pbFlushed,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    size_t iMaxItems = 0u;

    if ( pWorker ) {
        iMaxItems = pWorker->iDefaultMaxItems;
    }
    return xllm_memory_watcher_worker_poll_max(pWorker, iMaxItems, pbFlushed, pResult, pError);
}

XLLM_API int xllm_memory_watcher_worker_flush(
    xllm_memory_watcher_worker *pWorker,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    return xllm_memory_watcher_worker_flush_max(pWorker, 0u, pResult, pError);
}

XLLM_API int xllm_memory_watcher_worker_flush_max(
    xllm_memory_watcher_worker *pWorker,
    size_t iMaxItems,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    int iStatus;

    if ( !pWorker || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker flush requires worker and output");
        return XRT_NET_ERROR;
    }

    xllm_memory_change_set_reset(pResult);
    if ( iMaxItems > 0u ) {
        iStatus = xllm_memory_watcher_pump_flush_max(pWorker->pPump, iMaxItems, pResult, pError);
    } else {
        iStatus = xllm_memory_watcher_pump_flush(pWorker->pPump, pResult, pError);
    }
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    xllm__memory_watcher_worker_after_flush(pWorker);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_watcher_worker_run_ready(
    xllm_memory_watcher_worker *pWorker,
    const xllm_memory_watcher_worker_run_options *pOptions,
    xllm_memory_watcher_worker_batch_fn fnOnBatch,
    void *pBatchCtx,
    xllm_memory_watcher_worker_run_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_watcher_worker_run_options tDefaultOptions;
    const xllm_memory_watcher_worker_run_options *pUseOptions = pOptions;
    xllm_memory_change_set tBatchChanges;
    bool bFlushed = false;
    int iStatus;

    if ( !pWorker || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker run ready requires worker and output");
        return XRT_NET_ERROR;
    }

    xllm_memory_watcher_worker_run_result_init(pResult);
    if ( !pUseOptions ) {
        xllm_memory_watcher_worker_run_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    xllm_memory_change_set_init(&tBatchChanges);
    while ( xllm_memory_watcher_worker_pending_count(pWorker) > 0u ) {
        if ( pUseOptions->iMaxBatches > 0u && pResult->iBatchCount >= pUseOptions->iMaxBatches ) {
            break;
        }

        iStatus = xllm_memory_watcher_worker_poll_max(
            pWorker,
            pUseOptions->iMaxItemsPerBatch,
            &bFlushed,
            &tBatchChanges,
            pError
        );
        if ( iStatus != XRT_NET_OK ) {
            xllm_memory_change_set_reset(&tBatchChanges);
            pResult->iPendingCount = xllm_memory_watcher_worker_pending_count(pWorker);
            return iStatus;
        }

        if ( !bFlushed ) {
            pResult->bBlockedByDebounce = true;
            break;
        }

        pResult->iBatchCount += 1u;
        pResult->iChangeCount += tBatchChanges.iChangeCount;

        if ( fnOnBatch ) {
            iStatus = fnOnBatch(pBatchCtx, &tBatchChanges, pError);
            if ( iStatus != XRT_NET_OK ) {
                xllm_memory_change_set_reset(&tBatchChanges);
                pResult->iPendingCount = xllm_memory_watcher_worker_pending_count(pWorker);
                return iStatus;
            }
        }

        xllm_memory_change_set_reset(&tBatchChanges);
    }

    xllm_memory_change_set_reset(&tBatchChanges);
    pResult->iPendingCount = xllm_memory_watcher_worker_pending_count(pWorker);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_watcher_worker_run_loop(
    xllm_memory_watcher_worker *pWorker,
    const xllm_memory_watcher_worker_loop_options *pOptions,
    xllm_memory_watcher_worker_batch_fn fnOnBatch,
    void *pBatchCtx,
    xllm_memory_watcher_worker_loop_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_watcher_worker_loop_options tDefaultOptions;
    const xllm_memory_watcher_worker_loop_options *pUseOptions = pOptions;
    xllm_memory_watcher_worker_run_result tStepResult;
    xllm_memory_change_set tForcedChanges;
    uint32 uWaitMsRemaining;
    uint32 uSleepMs;
    uint32 uStepSleepMs;
    int iStatus;

    if ( !pWorker || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory watcher worker run loop requires worker and output");
        return XRT_NET_ERROR;
    }

    xllm_memory_watcher_worker_loop_result_init(pResult);
    if ( !pUseOptions ) {
        xllm_memory_watcher_worker_loop_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    uSleepMs = pUseOptions->uSleepMs;

    xllm_memory_watcher_worker_run_result_init(&tStepResult);
    xllm_memory_change_set_init(&tForcedChanges);
    while ( xllm_memory_watcher_worker_pending_count(pWorker) > 0u ) {
        xllm_memory_watcher_worker_run_result_init(&tStepResult);
        iStatus = xllm_memory_watcher_worker_run_ready(
            pWorker,
            &pUseOptions->tRunOptions,
            fnOnBatch,
            pBatchCtx,
            &tStepResult,
            pError
        );
        if ( iStatus != XRT_NET_OK ) {
            xllm_memory_change_set_reset(&tForcedChanges);
            pResult->iPendingCount = xllm_memory_watcher_worker_pending_count(pWorker);
            return iStatus;
        }

        pResult->uLoopCount += 1u;
        pResult->iBatchCount += tStepResult.iBatchCount;
        pResult->iChangeCount += tStepResult.iChangeCount;
        pResult->iPendingCount = tStepResult.iPendingCount;

        if ( tStepResult.iPendingCount == 0u ) {
            break;
        }

        if ( tStepResult.bBlockedByDebounce ) {
            if ( pUseOptions->uMaxWaitMs > 0u && pResult->uWaitedMs >= pUseOptions->uMaxWaitMs ) {
                pResult->bBlockedByDebounce = true;
                pResult->bTimedOut = true;
                break;
            }
            if ( uSleepMs == 0u ) {
                xllm__memory_watcher_worker_get_timing(pWorker, NULL, &uWaitMsRemaining);
                if ( uWaitMsRemaining == 0u ) {
                    pResult->bBlockedByDebounce = true;
                    break;
                }
                uStepSleepMs = uWaitMsRemaining;
            } else {
                uStepSleepMs = uSleepMs;
            }
            if ( pUseOptions->uMaxWaitMs > 0u ) {
                if ( pResult->uWaitedMs >= pUseOptions->uMaxWaitMs ) {
                    pResult->bBlockedByDebounce = true;
                    pResult->bTimedOut = true;
                    break;
                }
                if ( uStepSleepMs > (pUseOptions->uMaxWaitMs - pResult->uWaitedMs) ) {
                    uStepSleepMs = pUseOptions->uMaxWaitMs - pResult->uWaitedMs;
                }
                if ( uStepSleepMs == 0u ) {
                    pResult->bBlockedByDebounce = true;
                    pResult->bTimedOut = true;
                    break;
                }
            }
            xrtSleep(uStepSleepMs);
            pResult->uWaitedMs += uStepSleepMs;
            continue;
        }

        if ( pUseOptions->tRunOptions.iMaxBatches > 0u && tStepResult.iPendingCount > 0u ) {
            pResult->bStoppedByBatchLimit = true;
            break;
        }
    }

    if ( xllm_memory_watcher_worker_pending_count(pWorker) > 0u &&
         pUseOptions->bForceFlushOnTimeout &&
         pResult->bBlockedByDebounce &&
         pUseOptions->uMaxWaitMs > 0u &&
         pResult->uWaitedMs >= pUseOptions->uMaxWaitMs ) {
        xllm_memory_change_set_reset(&tForcedChanges);
        iStatus = xllm_memory_watcher_worker_flush_max(
            pWorker,
            pUseOptions->tRunOptions.iMaxItemsPerBatch,
            &tForcedChanges,
            pError
        );
        if ( iStatus != XRT_NET_OK ) {
            xllm_memory_change_set_reset(&tForcedChanges);
            pResult->iPendingCount = xllm_memory_watcher_worker_pending_count(pWorker);
            return iStatus;
        }
        if ( tForcedChanges.iChangeCount > 0u ) {
            pResult->iBatchCount += 1u;
            pResult->iChangeCount += tForcedChanges.iChangeCount;
            if ( fnOnBatch ) {
                iStatus = fnOnBatch(pBatchCtx, &tForcedChanges, pError);
                if ( iStatus != XRT_NET_OK ) {
                    xllm_memory_change_set_reset(&tForcedChanges);
                    pResult->iPendingCount = xllm_memory_watcher_worker_pending_count(pWorker);
                    return iStatus;
                }
            }
        }
        xllm_memory_change_set_reset(&tForcedChanges);
    }

    xllm_memory_change_set_reset(&tForcedChanges);
    pResult->iPendingCount = xllm_memory_watcher_worker_pending_count(pWorker);
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_make_change_set_from_ingest(
    const xllm_memory_ingest_directory_result *pIngest,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    size_t i;

    if ( !pIngest || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory change set requires ingest result and output");
        return XRT_NET_ERROR;
    }

    xllm_memory_change_set_reset(pResult);

    for ( i = 0u; i < pIngest->iCreatedDetailCount; ++i ) {
        if ( xllm__memory_append_change_record(&pResult->pChanges,
                                               &pResult->iChangeCount,
                                               XLLM_MEMORY_CHANGE_CREATED,
                                               &pIngest->pCreatedRecords[i]) != XRT_NET_OK ) {
            xllm_memory_change_set_reset(pResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build created change set entries");
            return XRT_NET_ERROR;
        }
    }
    for ( i = 0u; i < pIngest->iUpdatedDetailCount; ++i ) {
        if ( xllm__memory_append_change_record(&pResult->pChanges,
                                               &pResult->iChangeCount,
                                               XLLM_MEMORY_CHANGE_UPDATED,
                                               &pIngest->pUpdatedRecords[i]) != XRT_NET_OK ) {
            xllm_memory_change_set_reset(pResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build updated change set entries");
            return XRT_NET_ERROR;
        }
    }
    for ( i = 0u; i < pIngest->iSkippedDetailCount; ++i ) {
        if ( xllm__memory_append_change_skipped(&pResult->pChanges,
                                                &pResult->iChangeCount,
                                                &pIngest->pSkippedFiles[i]) != XRT_NET_OK ) {
            xllm_memory_change_set_reset(pResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build skipped change set entries");
            return XRT_NET_ERROR;
        }
    }
    for ( i = 0u; i < pIngest->iFailedDetailCount; ++i ) {
        if ( xllm__memory_append_change_failed(&pResult->pChanges,
                                               &pResult->iChangeCount,
                                               &pIngest->pFailedFiles[i]) != XRT_NET_OK ) {
            xllm_memory_change_set_reset(pResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build failed change set entries");
            return XRT_NET_ERROR;
        }
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_memory_make_change_set_from_sync(
    const xllm_memory_sync_workspace_result *pSync,
    xllm_memory_change_set *pResult,
    xllm_error *pError
)
{
    size_t i;
    int iStatus;

    if ( !pSync || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory change set requires sync result and output");
        return XRT_NET_ERROR;
    }

    iStatus = xllm_memory_make_change_set_from_ingest(&pSync->tIngest, pResult, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    for ( i = 0u; i < pSync->iRemovedDetailCount; ++i ) {
        if ( xllm__memory_append_change_record(&pResult->pChanges,
                                               &pResult->iChangeCount,
                                               XLLM_MEMORY_CHANGE_REMOVED,
                                               &pSync->pRemovedRecords[i]) != XRT_NET_OK ) {
            xllm_memory_change_set_reset(pResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to build removed change set entries");
            return XRT_NET_ERROR;
        }
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_memory_remove(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId,
    xllm_error *pError
)
{
    size_t i;

    if ( !pMemory || !sRecordId || !sRecordId[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory remove requires record_id");
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        bool bScopeMatches = (eScope == XLLM_MEMORY_SCOPE_ANY) || (pMemory->pRecords[i].eScope == eScope);
        if ( bScopeMatches && strcmp(pMemory->pRecords[i].sRecordId, sRecordId) == 0 ) {
            if ( xllm__memory_remove_record_at_locked(
                    pMemory,
                    i,
                    pError,
                    "failed to remove memory record from sqlite"
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pMemory->pMutex);
                return XRT_NET_ERROR;
            }
            xrtMutexUnlock(pMemory->pMutex);
            return XRT_NET_OK;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);

    xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory record not found");
    return XRT_NET_ERROR;
}

XLLM_API int xllm_memory_remove_by_source_uri(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sSourceUri,
    uint32 *puRemovedCount,
    xllm_error *pError
)
{
    uint32 uRemovedCount = 0u;
    size_t i = 0u;

    if ( puRemovedCount ) {
        *puRemovedCount = 0u;
    }
    if ( !pMemory || !sSourceUri || !sSourceUri[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory remove by source_uri requires source_uri");
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pMemory->pMutex);
    while ( i < pMemory->iRecordCount ) {
        bool bScopeMatches = (eScope == XLLM_MEMORY_SCOPE_ANY) || (pMemory->pRecords[i].eScope == eScope);
        bool bSourceUriMatches = pMemory->pRecords[i].sSourceUri && strcmp(pMemory->pRecords[i].sSourceUri, sSourceUri) == 0;

        if ( bScopeMatches && bSourceUriMatches ) {
            if ( xllm__memory_remove_record_at_locked(
                    pMemory,
                    i,
                    pError,
                    "failed to remove memory record from sqlite"
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pMemory->pMutex);
                return XRT_NET_ERROR;
            }
            ++uRemovedCount;
            continue;
        }
        ++i;
    }
    xrtMutexUnlock(pMemory->pMutex);
    if ( puRemovedCount ) {
        *puRemovedCount = uRemovedCount;
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_remove_by_metadata(
    xllm_memory *pMemory,
    const xllm_memory_remove_by_metadata_options *pOptions,
    uint32 *puRemovedCount,
    xllm_error *pError
)
{
    xllm_memory_remove_by_metadata_options tDefaultOptions;
    const xllm_memory_remove_by_metadata_options *pUseOptions = pOptions;
    uint32 uRemovedCount = 0u;
    size_t i = 0u;

    if ( puRemovedCount ) {
        *puRemovedCount = 0u;
    }
    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory remove by metadata requires memory handle");
        return XRT_NET_ERROR;
    }
    if ( !pUseOptions ) {
        xllm_memory_remove_by_metadata_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sMetadataKey || !pUseOptions->sMetadataKey[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory remove by metadata requires metadata_key");
        return XRT_NET_ERROR;
    }
    if ( pUseOptions->eScope != XLLM_MEMORY_SCOPE_ANY &&
         pUseOptions->eScope != XLLM_MEMORY_SCOPE_MEMORY &&
         pUseOptions->eScope != XLLM_MEMORY_SCOPE_KNOWLEDGE ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory remove by metadata scope must be any, memory, or knowledge");
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pMemory->pMutex);
    while ( i < pMemory->iRecordCount ) {
        bool bScopeMatches =
            (pUseOptions->eScope == XLLM_MEMORY_SCOPE_ANY) ||
            (pMemory->pRecords[i].eScope == pUseOptions->eScope);
        if ( bScopeMatches &&
             xllm__memory_metadata_matches(
                 pMemory->pRecords[i].tMetadata,
                 pUseOptions->sMetadataKey,
                 pUseOptions->sMetadataValue
             ) ) {
            if ( xllm__memory_remove_record_at_locked(
                    pMemory,
                    i,
                    pError,
                    "failed to remove memory record from sqlite"
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pMemory->pMutex);
                return XRT_NET_ERROR;
            }
            ++uRemovedCount;
            continue;
        }
        ++i;
    }
    xrtMutexUnlock(pMemory->pMutex);

    if ( puRemovedCount ) {
        *puRemovedCount = uRemovedCount;
    }
    return XRT_NET_OK;
}

static int64 xllm__memory_metadata_updated_at(xvalue tMetadata)
{
    if ( !tMetadata || xvoType(tMetadata) != XVO_DT_TABLE ) {
        return 0;
    }

    return xvoTableGetInt(tMetadata, (str)XLLM__MEMORY_METADATA_KEY_UPDATED_AT_UNIX, 0u);
}

static int xllm__memory_nullable_cstr_cmp(const char *sLeft, const char *sRight)
{
    if ( sLeft && sRight ) {
        return strcmp(sLeft, sRight);
    }
    if ( sLeft ) {
        return 1;
    }
    if ( sRight ) {
        return -1;
    }
    return 0;
}

typedef struct {
    size_t iIndex;
    int64 iPriority;
    int64 iUpdatedAtUnix;
    size_t iTextLength;
    size_t iChunkCount;
    const char *sSourceUri;
    const char *sRecordId;
} xllm__memory_record_sort_entry;

static int xllm__memory_record_sort_entry_compare_updated_desc(
    const void *pLeftVoid,
    const void *pRightVoid
)
{
    const xllm__memory_record_sort_entry *pLeft = (const xllm__memory_record_sort_entry *)pLeftVoid;
    const xllm__memory_record_sort_entry *pRight = (const xllm__memory_record_sort_entry *)pRightVoid;
    int iCmp;

    if ( pLeft && pRight ) {
        if ( pLeft->iUpdatedAtUnix > pRight->iUpdatedAtUnix ) {
            return -1;
        }
        if ( pLeft->iUpdatedAtUnix < pRight->iUpdatedAtUnix ) {
            return 1;
        }
    }

    iCmp = xllm__memory_nullable_cstr_cmp(pLeft ? pLeft->sSourceUri : NULL, pRight ? pRight->sSourceUri : NULL);
    if ( iCmp != 0 ) {
        return iCmp;
    }
    return xllm__memory_nullable_cstr_cmp(pLeft ? pLeft->sRecordId : NULL, pRight ? pRight->sRecordId : NULL);
}

static int xllm__memory_record_sort_entry_compare_priority_updated_desc(
    const void *pLeftVoid,
    const void *pRightVoid
)
{
    const xllm__memory_record_sort_entry *pLeft = (const xllm__memory_record_sort_entry *)pLeftVoid;
    const xllm__memory_record_sort_entry *pRight = (const xllm__memory_record_sort_entry *)pRightVoid;

    if ( pLeft && pRight ) {
        if ( pLeft->iPriority > pRight->iPriority ) {
            return -1;
        }
        if ( pLeft->iPriority < pRight->iPriority ) {
            return 1;
        }
    }
    return xllm__memory_record_sort_entry_compare_updated_desc(pLeftVoid, pRightVoid);
}

static int xllm__memory_record_sort_entry_compare_index_desc(
    const void *pLeftVoid,
    const void *pRightVoid
)
{
    const xllm__memory_record_sort_entry *pLeft = (const xllm__memory_record_sort_entry *)pLeftVoid;
    const xllm__memory_record_sort_entry *pRight = (const xllm__memory_record_sort_entry *)pRightVoid;

    if ( pLeft && pRight ) {
        if ( pLeft->iIndex > pRight->iIndex ) {
            return -1;
        }
        if ( pLeft->iIndex < pRight->iIndex ) {
            return 1;
        }
    }
    return 0;
}

static int xllm__memory_record_info_compare_updated_desc(
    const void *pLeftVoid,
    const void *pRightVoid
)
{
    const xllm_memory_record_info *pLeft = (const xllm_memory_record_info *)pLeftVoid;
    const xllm_memory_record_info *pRight = (const xllm_memory_record_info *)pRightVoid;
    int64 iLeftUpdatedAt = xllm__memory_metadata_updated_at(pLeft ? pLeft->tMetadata : 0);
    int64 iRightUpdatedAt = xllm__memory_metadata_updated_at(pRight ? pRight->tMetadata : 0);
    int iCmp;

    if ( iLeftUpdatedAt > iRightUpdatedAt ) {
        return -1;
    }
    if ( iLeftUpdatedAt < iRightUpdatedAt ) {
        return 1;
    }

    iCmp = xllm__memory_nullable_cstr_cmp(pLeft ? pLeft->sSourceUri : NULL, pRight ? pRight->sSourceUri : NULL);
    if ( iCmp != 0 ) {
        return iCmp;
    }
    return xllm__memory_nullable_cstr_cmp(pLeft ? pLeft->sRecordId : NULL, pRight ? pRight->sRecordId : NULL);
}

static int xllm__memory_chunk_info_compare_updated_desc(
    const void *pLeftVoid,
    const void *pRightVoid
)
{
    const xllm_memory_chunk_info *pLeft = (const xllm_memory_chunk_info *)pLeftVoid;
    const xllm_memory_chunk_info *pRight = (const xllm_memory_chunk_info *)pRightVoid;
    int64 iLeftUpdatedAt = xllm__memory_metadata_updated_at(pLeft ? pLeft->tMetadata : 0);
    int64 iRightUpdatedAt = xllm__memory_metadata_updated_at(pRight ? pRight->tMetadata : 0);
    int iCmp;

    if ( iLeftUpdatedAt > iRightUpdatedAt ) {
        return -1;
    }
    if ( iLeftUpdatedAt < iRightUpdatedAt ) {
        return 1;
    }

    iCmp = xllm__memory_nullable_cstr_cmp(pLeft ? pLeft->sSourceUri : NULL, pRight ? pRight->sSourceUri : NULL);
    if ( iCmp != 0 ) {
        return iCmp;
    }
    if ( pLeft && pRight ) {
        if ( pLeft->uChunkIndex < pRight->uChunkIndex ) {
            return -1;
        }
        if ( pLeft->uChunkIndex > pRight->uChunkIndex ) {
            return 1;
        }
    }
    iCmp = xllm__memory_nullable_cstr_cmp(pLeft ? pLeft->sRecordId : NULL, pRight ? pRight->sRecordId : NULL);
    if ( iCmp != 0 ) {
        return iCmp;
    }
    return xllm__memory_nullable_cstr_cmp(pLeft ? pLeft->sChunkId : NULL, pRight ? pRight->sChunkId : NULL);
}

static int xllm__memory_record_info_trim_sorted_result(
    xllm_memory_record_list_result *pResult,
    size_t iOffset,
    size_t iLimit,
    xllm_error *pError
)
{
    xllm_memory_record_info *pTrimmed = NULL;
    size_t iSelectedCount = 0u;
    size_t i;

    if ( !pResult ) {
        return XRT_NET_ERROR;
    }
    if ( iOffset >= pResult->iRecordCount ) {
        xllm__memory_record_info_array_reset(pResult->pRecords, pResult->iRecordCount);
        pResult->pRecords = NULL;
        pResult->iRecordCount = 0u;
        return XRT_NET_OK;
    }

    iSelectedCount = pResult->iRecordCount - iOffset;
    if ( iSelectedCount > iLimit ) {
        iSelectedCount = iLimit;
    }
    pTrimmed = (xllm_memory_record_info *)xrtCalloc(iSelectedCount > 0u ? iSelectedCount : 1u, sizeof(*pTrimmed));
    if ( iSelectedCount > 0u && !pTrimmed ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate trimmed memory record list");
        return XRT_NET_ERROR;
    }
    for ( i = 0u; i < iSelectedCount; ++i ) {
        pTrimmed[i] = pResult->pRecords[iOffset + i];
        memset(&pResult->pRecords[iOffset + i], 0, sizeof(pResult->pRecords[iOffset + i]));
    }
    xllm__memory_record_info_array_reset(pResult->pRecords, pResult->iRecordCount);
    pResult->pRecords = pTrimmed;
    pResult->iRecordCount = iSelectedCount;
    return XRT_NET_OK;
}

static void xllm__memory_chunk_info_array_reset(
    xllm_memory_chunk_info *pInfos,
    size_t iInfoCount
)
{
    size_t i;

    if ( !pInfos ) {
        return;
    }
    for ( i = 0u; i < iInfoCount; ++i ) {
        xllm__memory_chunk_info_reset(&pInfos[i]);
    }
    xrtFree(pInfos);
}

static int xllm__memory_chunk_info_trim_sorted_result(
    xllm_memory_chunk_list_result *pResult,
    size_t iOffset,
    size_t iLimit,
    xllm_error *pError
)
{
    xllm_memory_chunk_info *pTrimmed = NULL;
    size_t iSelectedCount = 0u;
    size_t i;

    if ( !pResult ) {
        return XRT_NET_ERROR;
    }
    if ( iOffset >= pResult->iChunkCount ) {
        xllm__memory_chunk_info_array_reset(pResult->pChunks, pResult->iChunkCount);
        pResult->pChunks = NULL;
        pResult->iChunkCount = 0u;
        return XRT_NET_OK;
    }

    iSelectedCount = pResult->iChunkCount - iOffset;
    if ( iSelectedCount > iLimit ) {
        iSelectedCount = iLimit;
    }
    pTrimmed = (xllm_memory_chunk_info *)xrtCalloc(iSelectedCount > 0u ? iSelectedCount : 1u, sizeof(*pTrimmed));
    if ( iSelectedCount > 0u && !pTrimmed ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate trimmed memory chunk list");
        return XRT_NET_ERROR;
    }
    for ( i = 0u; i < iSelectedCount; ++i ) {
        pTrimmed[i] = pResult->pChunks[iOffset + i];
        memset(&pResult->pChunks[iOffset + i], 0, sizeof(pResult->pChunks[iOffset + i]));
    }
    xllm__memory_chunk_info_array_reset(pResult->pChunks, pResult->iChunkCount);
    pResult->pChunks = pTrimmed;
    pResult->iChunkCount = iSelectedCount;
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_remove_by_conversation(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sConversationId,
    const char *sTurnId,
    uint32 *puRemovedCount,
    xllm_error *pError
)
{
    uint32 uRemovedCount = 0u;
    size_t i = 0u;

    if ( puRemovedCount ) {
        *puRemovedCount = 0u;
    }
    if ( !pMemory || !sConversationId || !sConversationId[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory remove by conversation requires conversation_id");
        return XRT_NET_ERROR;
    }

    xrtMutexLock(pMemory->pMutex);
    while ( i < pMemory->iRecordCount ) {
        if ( xllm__memory_record_matches_filters(
                &pMemory->pRecords[i],
                eScope,
                sConversationId,
                sTurnId,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL
             ) ) {
            if ( xllm__memory_remove_record_at_locked(
                    pMemory,
                    i,
                    pError,
                    "failed to remove conversation memory record from sqlite"
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pMemory->pMutex);
                return XRT_NET_ERROR;
            }
            ++uRemovedCount;
            continue;
        }
        ++i;
    }
    xrtMutexUnlock(pMemory->pMutex);
    if ( puRemovedCount ) {
        *puRemovedCount = uRemovedCount;
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_trim_conversation(
    xllm_memory *pMemory,
    const xllm_memory_trim_conversation_options *pOptions,
    uint32 *puRemovedCount,
    xllm_error *pError
)
{
    xllm_memory_trim_conversation_options tDefaultOptions;
    const xllm_memory_trim_conversation_options *pUseOptions = pOptions;
    xllm__memory_record_sort_entry *pMatches = NULL;
    int (*fnKeepOrder)(const void *, const void *) = xllm__memory_record_sort_entry_compare_updated_desc;
    size_t iMatchCount = 0u;
    size_t iRemoveCount = 0u;
    size_t iWrite = 0u;
    size_t iKeepCount = 0u;
    uint64 uKeptChars = 0u;
    uint64 uKeptChunks = 0u;
    uint32 uRemovedCount = 0u;
    size_t i;

    if ( puRemovedCount ) {
        *puRemovedCount = 0u;
    }
    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory trim conversation requires memory handle");
        return XRT_NET_ERROR;
    }
    if ( !pUseOptions ) {
        xllm_memory_trim_conversation_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sConversationId || !pUseOptions->sConversationId[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory trim conversation requires conversation_id");
        return XRT_NET_ERROR;
    }
    if ( pUseOptions->tPreferPriorityDesc.bSet && pUseOptions->tPreferPriorityDesc.bValue ) {
        fnKeepOrder = xllm__memory_record_sort_entry_compare_priority_updated_desc;
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        if ( xllm__memory_record_matches_filters(
                &pMemory->pRecords[i],
                pUseOptions->eScope,
                pUseOptions->sConversationId,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL
             ) ) {
            ++iMatchCount;
        }
    }

    if ( iMatchCount == 0u ) {
        xrtMutexUnlock(pMemory->pMutex);
        return XRT_NET_OK;
    }

    pMatches = (xllm__memory_record_sort_entry *)xrtCalloc(iMatchCount, sizeof(*pMatches));
    if ( !pMatches ) {
        xrtMutexUnlock(pMemory->pMutex);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate conversation trim candidate list");
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        if ( xllm__memory_record_matches_filters(
                &pMemory->pRecords[i],
                pUseOptions->eScope,
                pUseOptions->sConversationId,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL,
                NULL
             ) ) {
            pMatches[iWrite].iIndex = i;
            pMatches[iWrite].iPriority = xllm__memory_record_priority(&pMemory->pRecords[i]);
            pMatches[iWrite].iUpdatedAtUnix = xllm__memory_metadata_updated_at(pMemory->pRecords[i].tMetadata);
            pMatches[iWrite].iTextLength = pMemory->pRecords[i].sText ? strlen(pMemory->pRecords[i].sText) : 0u;
            pMatches[iWrite].iChunkCount = pMemory->pRecords[i].iChunkCount;
            pMatches[iWrite].sSourceUri = pMemory->pRecords[i].sSourceUri;
            pMatches[iWrite].sRecordId = pMemory->pRecords[i].sRecordId;
            ++iWrite;
        }
    }

    qsort(pMatches, iMatchCount, sizeof(*pMatches), fnKeepOrder);
    for ( i = 0u; i < iMatchCount; ++i ) {
        bool bKeep = true;
        uint64 uCandidateChars = (uint64)pMatches[i].iTextLength;
        uint64 uCandidateChunks = (uint64)pMatches[i].iChunkCount;

        if ( iKeepCount >= (size_t)pUseOptions->uKeepLatestRecords ) {
            bKeep = false;
        }
        if ( bKeep &&
             pUseOptions->uMaxTotalChars > 0u &&
             (uKeptChars + uCandidateChars) > pUseOptions->uMaxTotalChars ) {
            bKeep = false;
        }
        if ( bKeep &&
             pUseOptions->uMaxTotalChunks > 0u &&
             (uKeptChunks + uCandidateChunks) > (uint64)pUseOptions->uMaxTotalChunks ) {
            bKeep = false;
        }

        if ( bKeep ) {
            ++iKeepCount;
            uKeptChars += uCandidateChars;
            uKeptChunks += uCandidateChunks;
        } else {
            pMatches[iRemoveCount++] = pMatches[i];
        }
    }

    if ( iRemoveCount > 1u ) {
        qsort(
            pMatches,
            iRemoveCount,
            sizeof(*pMatches),
            xllm__memory_record_sort_entry_compare_index_desc
        );
    }

    for ( i = 0u; i < iRemoveCount; ++i ) {
        if ( xllm__memory_remove_record_at_locked(
                pMemory,
                pMatches[i].iIndex,
                pError,
                "failed to trim conversation memory record from sqlite"
             ) != XRT_NET_OK ) {
            xrtMutexUnlock(pMemory->pMutex);
            xrtFree(pMatches);
            return XRT_NET_ERROR;
        }
        ++uRemovedCount;
    }
    xrtMutexUnlock(pMemory->pMutex);
    xrtFree(pMatches);

    if ( puRemovedCount ) {
        *puRemovedCount = uRemovedCount;
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_remove_expired(
    xllm_memory *pMemory,
    const xllm_memory_remove_expired_options *pOptions,
    uint32 *puRemovedCount,
    xllm_error *pError
)
{
    xllm_memory_remove_expired_options tDefaultOptions;
    const xllm_memory_remove_expired_options *pUseOptions = pOptions;
    const char *sMetadataKey;
    const char *sSourceUriPrefix;
    int64 iNowUnix;
    uint32 uRemovedCount = 0u;
    size_t i = 0u;

    if ( puRemovedCount ) {
        *puRemovedCount = 0u;
    }
    if ( !pMemory ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory remove_expired requires memory handle");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_remove_expired_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    sMetadataKey = (pUseOptions->sMetadataKey && pUseOptions->sMetadataKey[0])
        ? pUseOptions->sMetadataKey
        : XLLM__MEMORY_METADATA_KEY_EXPIRES_AT_UNIX;
    sSourceUriPrefix = (pUseOptions->sSourceUriPrefix && pUseOptions->sSourceUriPrefix[0])
        ? pUseOptions->sSourceUriPrefix
        : NULL;
    iNowUnix = (pUseOptions->iNowUnix > 0) ? pUseOptions->iNowUnix : xrtToUnixTime(xrtNow());

    xrtMutexLock(pMemory->pMutex);
    while ( i < pMemory->iRecordCount ) {
        const xllm__memory_record_entry *pRecord = &pMemory->pRecords[i];
        bool bScopeMatches = (pUseOptions->eScope == XLLM_MEMORY_SCOPE_ANY) || (pRecord->eScope == pUseOptions->eScope);
        bool bSourceUriMatches = true;
        int64 iExpiresAtUnix = 0;

        if ( sSourceUriPrefix ) {
            size_t iPrefixLength = strlen(sSourceUriPrefix);
            bSourceUriMatches =
                pRecord->sSourceUri &&
                strncmp(pRecord->sSourceUri, sSourceUriPrefix, iPrefixLength) == 0;
        }
        if ( pRecord->tMetadata && xvoType(pRecord->tMetadata) == XVO_DT_TABLE ) {
            iExpiresAtUnix = xvoTableGetInt(pRecord->tMetadata, sMetadataKey, 0u);
        }

        if ( bScopeMatches && bSourceUriMatches && iExpiresAtUnix > 0 && iExpiresAtUnix <= iNowUnix ) {
            if ( xllm__memory_remove_record_at_locked(
                    pMemory,
                    i,
                    pError,
                    "failed to remove expired memory record from sqlite"
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pMemory->pMutex);
                return XRT_NET_ERROR;
            }
            ++uRemovedCount;
            continue;
        }
        ++i;
    }
    xrtMutexUnlock(pMemory->pMutex);

    if ( puRemovedCount ) {
        *puRemovedCount = uRemovedCount;
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_search(
    xllm_memory *pMemory,
    const xllm_memory_search_options *pOptions,
    xllm_memory_search_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_search_options tDefaultOptions;
    const xllm_memory_search_options *pUseOptions = pOptions;
    xllm_memory_embedding tQueryEmbedding;
    xllm__memory_sparse_query tSparseQuery;
    xllm__memory_vector_candidate *pVectorCandidates = NULL;
    size_t iVectorCandidateCount = 0u;
    size_t iMaxHits;
    uint32 uVectorCandidateLimit;
    double fMinScore;
    int64 iNowUnix = 0;
    size_t i;

    if ( !pMemory || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory search requires a result object");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_search_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( !pUseOptions->sQuery || !pUseOptions->sQuery[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory search query is required");
        return XRT_NET_ERROR;
    }
    if ( pUseOptions->sMetadataValue && pUseOptions->sMetadataValue[0] &&
         (!pUseOptions->sMetadataKey || !pUseOptions->sMetadataKey[0]) ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory search metadata_value requires metadata_key");
        return XRT_NET_ERROR;
    }

    memset(&tQueryEmbedding, 0, sizeof(tQueryEmbedding));
    xllm__memory_sparse_query_init(&tSparseQuery, pUseOptions->sQuery);
    xllm_memory_search_result_reset(pResult);
    pResult->tVendorExtra = pUseOptions->tVendorExtra;
    xllm__xvalue_addref(pResult->tVendorExtra);
    iMaxHits = pUseOptions->uMaxHits > 0u ? (size_t)pUseOptions->uMaxHits : (size_t)pMemory->uDefaultMaxHits;
    if ( iMaxHits == 0u ) {
        iMaxHits = 5u;
    }
    uVectorCandidateLimit = (uint32)((iMaxHits * 8u) + 8u);
    fMinScore = pUseOptions->tMinScore.bSet ? pUseOptions->tMinScore.fValue : 0.25;
    if ( pUseOptions->bSkipExpired || pUseOptions->tRecencyWeight.bSet ) {
        iNowUnix = pUseOptions->iNowUnix > 0 ? pUseOptions->iNowUnix : xrtToUnixTime(xrtNow());
    }
    if ( pMemory->bEnableHybridSearch && pMemory->tEmbedder.pfnEmbedText ) {
        if ( xllm__memory_embed_text(
                &pMemory->tEmbedder,
                XLLM_MEMORY_EMBED_QUERY,
                pUseOptions->sQuery,
                &tQueryEmbedding,
                pError
             ) != XRT_NET_OK ) {
            xllm_memory_search_result_reset(pResult);
            return XRT_NET_ERROR;
        }
    }

    xrtMutexLock(pMemory->pMutex);
    xllm__memory_sparse_query_prepare_corpus_locked(pMemory, &tSparseQuery);
    if ( tQueryEmbedding.pfValues && tQueryEmbedding.uValueCount > 0u ) {
        if ( xllm__memory_sqlite_query_vectors_locked(
                pMemory,
                tQueryEmbedding.pfValues,
                tQueryEmbedding.uValueCount,
                uVectorCandidateLimit,
                &pVectorCandidates,
                &iVectorCandidateCount
             ) != SQLITE_OK ) {
            pVectorCandidates = NULL;
            iVectorCandidateCount = 0u;
        }
    }
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        const xllm__memory_record_entry *pRecord = &pMemory->pRecords[i];
        double fPriorityBoost = xllm__memory_score_priority_boost(pRecord, pUseOptions);
        double fRecencyBoost = xllm__memory_score_recency_boost(pRecord, pUseOptions, iNowUnix);
        size_t j;

        if ( !xllm__memory_record_matches_filters(
                pRecord,
                pUseOptions->eScope,
                pUseOptions->sConversationId,
                pUseOptions->sTurnId,
                pUseOptions->sRecordId,
                pUseOptions->sSourceUri,
                pUseOptions->sRecordIdContains,
                pUseOptions->sTitleContains,
                pUseOptions->sSourceUriContains,
                NULL,
                pUseOptions->sMetadataKey,
                pUseOptions->sMetadataValue
             ) ) {
            continue;
        }
        if ( pUseOptions->bSkipExpired && xllm__memory_record_is_expired(pRecord, iNowUnix) ) {
            continue;
        }

        for ( j = 0u; j < pRecord->iChunkCount; ++j ) {
            double fLexicalScore = 0.0;
            double fVectorScore = 0.0;
            double fRrfScore = 0.0;
            uint32 uLexicalRank = 0u;
            uint32 uVectorRank = 0u;
            double fScore = xllm__memory_score_chunk(
                pMemory,
                &tSparseQuery,
                &tQueryEmbedding,
                pVectorCandidates,
                iVectorCandidateCount,
                pUseOptions->sQuery,
                pRecord,
                &pRecord->pChunks[j],
                &fLexicalScore,
                &fVectorScore,
                &fRrfScore,
                &uLexicalRank,
                &uVectorRank
            );
            xllm_memory_hit tHit;

            if ( !xllm__memory_ascii_contains(pRecord->pChunks[j].sText, pUseOptions->sTextContains) ) {
                continue;
            }
            fScore += fPriorityBoost + fRecencyBoost;
            if ( fScore < fMinScore ) {
                continue;
            }
            if ( xllm__memory_hit_clone_from_chunk(
                    &tHit,
                    pRecord,
                    &pRecord->pChunks[j],
                    fScore,
                    fLexicalScore,
                    fVectorScore,
                    fRrfScore,
                    uLexicalRank,
                    uVectorRank,
                    pUseOptions->uMaxCharsPerHit
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pMemory->pMutex);
                if ( pVectorCandidates ) {
                    xrtFree(pVectorCandidates);
                }
                xllm_memory_search_result_reset(pResult);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to clone memory search hit");
                return XRT_NET_ERROR;
            }
            if ( xllm__memory_result_insert_sorted(pResult, iMaxHits, &tHit) != XRT_NET_OK ) {
                xllm__memory_hit_reset(&tHit);
                xrtMutexUnlock(pMemory->pMutex);
                if ( pVectorCandidates ) {
                    xrtFree(pVectorCandidates);
                }
                xllm__memory_embedding_reset_with_embedder(&pMemory->tEmbedder, &tQueryEmbedding);
                xllm_memory_search_result_reset(pResult);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to append memory search hit");
                return XRT_NET_ERROR;
            }
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    if ( pVectorCandidates ) {
        xrtFree(pVectorCandidates);
    }
    xllm__memory_embedding_reset_with_embedder(&pMemory->tEmbedder, &tQueryEmbedding);
    return XRT_NET_OK;
}

static int xllm__memory_make_context_block_from_search_result(
    const xllm_memory_search_result *pResult,
    const xllm_memory_context_options *pOptions,
    xllm_context_block *pBlock,
    xllm_error *pError
);

static int xllm__memory_append_context_block(
    xllm_context_block **ppContextBlocks,
    size_t *piContextBlockCount,
    xllm_context_block *pBlock,
    xllm_error *pError
);

XLLM_API int xllm_memory_apply_search_to_request(
    xllm_request *pRequest,
    const xllm_memory_search_result *pResult,
    const xllm_memory_context_options *pOptions,
    xllm_error *pError
)
{
    xllm_context_block tBlock;
    int iStatus;

    if ( !pRequest || !pResult || pResult->iHitCount == 0u ) {
        return XRT_NET_OK;
    }

    memset(&tBlock, 0, sizeof(tBlock));
    iStatus = xllm__memory_make_context_block_from_search_result(pResult, pOptions, &tBlock, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }
    if ( tBlock.iMessageCount == 0u || !tBlock.pMessages ) {
        return XRT_NET_OK;
    }

    iStatus = xllm__memory_append_context_block(
        &pRequest->pContextBlocks,
        &pRequest->iContextBlockCount,
        &tBlock,
        pError
    );
    if ( iStatus != XRT_NET_OK ) {
        xllm__context_block_free(&tBlock);
        return iStatus;
    }

    return XRT_NET_OK;
}

static int xllm__memory_make_context_block_from_search_result(
    const xllm_memory_search_result *pResult,
    const xllm_memory_context_options *pOptions,
    xllm_context_block *pBlock,
    xllm_error *pError
)
{
    xllm_memory_context_options tDefaultOptions;
    const xllm_memory_context_options *pUseOptions = pOptions;
    xllm_context_block tBlock;
    xllm_message tMessage;
    xllm_content_part tPart;
    xllm_context_block_kind eKind;
    size_t iCandidateCount;
    size_t iMaxHitCount;
    size_t iHitCount;
    size_t iSelectedHitCount = 0u;
    size_t iBufferSize = 64u;
    size_t i;
    size_t *pSelectedHitIndices = NULL;
    size_t *pTextLengths = NULL;
    char *sText = NULL;
    size_t iOffset = 0u;
    uint64 uRemainingTotalChars = 0u;
    bool bHasTotalCharsBudget = false;

    if ( !pResult || !pBlock || pResult->iHitCount == 0u ) {
        return XRT_NET_OK;
    }

    if ( !pUseOptions ) {
        xllm_memory_context_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    iCandidateCount = pResult->iHitCount;
    iMaxHitCount = pUseOptions->uMaxHits > 0u ? (size_t)pUseOptions->uMaxHits : iCandidateCount;
    if ( iMaxHitCount > iCandidateCount ) {
        iMaxHitCount = iCandidateCount;
    }
    bHasTotalCharsBudget = pUseOptions->uMaxTotalChars > 0u;
    uRemainingTotalChars = (uint64)pUseOptions->uMaxTotalChars;
    pSelectedHitIndices = (size_t *)xrtCalloc(iCandidateCount > 0u ? iCandidateCount : 1u, sizeof(*pSelectedHitIndices));
    pTextLengths = (size_t *)xrtCalloc(iCandidateCount > 0u ? iCandidateCount : 1u, sizeof(*pTextLengths));
    if ( (iCandidateCount > 0u && !pSelectedHitIndices) ||
         (iCandidateCount > 0u && !pTextLengths) ) {
        xrtFree(pSelectedHitIndices);
        xrtFree(pTextLengths);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory context hit lengths");
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < iCandidateCount; ++i ) {
        size_t iTextLength = pResult->pHits[i].sText ? strlen(pResult->pHits[i].sText) : 0u;
        size_t j;
        bool bDuplicateRecord = false;

        if ( iSelectedHitCount >= iMaxHitCount ) {
            break;
        }
        if ( pUseOptions->tMinScore.bSet && pResult->pHits[i].fScore < pUseOptions->tMinScore.fValue ) {
            continue;
        }
        if ( pUseOptions->bDistinctByRecord ) {
            for ( j = 0u; j < iSelectedHitCount; ++j ) {
                const xllm_memory_hit *pSelectedHit = &pResult->pHits[pSelectedHitIndices[j]];
                const char *sSelectedRecordId = pSelectedHit->sRecordId ? pSelectedHit->sRecordId : "";
                const char *sCandidateRecordId = pResult->pHits[i].sRecordId ? pResult->pHits[i].sRecordId : "";

                if ( strcmp(sSelectedRecordId, sCandidateRecordId) == 0 ) {
                    bDuplicateRecord = true;
                    break;
                }
            }
        }
        if ( bDuplicateRecord ) {
            continue;
        }
        if ( pUseOptions->uMaxCharsPerHit > 0u && iTextLength > (size_t)pUseOptions->uMaxCharsPerHit ) {
            iTextLength = (size_t)pUseOptions->uMaxCharsPerHit;
        }
        if ( bHasTotalCharsBudget ) {
            if ( uRemainingTotalChars == 0u ) {
                break;
            }
            if ( (uint64)iTextLength > uRemainingTotalChars ) {
                iTextLength = (size_t)uRemainingTotalChars;
            }
            uRemainingTotalChars -= (uint64)iTextLength;
        }
        pSelectedHitIndices[iSelectedHitCount] = i;
        pTextLengths[iSelectedHitCount] = iTextLength;
        ++iSelectedHitCount;
        iBufferSize += 160u + iTextLength;
        if ( pResult->pHits[i].sTitle ) {
            iBufferSize += strlen(pResult->pHits[i].sTitle);
        }
        if ( pResult->pHits[i].sSourceUri ) {
            iBufferSize += strlen(pResult->pHits[i].sSourceUri);
        }
        if ( pResult->pHits[i].sRecordId ) {
            iBufferSize += strlen(pResult->pHits[i].sRecordId);
        }
    }
    iHitCount = iSelectedHitCount;
    if ( iHitCount == 0u ) {
        xrtFree(pSelectedHitIndices);
        xrtFree(pTextLengths);
        return XRT_NET_OK;
    }
    if ( pUseOptions->sLabel ) {
        iBufferSize += strlen(pUseOptions->sLabel);
    }

    sText = (char *)xrtCalloc(iBufferSize + 1u, sizeof(char));
    if ( !sText ) {
        xrtFree(pSelectedHitIndices);
        xrtFree(pTextLengths);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory context text");
        return XRT_NET_ERROR;
    }

    iOffset += (size_t)snprintf(
        sText + iOffset,
        iBufferSize + 1u - iOffset,
        "%s%sRetrieved %s context (%u hits):\n",
        pUseOptions->sLabel ? pUseOptions->sLabel : "",
        pUseOptions->sLabel ? "\n" : "",
        xllm__memory_scope_name(pResult->pHits[0].eScope),
        (unsigned)iHitCount
    );
    for ( i = 0u; i < iHitCount && iOffset < iBufferSize; ++i ) {
        const xllm_memory_hit *pHit = &pResult->pHits[pSelectedHitIndices[i]];
        size_t iTextLength = pTextLengths[i];

        iOffset += (size_t)snprintf(
            sText + iOffset,
            iBufferSize + 1u - iOffset,
            "\n[%u] score=%.3f record=%s\n",
            (unsigned)(i + 1u),
            pHit->fScore,
            pHit->sRecordId ? pHit->sRecordId : "(unknown)"
        );
        if ( pHit->sTitle && iOffset < iBufferSize ) {
            iOffset += (size_t)snprintf(sText + iOffset, iBufferSize + 1u - iOffset, "Title: %s\n", pHit->sTitle);
        }
        if ( pHit->sSourceUri && iOffset < iBufferSize ) {
            iOffset += (size_t)snprintf(sText + iOffset, iBufferSize + 1u - iOffset, "Source: %s\n", pHit->sSourceUri);
        }
        if ( iOffset < iBufferSize ) {
            iOffset += (size_t)snprintf(sText + iOffset, iBufferSize + 1u - iOffset, "Content:\n%.*s\n", (int)iTextLength, pHit->sText ? pHit->sText : "");
        }
    }
    xrtFree(pSelectedHitIndices);
    pSelectedHitIndices = NULL;
    xrtFree(pTextLengths);
    pTextLengths = NULL;

    memset(&tPart, 0, sizeof(tPart));
    tPart.eKind = XLLM_PART_TEXT;
    tPart.as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
    tPart.as.tSource.sMimeType = xllm__dup_cstr("text/plain");
    tPart.as.tSource.as.sText = sText;
    sText = NULL;

    memset(&tMessage, 0, sizeof(tMessage));
    tMessage.eRole = XLLM_ROLE_SYSTEM;
    tMessage.pParts = (xllm_content_part *)xrtCalloc(1u, sizeof(xllm_content_part));
    if ( !tMessage.pParts ) {
        xllm__content_part_free(&tPart);
        xrtFree(pSelectedHitIndices);
        xrtFree(pTextLengths);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory context message");
        return XRT_NET_ERROR;
    }
    tMessage.pParts[0] = tPart;
    memset(&tPart, 0, sizeof(tPart));
    tMessage.iPartCount = 1u;

    memset(&tBlock, 0, sizeof(tBlock));
    eKind = pUseOptions->eKindOverride != 0 ? pUseOptions->eKindOverride : xllm__memory_scope_to_context_kind(pResult->pHits[0].eScope);
    tBlock.eKind = eKind;
    tBlock.iPriority = pUseOptions->iPriority;
    tBlock.bPinned = pUseOptions->bPinned;
    tBlock.tVendorExtra = pUseOptions->tVendorExtra;
    xllm__xvalue_addref(tBlock.tVendorExtra);
    tBlock.pMessages = (xllm_message *)xrtCalloc(1u, sizeof(xllm_message));
    if ( !tBlock.pMessages ) {
        xllm__message_free(&tMessage);
        xllm__xvalue_release(&tBlock.tVendorExtra);
        xrtFree(pSelectedHitIndices);
        xrtFree(pTextLengths);
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to allocate memory context block");
        return XRT_NET_ERROR;
    }
    tBlock.pMessages[0] = tMessage;
    memset(&tMessage, 0, sizeof(tMessage));
    tBlock.iMessageCount = 1u;

    *pBlock = tBlock;
    memset(&tBlock, 0, sizeof(tBlock));
    return XRT_NET_OK;
}

static int xllm__memory_append_context_block(
    xllm_context_block **ppContextBlocks,
    size_t *piContextBlockCount,
    xllm_context_block *pBlock,
    xllm_error *pError
)
{
    xllm_context_block *pNewBlocks;

    if ( !ppContextBlocks || !piContextBlockCount || !pBlock ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "invalid memory context append target");
        return XRT_NET_ERROR;
    }

    pNewBlocks = (xllm_context_block *)xrtRealloc(
        *ppContextBlocks,
        (*piContextBlockCount + 1u) * sizeof(xllm_context_block)
    );
    if ( !pNewBlocks ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to append memory context block");
        return XRT_NET_ERROR;
    }

    *ppContextBlocks = pNewBlocks;
    (*ppContextBlocks)[*piContextBlockCount] = *pBlock;
    ++(*piContextBlockCount);
    memset(pBlock, 0, sizeof(*pBlock));
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_apply_search_to_turn(
    xllm_turn *pTurn,
    const xllm_memory_search_result *pResult,
    const xllm_memory_context_options *pOptions,
    xllm_error *pError
)
{
    xllm_context_block tBlock;
    int iStatus;

    if ( !pTurn || !pResult || pResult->iHitCount == 0u ) {
        return XRT_NET_OK;
    }

    memset(&tBlock, 0, sizeof(tBlock));
    iStatus = xllm__memory_make_context_block_from_search_result(pResult, pOptions, &tBlock, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }
    if ( tBlock.iMessageCount == 0u || !tBlock.pMessages ) {
        return XRT_NET_OK;
    }

    iStatus = xllm__memory_append_context_block(
        &pTurn->pContextBlocks,
        &pTurn->iContextBlockCount,
        &tBlock,
        pError
    );
    if ( iStatus != XRT_NET_OK ) {
        xllm__context_block_free(&tBlock);
        return iStatus;
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_memory_search_and_apply_to_request(
    xllm_memory *pMemory,
    const xllm_memory_search_options *pSearchOptions,
    xllm_request *pRequest,
    const xllm_memory_context_options *pContextOptions,
    xllm_error *pError
)
{
    xllm_memory_search_result tSearchResult;
    int iStatus;

    memset(&tSearchResult, 0, sizeof(tSearchResult));
    iStatus = xllm_memory_search(pMemory, pSearchOptions, &tSearchResult, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    iStatus = xllm_memory_apply_search_to_request(pRequest, &tSearchResult, pContextOptions, pError);
    xllm_memory_search_result_reset(&tSearchResult);
    return iStatus;
}

XLLM_API int xllm_memory_search_and_apply_to_turn(
    xllm_memory *pMemory,
    const xllm_memory_search_options *pSearchOptions,
    xllm_turn *pTurn,
    const xllm_memory_context_options *pContextOptions,
    xllm_error *pError
)
{
    xllm_memory_search_result tSearchResult;
    int iStatus;

    memset(&tSearchResult, 0, sizeof(tSearchResult));
    iStatus = xllm_memory_search(pMemory, pSearchOptions, &tSearchResult, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    iStatus = xllm_memory_apply_search_to_turn(pTurn, &tSearchResult, pContextOptions, pError);
    xllm_memory_search_result_reset(&tSearchResult);
    return iStatus;
}

static int xllm__memory_search_and_apply_from_turn(
    xllm_memory *pMemory,
    const xllm_turn *pSourceTurn,
    xllm_request *pRequest,
    xllm_turn *pTurn,
    const xllm_memory_turn_search_apply_options *pOptions,
    xllm_error *pError
)
{
    xllm_memory_turn_search_apply_options tDefaultOptions;
    const xllm_memory_turn_search_apply_options *pUseOptions = pOptions;
    xllm_memory_search_options tSearchOptions;
    xllm_memory_search_result tSearchResult;
    char *sDerivedQuery = NULL;
    int iStatus;

    if ( !pMemory || !pSourceTurn || (!pRequest && !pTurn) ) {
        xllm__error_set(
            pError,
            XLLM_ERROR_INVALID_REQUEST,
            "memory turn search/apply requires memory, source turn, and apply target"
        );
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_turn_search_apply_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }

    memset(&tSearchResult, 0, sizeof(tSearchResult));
    tSearchOptions = pUseOptions->tSearchOptions;
    if ( !tSearchOptions.sQuery || !tSearchOptions.sQuery[0] ) {
        iStatus = xllm__memory_build_search_query_from_turn(pSourceTurn, pUseOptions, &sDerivedQuery, pError);
        if ( iStatus != XRT_NET_OK ) {
            return iStatus;
        }
        tSearchOptions.sQuery = sDerivedQuery;
    }

    iStatus = xllm_memory_search(pMemory, &tSearchOptions, &tSearchResult, pError);
    if ( iStatus == XRT_NET_OK ) {
        if ( pRequest ) {
            iStatus = xllm_memory_apply_search_to_request(
                pRequest,
                &tSearchResult,
                &pUseOptions->tContextOptions,
                pError
            );
        } else {
            iStatus = xllm_memory_apply_search_to_turn(
                pTurn,
                &tSearchResult,
                &pUseOptions->tContextOptions,
                pError
            );
        }
    }

    xllm_memory_search_result_reset(&tSearchResult);
    if ( sDerivedQuery ) {
        xrtFree(sDerivedQuery);
    }
    return iStatus;
}

XLLM_API int xllm_memory_search_and_apply_from_turn_to_request(
    xllm_memory *pMemory,
    const xllm_turn *pSourceTurn,
    xllm_request *pRequest,
    const xllm_memory_turn_search_apply_options *pOptions,
    xllm_error *pError
)
{
    return xllm__memory_search_and_apply_from_turn(
        pMemory,
        pSourceTurn,
        pRequest,
        NULL,
        pOptions,
        pError
    );
}

XLLM_API int xllm_memory_search_and_apply_from_turn_to_turn(
    xllm_memory *pMemory,
    const xllm_turn *pSourceTurn,
    xllm_turn *pTurn,
    const xllm_memory_turn_search_apply_options *pOptions,
    xllm_error *pError
)
{
    return xllm__memory_search_and_apply_from_turn(
        pMemory,
        pSourceTurn,
        NULL,
        pTurn,
        pOptions,
        pError
    );
}

XLLM_API int xllm_memory_list_records(
    xllm_memory *pMemory,
    const xllm_memory_list_options *pOptions,
    xllm_memory_record_list_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_list_options tDefaultOptions;
    const xllm_memory_list_options *pUseOptions = pOptions;
    size_t iOffset;
    size_t iLimit;
    size_t iMatched = 0u;
    size_t iCapacity = 0u;
    int64 iNowUnix = 0;
    bool bSortByUpdatedAtDesc = false;
    size_t i;

    if ( !pMemory || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory list records requires a result object");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_list_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( pUseOptions->sMetadataValue && pUseOptions->sMetadataValue[0] &&
         (!pUseOptions->sMetadataKey || !pUseOptions->sMetadataKey[0]) ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory list metadata_value requires metadata_key");
        return XRT_NET_ERROR;
    }

    xllm_memory_record_list_result_reset(pResult);
    pResult->tVendorExtra = pUseOptions->tVendorExtra;
    xllm__xvalue_addref(pResult->tVendorExtra);
    iOffset = (size_t)pUseOptions->uOffset;
    iLimit = pUseOptions->uMaxItems > 0u ? (size_t)pUseOptions->uMaxItems : 32u;
    bSortByUpdatedAtDesc = pUseOptions->tSortByUpdatedAtDesc.bSet && pUseOptions->tSortByUpdatedAtDesc.bValue;
    if ( pUseOptions->bSkipExpired ) {
        iNowUnix = pUseOptions->iNowUnix > 0 ? pUseOptions->iNowUnix : xrtToUnixTime(xrtNow());
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        xllm_memory_record_info tInfo;

        if ( !xllm__memory_record_matches_filters(
                &pMemory->pRecords[i],
                pUseOptions->eScope,
                pUseOptions->sConversationId,
                pUseOptions->sTurnId,
                pUseOptions->sRecordId,
                pUseOptions->sSourceUri,
                pUseOptions->sRecordIdContains,
                pUseOptions->sTitleContains,
                pUseOptions->sSourceUriContains,
                pUseOptions->sTextContains,
                pUseOptions->sMetadataKey,
                pUseOptions->sMetadataValue
             ) ) {
            continue;
        }
        if ( pUseOptions->bSkipExpired && xllm__memory_record_is_expired(&pMemory->pRecords[i], iNowUnix) ) {
            continue;
        }
        if ( !bSortByUpdatedAtDesc ) {
            if ( iMatched++ < iOffset ) {
                continue;
            }
            if ( pResult->iRecordCount >= iLimit ) {
                break;
            }
        }
        if ( xllm__memory_record_info_clone(&tInfo, &pMemory->pRecords[i]) != XRT_NET_OK ) {
            xrtMutexUnlock(pMemory->pMutex);
            xllm_memory_record_list_result_reset(pResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to clone memory record info");
            return XRT_NET_ERROR;
        }
        if ( xllm__append_buffer(
                (void **)&pResult->pRecords,
                sizeof(tInfo),
                &pResult->iRecordCount,
                &iCapacity,
                &tInfo
             ) != XRT_NET_OK ) {
            xllm__memory_record_info_reset(&tInfo);
            xrtMutexUnlock(pMemory->pMutex);
            xllm_memory_record_list_result_reset(pResult);
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to append memory record info");
            return XRT_NET_ERROR;
        }
        if ( bSortByUpdatedAtDesc ) {
            ++iMatched;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    if ( bSortByUpdatedAtDesc && pResult->iRecordCount > 1u ) {
        qsort(
            pResult->pRecords,
            pResult->iRecordCount,
            sizeof(*pResult->pRecords),
            xllm__memory_record_info_compare_updated_desc
        );
    }
    if ( bSortByUpdatedAtDesc ) {
        if ( xllm__memory_record_info_trim_sorted_result(pResult, iOffset, iLimit, pError) != XRT_NET_OK ) {
            xllm_memory_record_list_result_reset(pResult);
            return XRT_NET_ERROR;
        }
    }
    return XRT_NET_OK;
}

XLLM_API int xllm_memory_list_chunks(
    xllm_memory *pMemory,
    const xllm_memory_list_options *pOptions,
    xllm_memory_chunk_list_result *pResult,
    xllm_error *pError
)
{
    xllm_memory_list_options tDefaultOptions;
    const xllm_memory_list_options *pUseOptions = pOptions;
    size_t iOffset;
    size_t iLimit;
    size_t iMatched = 0u;
    size_t iCapacity = 0u;
    int64 iNowUnix = 0;
    bool bSortByUpdatedAtDesc = false;
    size_t i;

    if ( !pMemory || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory list chunks requires a result object");
        return XRT_NET_ERROR;
    }

    if ( !pUseOptions ) {
        xllm_memory_list_options_init(&tDefaultOptions);
        pUseOptions = &tDefaultOptions;
    }
    if ( pUseOptions->sMetadataValue && pUseOptions->sMetadataValue[0] &&
         (!pUseOptions->sMetadataKey || !pUseOptions->sMetadataKey[0]) ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory list metadata_value requires metadata_key");
        return XRT_NET_ERROR;
    }

    xllm_memory_chunk_list_result_reset(pResult);
    pResult->tVendorExtra = pUseOptions->tVendorExtra;
    xllm__xvalue_addref(pResult->tVendorExtra);
    iOffset = (size_t)pUseOptions->uOffset;
    iLimit = pUseOptions->uMaxItems > 0u ? (size_t)pUseOptions->uMaxItems : 32u;
    bSortByUpdatedAtDesc = pUseOptions->tSortByUpdatedAtDesc.bSet && pUseOptions->tSortByUpdatedAtDesc.bValue;
    if ( pUseOptions->bSkipExpired ) {
        iNowUnix = pUseOptions->iNowUnix > 0 ? pUseOptions->iNowUnix : xrtToUnixTime(xrtNow());
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        size_t j;

        if ( pUseOptions->bSkipExpired && xllm__memory_record_is_expired(&pMemory->pRecords[i], iNowUnix) ) {
            continue;
        }

        for ( j = 0u; j < pMemory->pRecords[i].iChunkCount; ++j ) {
            xllm_memory_chunk_info tInfo;

            if ( !xllm__memory_chunk_matches_filters(&pMemory->pRecords[i], &pMemory->pRecords[i].pChunks[j], pUseOptions) ) {
                continue;
            }
            if ( !bSortByUpdatedAtDesc ) {
                if ( iMatched++ < iOffset ) {
                    continue;
                }
                if ( pResult->iChunkCount >= iLimit ) {
                    xrtMutexUnlock(pMemory->pMutex);
                    return XRT_NET_OK;
                }
            }
            if ( xllm__memory_chunk_info_clone(
                    &tInfo,
                    &pMemory->pRecords[i],
                    &pMemory->pRecords[i].pChunks[j],
                    pUseOptions->uMaxCharsPerText
                 ) != XRT_NET_OK ) {
                xrtMutexUnlock(pMemory->pMutex);
                xllm_memory_chunk_list_result_reset(pResult);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to clone memory chunk info");
                return XRT_NET_ERROR;
            }
            if ( xllm__append_buffer(
                    (void **)&pResult->pChunks,
                    sizeof(tInfo),
                    &pResult->iChunkCount,
                    &iCapacity,
                    &tInfo
                 ) != XRT_NET_OK ) {
                xllm__memory_chunk_info_reset(&tInfo);
                xrtMutexUnlock(pMemory->pMutex);
                xllm_memory_chunk_list_result_reset(pResult);
                xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to append memory chunk info");
                return XRT_NET_ERROR;
            }
            if ( bSortByUpdatedAtDesc ) {
                ++iMatched;
            }
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    if ( bSortByUpdatedAtDesc && pResult->iChunkCount > 1u ) {
        qsort(
            pResult->pChunks,
            pResult->iChunkCount,
            sizeof(*pResult->pChunks),
            xllm__memory_chunk_info_compare_updated_desc
        );
    }
    if ( bSortByUpdatedAtDesc ) {
        if ( xllm__memory_chunk_info_trim_sorted_result(pResult, iOffset, iLimit, pError) != XRT_NET_OK ) {
            xllm_memory_chunk_list_result_reset(pResult);
            return XRT_NET_ERROR;
        }
    }
    return XRT_NET_OK;
}

XLLM_API xllm_memory_scheme xllm_memory_get_scheme(const xllm_memory *pMemory)
{
    if ( !pMemory ) {
        return XLLM_MEMORY_SCHEME_AUTO;
    }
    return pMemory->eScheme;
}

XLLM_API const char *xllm_memory_get_profile_id(const xllm_memory *pMemory)
{
    if ( !pMemory ) {
        return NULL;
    }
    return pMemory->sMemoryProfileId;
}

XLLM_API size_t xllm_memory_record_count(const xllm_memory *pMemory, xllm_memory_scope eScope)
{
    size_t i;
    size_t iCount = 0u;

    if ( !pMemory ) {
        return 0u;
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        if ( eScope == XLLM_MEMORY_SCOPE_ANY || pMemory->pRecords[i].eScope == eScope ) {
            ++iCount;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    return iCount;
}

XLLM_API size_t xllm_memory_chunk_count(const xllm_memory *pMemory, xllm_memory_scope eScope)
{
    size_t i;
    size_t iCount = 0u;

    if ( !pMemory ) {
        return 0u;
    }

    xrtMutexLock(pMemory->pMutex);
    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        if ( eScope == XLLM_MEMORY_SCOPE_ANY || pMemory->pRecords[i].eScope == eScope ) {
            iCount += pMemory->pRecords[i].iChunkCount;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    return iCount;
}

XLLM_API int xllm_memory_get_diagnostics(
    const xllm_memory *pMemory,
    xllm_memory_diagnostics *pDiagnostics,
    xllm_error *pError
)
{
    size_t i;

    if ( !pMemory || !pDiagnostics ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "memory diagnostics requires memory and output");
        return XRT_NET_ERROR;
    }

    xllm_memory_diagnostics_init(pDiagnostics);

    xrtMutexLock(pMemory->pMutex);
    pDiagnostics->eScheme = pMemory->eScheme;
    pDiagnostics->sMemoryProfileId = pMemory->sMemoryProfileId;
    pDiagnostics->sEmbedProfileId = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_PROFILE_ID);
    pDiagnostics->sNamespace = pMemory->sNamespace;
    pDiagnostics->sSqlitePath = pMemory->sSqlitePath;
    pDiagnostics->sSqliteVectorExtensionPath = pMemory->sSqliteVectorExtensionPath;
    pDiagnostics->eBuiltinEmbedderKind = (xllm_memory_builtin_embedder_kind)xllm__memory_embedder_extra_int(
        &pMemory->tEmbedder,
        XLLM__MEMORY_EMBED_EXTRA_BUILTIN_KIND,
        (int64)XLLM_MEMORY_BUILTIN_EMBEDDER_NONE
    );
    pDiagnostics->sEmbedderKind = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_EMBEDDER_KIND);
    pDiagnostics->sEmbedModelId = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_MODEL_ID);
    pDiagnostics->sEmbedRepoId = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_REPO_ID);
    pDiagnostics->sEmbedRuntimeDllPath = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_RUNTIME_DLL_PATH);
    pDiagnostics->sEmbedModelPath = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_MODEL_PATH);
    pDiagnostics->sEmbedTokenizerPath = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_TOKENIZER_PATH);
    pDiagnostics->sEmbedQueryPrefix = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_QUERY_PREFIX);
    pDiagnostics->sEmbedDocumentPrefix = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_DOCUMENT_PREFIX);
    pDiagnostics->sEmbedPoolingMode = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_POOLING_MODE);
    pDiagnostics->bSqliteOpen = pMemory->pSqliteDb != NULL;
    pDiagnostics->bSqliteVectorExtensionRequested = pMemory->bLoadSqliteVectorExtension;
    pDiagnostics->bSqliteVectorExtensionLoaded = pMemory->bSqliteVectorExtensionLoaded;
    pDiagnostics->bVectorTableReady = pMemory->bVectorTableReady;
    pDiagnostics->bHybridSearchEnabled = pMemory->bEnableHybridSearch;
    pDiagnostics->bEmbedderConfigured = xllm__memory_embedder_is_configured(&pMemory->tEmbedder);
    pDiagnostics->bOwnsEmbedderCtx = pMemory->bOwnsEmbedderCtx;
    pDiagnostics->bEmbedNormalize =
        xllm__memory_embedder_extra_int(&pMemory->tEmbedder, XLLM__MEMORY_EMBED_EXTRA_NORMALIZE, 0) != 0;
    pDiagnostics->bStorageProfileMatch =
        !pMemory->sStoredMemoryProfileId ||
        !pMemory->sMemoryProfileId ||
        strcmp(pMemory->sStoredMemoryProfileId, pMemory->sMemoryProfileId) == 0;
    pDiagnostics->uVectorDim = pMemory->uVectorDim;
    pDiagnostics->uEmbedDimensions = (uint32)xllm__memory_embedder_extra_int(
        &pMemory->tEmbedder,
        XLLM__MEMORY_EMBED_EXTRA_DIMENSIONS,
        0
    );
    pDiagnostics->uEmbedMaxInputTokens = (uint32)xllm__memory_embedder_extra_int(
        &pMemory->tEmbedder,
        XLLM__MEMORY_EMBED_EXTRA_MAX_INPUT_TOKENS,
        0
    );
    pDiagnostics->uSqliteSchemaVersion = pMemory->uSqliteSchemaVersion;
    pDiagnostics->uDefaultChunkChars = pMemory->uDefaultChunkChars;
    pDiagnostics->uDefaultChunkOverlapChars = pMemory->uDefaultChunkOverlapChars;
    pDiagnostics->uDefaultMaxHits = pMemory->uDefaultMaxHits;
    pDiagnostics->fLexicalWeight = pMemory->fLexicalWeight;
    pDiagnostics->fVectorWeight = pMemory->fVectorWeight;
    pDiagnostics->sStoredMemoryProfileId = pMemory->sStoredMemoryProfileId;

    for ( i = 0u; i < pMemory->iRecordCount; ++i ) {
        const xllm__memory_record_entry *pRecord = &pMemory->pRecords[i];
        pDiagnostics->iRecordCount += 1u;
        pDiagnostics->iChunkCount += pRecord->iChunkCount;
        if ( pRecord->eScope == XLLM_MEMORY_SCOPE_MEMORY ) {
            pDiagnostics->iMemoryRecordCount += 1u;
            pDiagnostics->iMemoryChunkCount += pRecord->iChunkCount;
        } else if ( pRecord->eScope == XLLM_MEMORY_SCOPE_KNOWLEDGE ) {
            pDiagnostics->iKnowledgeRecordCount += 1u;
            pDiagnostics->iKnowledgeChunkCount += pRecord->iChunkCount;
        }
    }
    xrtMutexUnlock(pMemory->pMutex);
    return XRT_NET_OK;
}

XLLM_API void xllm_memory_search_result_reset(xllm_memory_search_result *pResult)
{
    size_t i;

    if ( !pResult ) {
        return;
    }

    for ( i = 0u; i < pResult->iHitCount; ++i ) {
        xllm__memory_hit_reset(&pResult->pHits[i]);
    }
    if ( pResult->pHits ) {
        xrtFree(pResult->pHits);
    }
    xllm__xvalue_release(&pResult->tVendorExtra);
    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_record_list_result_reset(xllm_memory_record_list_result *pResult)
{
    size_t i;

    if ( !pResult ) {
        return;
    }

    for ( i = 0u; i < pResult->iRecordCount; ++i ) {
        xllm__memory_record_info_reset(&pResult->pRecords[i]);
    }
    if ( pResult->pRecords ) {
        xrtFree(pResult->pRecords);
    }
    xllm__xvalue_release(&pResult->tVendorExtra);
    memset(pResult, 0, sizeof(*pResult));
}

XLLM_API void xllm_memory_chunk_list_result_reset(xllm_memory_chunk_list_result *pResult)
{
    size_t i;

    if ( !pResult ) {
        return;
    }

    for ( i = 0u; i < pResult->iChunkCount; ++i ) {
        xllm__memory_chunk_info_reset(&pResult->pChunks[i]);
    }
    if ( pResult->pChunks ) {
        xrtFree(pResult->pChunks);
    }
    xllm__xvalue_release(&pResult->tVendorExtra);
    memset(pResult, 0, sizeof(*pResult));
}
