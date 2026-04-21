#include <sqlite3.h>

static const uint32 XLLM__MEMORY_SQLITE_SCHEMA_VERSION = 1u;
static const char *XLLM__MEMORY_META_SCHEMA_VERSION = "schema_version";
static const char *XLLM__MEMORY_META_MEMORY_PROFILE_ID = "memory_profile_id";
static const char *XLLM__MEMORY_META_MEMORY_SCHEME = "memory_scheme";

static const char *xllm__memory_namespace_key(const xllm_memory *pMemory)
{
    return (pMemory && pMemory->sNamespace) ? pMemory->sNamespace : "";
}

static int xllm__memory_sqlite_exec(sqlite3 *pDb, const char *sSql)
{
    char *sError = NULL;
    int iRc;

    if ( !pDb || !sSql ) {
        return SQLITE_MISUSE;
    }

    iRc = sqlite3_exec(pDb, sSql, NULL, NULL, &sError);
    if ( sError ) {
        sqlite3_free(sError);
    }
    return iRc;
}

static char *xllm__memory_json_stringify(xvalue tValue)
{
    if ( !tValue ) {
        return NULL;
    }
    return (char *)xrtStringifyJSON(tValue, FALSE, NULL);
}

static xvalue xllm__memory_json_parse(const char *sText)
{
    if ( !sText || !sText[0] ) {
        xvalue tNull = 0;
        return tNull;
    }
    return xrtParseJSON((str)sText, strlen(sText));
}

static char *xllm__memory_embedding_json_stringify(const float *pfValues, uint32 uValueCount)
{
    size_t i;
    size_t iCapacity;
    size_t iOffset = 0u;
    char *sJson;

    if ( !pfValues || uValueCount == 0u ) {
        return NULL;
    }

    iCapacity = 32u + ((size_t)uValueCount * 32u);
    sJson = (char *)xrtCalloc(iCapacity, sizeof(char));
    if ( !sJson ) {
        return NULL;
    }

    sJson[iOffset++] = '[';
    for ( i = 0u; i < (size_t)uValueCount; ++i ) {
        int iWritten = snprintf(sJson + iOffset, iCapacity - iOffset, (i == 0u) ? "%.9g" : ",%.9g", (double)pfValues[i]);
        if ( iWritten <= 0 || (size_t)iWritten >= (iCapacity - iOffset) ) {
            xrtFree(sJson);
            return NULL;
        }
        iOffset += (size_t)iWritten;
    }
    if ( iOffset + 2u > iCapacity ) {
        xrtFree(sJson);
        return NULL;
    }
    sJson[iOffset++] = ']';
    sJson[iOffset] = '\0';
    return sJson;
}

static char *xllm__memory_sqlite_normalize_path(const char *sPath)
{
    size_t i;
    size_t iLen;
    char *sCopy;

    if ( !sPath || !sPath[0] ) {
        return NULL;
    }

    iLen = strlen(sPath);
    sCopy = xllm__dup_cstr(sPath);
    if ( !sCopy ) {
        return NULL;
    }
    for ( i = 0u; i < iLen; ++i ) {
        if ( sCopy[i] == '\\' ) {
            sCopy[i] = '/';
        }
    }
    return sCopy;
}

static int xllm__memory_sqlite_bind_nullable_text(sqlite3_stmt *pStmt, int iIndex, const char *sText)
{
    if ( sText ) {
        return sqlite3_bind_text(pStmt, iIndex, sText, -1, SQLITE_TRANSIENT);
    }
    return sqlite3_bind_null(pStmt, iIndex);
}

static int xllm__memory_sqlite_bind_nullable_embedding(
    sqlite3_stmt *pStmt,
    int iBlobIndex,
    int iDimIndex,
    const float *pfValues,
    uint32 uValueCount
)
{
    int iRc;

    if ( pfValues && uValueCount > 0u ) {
        iRc = sqlite3_bind_blob(pStmt, iBlobIndex, pfValues, (int)(uValueCount * (uint32)sizeof(float)), SQLITE_TRANSIENT);
        if ( iRc != SQLITE_OK ) {
            return iRc;
        }
        return sqlite3_bind_int(pStmt, iDimIndex, (int)uValueCount);
    }
    iRc = sqlite3_bind_null(pStmt, iBlobIndex);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    return sqlite3_bind_null(pStmt, iDimIndex);
}

static int xllm__memory_sqlite_ensure_column(sqlite3 *pDb, const char *sTable, const char *sColumn, const char *sAlterSql)
{
    sqlite3_stmt *pStmt = NULL;
    int iRc;
    bool bFound = false;
    char sPragmaSql[128];

    if ( !pDb || !sTable || !sColumn || !sAlterSql ) {
        return SQLITE_MISUSE;
    }

    snprintf(sPragmaSql, sizeof(sPragmaSql), "PRAGMA table_info(%s);", sTable);
    iRc = sqlite3_prepare_v2(pDb, sPragmaSql, -1, &pStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    while ( (iRc = sqlite3_step(pStmt)) == SQLITE_ROW ) {
        const char *sExisting = (const char *)sqlite3_column_text(pStmt, 1);
        if ( sExisting && strcmp(sExisting, sColumn) == 0 ) {
            bFound = true;
            break;
        }
    }
    sqlite3_finalize(pStmt);
    if ( bFound ) {
        return SQLITE_OK;
    }
    return xllm__memory_sqlite_exec(pDb, sAlterSql);
}

static int xllm__memory_sqlite_create_schema(sqlite3 *pDb)
{
    static const char *sSchemaSql =
        "PRAGMA foreign_keys = ON;"
        "CREATE TABLE IF NOT EXISTS xllm_memory_record ("
        "  namespace TEXT NOT NULL,"
        "  scope INTEGER NOT NULL,"
        "  record_id TEXT NOT NULL,"
        "  title TEXT,"
        "  source_uri TEXT,"
        "  text_body TEXT NOT NULL,"
        "  metadata_json TEXT,"
        "  vendor_extra_json TEXT,"
        "  memory_profile_id TEXT,"
        "  retrieval_profile_id TEXT,"
        "  embed_profile_id TEXT,"
        "  index_profile_id TEXT,"
        "  profile_version INTEGER,"
        "  created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  PRIMARY KEY(namespace, scope, record_id)"
        ");"
        "CREATE TABLE IF NOT EXISTS xllm_memory_meta ("
        "  namespace TEXT NOT NULL,"
        "  key TEXT NOT NULL,"
        "  value_int INTEGER,"
        "  value_text TEXT,"
        "  PRIMARY KEY(namespace, key)"
        ");"
        "CREATE TABLE IF NOT EXISTS xllm_memory_chunk ("
        "  namespace TEXT NOT NULL,"
        "  scope INTEGER NOT NULL,"
        "  record_id TEXT NOT NULL,"
        "  chunk_index INTEGER NOT NULL,"
        "  chunk_id TEXT NOT NULL,"
        "  text_body TEXT NOT NULL,"
        "  embedding_blob BLOB,"
        "  embedding_dim INTEGER,"
        "  memory_profile_id TEXT,"
        "  chunk_profile_id TEXT,"
        "  retrieval_profile_id TEXT,"
        "  embed_profile_id TEXT,"
        "  index_profile_id TEXT,"
        "  profile_version INTEGER,"
        "  content_hash INTEGER,"
        "  start_byte INTEGER,"
        "  end_byte INTEGER,"
        "  previous_chunk_id TEXT,"
        "  next_chunk_id TEXT,"
        "  PRIMARY KEY(namespace, scope, record_id, chunk_index),"
        "  FOREIGN KEY(namespace, scope, record_id)"
        "    REFERENCES xllm_memory_record(namespace, scope, record_id)"
        "    ON DELETE CASCADE"
        ");"
        "CREATE INDEX IF NOT EXISTS xllm_memory_record_scope_idx "
        "  ON xllm_memory_record(namespace, scope);"
        "CREATE INDEX IF NOT EXISTS xllm_memory_chunk_scope_idx "
        "  ON xllm_memory_chunk(namespace, scope, record_id);"
        "CREATE TABLE IF NOT EXISTS xllm_memory_sparse_posting ("
        "  namespace TEXT NOT NULL,"
        "  scope INTEGER NOT NULL,"
        "  record_id TEXT NOT NULL,"
        "  chunk_index INTEGER NOT NULL,"
        "  term TEXT NOT NULL,"
        "  term_count INTEGER NOT NULL,"
        "  token_count INTEGER NOT NULL,"
        "  PRIMARY KEY(namespace, scope, record_id, chunk_index, term),"
        "  FOREIGN KEY(namespace, scope, record_id, chunk_index)"
        "    REFERENCES xllm_memory_chunk(namespace, scope, record_id, chunk_index)"
        "    ON DELETE CASCADE"
        ");"
        "CREATE INDEX IF NOT EXISTS xllm_memory_sparse_posting_term_idx "
        "  ON xllm_memory_sparse_posting(namespace, scope, term);";
    int iRc = xllm__memory_sqlite_exec(pDb, sSchemaSql);

    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(
        pDb,
        "xllm_memory_chunk",
        "embedding_blob",
        "ALTER TABLE xllm_memory_chunk ADD COLUMN embedding_blob BLOB;"
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(
        pDb,
        "xllm_memory_chunk",
        "embedding_dim",
        "ALTER TABLE xllm_memory_chunk ADD COLUMN embedding_dim INTEGER;"
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_record", "memory_profile_id", "ALTER TABLE xllm_memory_record ADD COLUMN memory_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_record", "retrieval_profile_id", "ALTER TABLE xllm_memory_record ADD COLUMN retrieval_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_record", "embed_profile_id", "ALTER TABLE xllm_memory_record ADD COLUMN embed_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_record", "index_profile_id", "ALTER TABLE xllm_memory_record ADD COLUMN index_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_record", "profile_version", "ALTER TABLE xllm_memory_record ADD COLUMN profile_version INTEGER;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "memory_profile_id", "ALTER TABLE xllm_memory_chunk ADD COLUMN memory_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "chunk_profile_id", "ALTER TABLE xllm_memory_chunk ADD COLUMN chunk_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "retrieval_profile_id", "ALTER TABLE xllm_memory_chunk ADD COLUMN retrieval_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "embed_profile_id", "ALTER TABLE xllm_memory_chunk ADD COLUMN embed_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "index_profile_id", "ALTER TABLE xllm_memory_chunk ADD COLUMN index_profile_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "profile_version", "ALTER TABLE xllm_memory_chunk ADD COLUMN profile_version INTEGER;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "content_hash", "ALTER TABLE xllm_memory_chunk ADD COLUMN content_hash INTEGER;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "start_byte", "ALTER TABLE xllm_memory_chunk ADD COLUMN start_byte INTEGER;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "end_byte", "ALTER TABLE xllm_memory_chunk ADD COLUMN end_byte INTEGER;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "previous_chunk_id", "ALTER TABLE xllm_memory_chunk ADD COLUMN previous_chunk_id TEXT;");
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    return xllm__memory_sqlite_ensure_column(pDb, "xllm_memory_chunk", "next_chunk_id", "ALTER TABLE xllm_memory_chunk ADD COLUMN next_chunk_id TEXT;");
}

static int xllm__memory_sqlite_meta_get_int_locked(
    xllm_memory *pMemory,
    const char *sKey,
    uint32 *puValue
)
{
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( puValue ) {
        *puValue = 0u;
    }
    if ( !pMemory || !pMemory->pSqliteDb || !sKey ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(
        pMemory->pSqliteDb,
        "SELECT value_int FROM xllm_memory_meta WHERE namespace = ?1 AND key = ?2;",
        -1,
        &pStmt,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_text(pStmt, 2, sKey, -1, SQLITE_STATIC);
    iRc = sqlite3_step(pStmt);
    if ( iRc == SQLITE_ROW ) {
        if ( puValue ) {
            *puValue = (uint32)sqlite3_column_int(pStmt, 0);
        }
        sqlite3_finalize(pStmt);
        return SQLITE_OK;
    }
    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_meta_upsert_int_locked(
    xllm_memory *pMemory,
    const char *sKey,
    uint32 uValue
)
{
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !sKey ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(
        pMemory->pSqliteDb,
        "INSERT INTO xllm_memory_meta(namespace, key, value_int, value_text) "
        "VALUES(?1, ?2, ?3, NULL) "
        "ON CONFLICT(namespace, key) DO UPDATE SET value_int = excluded.value_int, value_text = NULL;",
        -1,
        &pStmt,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_text(pStmt, 2, sKey, -1, SQLITE_STATIC);
    sqlite3_bind_int(pStmt, 3, (int)uValue);
    iRc = sqlite3_step(pStmt);
    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_meta_get_text_locked(
    xllm_memory *pMemory,
    const char *sKey,
    char **psValue
)
{
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( psValue ) {
        *psValue = NULL;
    }
    if ( !pMemory || !pMemory->pSqliteDb || !sKey || !psValue ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(
        pMemory->pSqliteDb,
        "SELECT value_text FROM xllm_memory_meta WHERE namespace = ?1 AND key = ?2;",
        -1,
        &pStmt,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_text(pStmt, 2, sKey, -1, SQLITE_STATIC);
    iRc = sqlite3_step(pStmt);
    if ( iRc == SQLITE_ROW ) {
        const unsigned char *sText = sqlite3_column_text(pStmt, 0);
        if ( sText ) {
            *psValue = xllm__dup_cstr((const char *)sText);
            if ( !*psValue ) {
                sqlite3_finalize(pStmt);
                return SQLITE_NOMEM;
            }
        }
        sqlite3_finalize(pStmt);
        return SQLITE_OK;
    }
    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_meta_upsert_text_locked(
    xllm_memory *pMemory,
    const char *sKey,
    const char *sValue
)
{
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !sKey ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(
        pMemory->pSqliteDb,
        "INSERT INTO xllm_memory_meta(namespace, key, value_int, value_text) "
        "VALUES(?1, ?2, NULL, ?3) "
        "ON CONFLICT(namespace, key) DO UPDATE SET value_int = NULL, value_text = excluded.value_text;",
        -1,
        &pStmt,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_text(pStmt, 2, sKey, -1, SQLITE_STATIC);
    xllm__memory_sqlite_bind_nullable_text(pStmt, 3, sValue);
    iRc = sqlite3_step(pStmt);
    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_sync_embed_extra_text_locked(
    xllm_memory *pMemory,
    const char *sKey
)
{
    const char *sValue = xllm__memory_embedder_extra_text(&pMemory->tEmbedder, sKey);

    if ( !sValue || !sValue[0] ) {
        return SQLITE_OK;
    }
    return xllm__memory_sqlite_meta_upsert_text_locked(pMemory, sKey, sValue);
}

static int xllm__memory_sqlite_sync_embed_extra_int_locked(
    xllm_memory *pMemory,
    const char *sKey
)
{
    int64 iValue = xllm__memory_embedder_extra_int(&pMemory->tEmbedder, sKey, -1);

    if ( iValue < 0 ) {
        return SQLITE_OK;
    }
    return xllm__memory_sqlite_meta_upsert_int_locked(pMemory, sKey, (uint32)iValue);
}

static int xllm__memory_sqlite_sync_embed_profile_meta_locked(xllm_memory *pMemory)
{
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !pMemory->tEmbedder.tVendorExtra ) {
        return SQLITE_OK;
    }

#define XLLM__SYNC_EMBED_TEXT_META(key) \
    do { \
        iRc = xllm__memory_sqlite_sync_embed_extra_text_locked(pMemory, key); \
        if ( iRc != SQLITE_OK ) { \
            return iRc; \
        } \
    } while (0)
#define XLLM__SYNC_EMBED_INT_META(key) \
    do { \
        iRc = xllm__memory_sqlite_sync_embed_extra_int_locked(pMemory, key); \
        if ( iRc != SQLITE_OK ) { \
            return iRc; \
        } \
    } while (0)

    XLLM__SYNC_EMBED_INT_META(XLLM__MEMORY_EMBED_EXTRA_BUILTIN_KIND);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_EMBEDDER_KIND);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_PROFILE_ID);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_MODEL_ID);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_REPO_ID);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_RUNTIME_DLL_PATH);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_MODEL_PATH);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_TOKENIZER_PATH);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_QUERY_PREFIX);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_DOCUMENT_PREFIX);
    XLLM__SYNC_EMBED_TEXT_META(XLLM__MEMORY_EMBED_EXTRA_POOLING_MODE);
    XLLM__SYNC_EMBED_INT_META(XLLM__MEMORY_EMBED_EXTRA_NORMALIZE);
    XLLM__SYNC_EMBED_INT_META(XLLM__MEMORY_EMBED_EXTRA_DIMENSIONS);
    XLLM__SYNC_EMBED_INT_META(XLLM__MEMORY_EMBED_EXTRA_MAX_INPUT_TOKENS);

#undef XLLM__SYNC_EMBED_TEXT_META
#undef XLLM__SYNC_EMBED_INT_META

    return SQLITE_OK;
}

static int xllm__memory_sqlite_sync_profile_meta_locked(xllm_memory *pMemory)
{
    char *sStoredProfileId = NULL;
    uint32 uStoredSchemaVersion = 0u;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb ) {
        return SQLITE_OK;
    }

    iRc = xllm__memory_sqlite_meta_get_int_locked(
        pMemory,
        XLLM__MEMORY_META_SCHEMA_VERSION,
        &uStoredSchemaVersion
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    if ( uStoredSchemaVersion == 0u ) {
        uStoredSchemaVersion = XLLM__MEMORY_SQLITE_SCHEMA_VERSION;
        iRc = xllm__memory_sqlite_meta_upsert_int_locked(
            pMemory,
            XLLM__MEMORY_META_SCHEMA_VERSION,
            uStoredSchemaVersion
        );
        if ( iRc != SQLITE_OK ) {
            return iRc;
        }
    }
    pMemory->uSqliteSchemaVersion = uStoredSchemaVersion;

    iRc = xllm__memory_sqlite_meta_get_text_locked(
        pMemory,
        XLLM__MEMORY_META_MEMORY_PROFILE_ID,
        &sStoredProfileId
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }

    if ( sStoredProfileId && sStoredProfileId[0] ) {
        if ( pMemory->sMemoryProfileId &&
             strcmp(sStoredProfileId, pMemory->sMemoryProfileId) != 0 ) {
            xrtFree(sStoredProfileId);
            return SQLITE_MISMATCH;
        }
    } else if ( pMemory->sMemoryProfileId && pMemory->sMemoryProfileId[0] ) {
        if ( sStoredProfileId ) {
            xrtFree(sStoredProfileId);
            sStoredProfileId = NULL;
        }
        iRc = xllm__memory_sqlite_meta_upsert_text_locked(
            pMemory,
            XLLM__MEMORY_META_MEMORY_PROFILE_ID,
            pMemory->sMemoryProfileId
        );
        if ( iRc != SQLITE_OK ) {
            return iRc;
        }
        sStoredProfileId = xllm__dup_cstr(pMemory->sMemoryProfileId);
        if ( !sStoredProfileId ) {
            return SQLITE_NOMEM;
        }
    }

    iRc = xllm__memory_sqlite_meta_upsert_int_locked(
        pMemory,
        XLLM__MEMORY_META_MEMORY_SCHEME,
        (uint32)pMemory->eScheme
    );
    if ( iRc != SQLITE_OK ) {
        if ( sStoredProfileId ) {
            xrtFree(sStoredProfileId);
        }
        return iRc;
    }

    iRc = xllm__memory_sqlite_sync_embed_profile_meta_locked(pMemory);
    if ( iRc != SQLITE_OK ) {
        if ( sStoredProfileId ) {
            xrtFree(sStoredProfileId);
        }
        return iRc;
    }

    xllm__free_cstr(&pMemory->sStoredMemoryProfileId);
    pMemory->sStoredMemoryProfileId = sStoredProfileId;
    return SQLITE_OK;
}

static int xllm__memory_sqlite_ensure_vector_table_locked(
    xllm_memory *pMemory,
    uint32 uVectorDim
)
{
    char sSql[512];
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !pMemory->bSqliteVectorExtensionLoaded || !pMemory->sVectorTableName || !uVectorDim ) {
        return SQLITE_OK;
    }
    if ( pMemory->uVectorDim > 0u && pMemory->uVectorDim != uVectorDim ) {
        return SQLITE_MISMATCH;
    }
    if ( pMemory->bVectorTableReady ) {
        return SQLITE_OK;
    }

    snprintf(
        sSql,
        sizeof(sSql),
        "CREATE VIRTUAL TABLE IF NOT EXISTS %s USING vec0(embedding float[%u] distance_metric=cosine);",
        pMemory->sVectorTableName,
        (unsigned)uVectorDim
    );
    iRc = xllm__memory_sqlite_exec(pMemory->pSqliteDb, sSql);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_meta_upsert_int_locked(pMemory, "embedding_dim", uVectorDim);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    pMemory->uVectorDim = uVectorDim;
    pMemory->bVectorTableReady = true;
    return SQLITE_OK;
}

static int xllm__memory_sqlite_delete_vectors_for_record_locked(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId
)
{
    sqlite3_stmt *pQueryStmt = NULL;
    sqlite3_stmt *pDeleteStmt = NULL;
    char sDeleteSql[256];
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !pMemory->bVectorTableReady || !pMemory->sVectorTableName || !sRecordId ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(
        pMemory->pSqliteDb,
        "SELECT rowid FROM xllm_memory_chunk WHERE namespace = ?1 AND scope = ?2 AND record_id = ?3;",
        -1,
        &pQueryStmt,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    snprintf(sDeleteSql, sizeof(sDeleteSql), "DELETE FROM %s WHERE rowid = ?1;", pMemory->sVectorTableName);
    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sDeleteSql, -1, &pDeleteStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        sqlite3_finalize(pQueryStmt);
        return iRc;
    }

    sqlite3_bind_text(pQueryStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_int(pQueryStmt, 2, (int)eScope);
    sqlite3_bind_text(pQueryStmt, 3, sRecordId, -1, SQLITE_TRANSIENT);
    while ( (iRc = sqlite3_step(pQueryStmt)) == SQLITE_ROW ) {
        sqlite3_int64 iRowId = sqlite3_column_int64(pQueryStmt, 0);
        sqlite3_reset(pDeleteStmt);
        sqlite3_clear_bindings(pDeleteStmt);
        sqlite3_bind_int64(pDeleteStmt, 1, iRowId);
        iRc = sqlite3_step(pDeleteStmt);
        if ( iRc != SQLITE_DONE ) {
            sqlite3_finalize(pQueryStmt);
            sqlite3_finalize(pDeleteStmt);
            return iRc;
        }
    }
    sqlite3_finalize(pQueryStmt);
    sqlite3_finalize(pDeleteStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_delete_sparse_postings_for_record_locked(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId
)
{
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !sRecordId ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(
        pMemory->pSqliteDb,
        "DELETE FROM xllm_memory_sparse_posting "
        "WHERE namespace = ?1 AND scope = ?2 AND record_id = ?3;",
        -1,
        &pStmt,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_int(pStmt, 2, (int)eScope);
    sqlite3_bind_text(pStmt, 3, sRecordId, -1, SQLITE_TRANSIENT);
    iRc = sqlite3_step(pStmt);
    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_insert_sparse_postings_locked(
    xllm_memory *pMemory,
    const xllm__memory_record_entry *pRecord,
    const xllm__memory_chunk_entry *pChunk
)
{
    sqlite3_stmt *pStmt = NULL;
    const char *p;
    char sToken[XLLM__MEMORY_SPARSE_MAX_TERM_BYTES];
    uint32 uTokenCount;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !pRecord || !pChunk || !pRecord->sRecordId || !pChunk->sText ) {
        return SQLITE_OK;
    }

    uTokenCount = xllm__memory_sparse_token_count(pChunk->sText);
    if ( uTokenCount == 0u ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(
        pMemory->pSqliteDb,
        "INSERT INTO xllm_memory_sparse_posting("
        "namespace, scope, record_id, chunk_index, term, term_count, token_count"
        ") VALUES(?1, ?2, ?3, ?4, ?5, 1, ?6) "
        "ON CONFLICT(namespace, scope, record_id, chunk_index, term) DO UPDATE SET "
        "term_count = term_count + 1, token_count = excluded.token_count;",
        -1,
        &pStmt,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }

    p = pChunk->sText;
    while ( xllm__memory_sparse_next_token(&p, sToken, sizeof(sToken)) ) {
        sqlite3_reset(pStmt);
        sqlite3_clear_bindings(pStmt);
        sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
        sqlite3_bind_int(pStmt, 2, (int)pRecord->eScope);
        sqlite3_bind_text(pStmt, 3, pRecord->sRecordId, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(pStmt, 4, (int)pChunk->uChunkIndex);
        sqlite3_bind_text(pStmt, 5, sToken, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(pStmt, 6, (int)uTokenCount);
        iRc = sqlite3_step(pStmt);
        if ( iRc != SQLITE_DONE ) {
            sqlite3_finalize(pStmt);
            return iRc;
        }
    }

    sqlite3_finalize(pStmt);
    return SQLITE_OK;
}

static int xllm__memory_sqlite_upsert_chunk_vector_locked(
    xllm_memory *pMemory,
    const xllm__memory_chunk_entry *pChunk
)
{
    sqlite3_stmt *pStmt = NULL;
    char sSql[256];
    char *sEmbeddingJson = NULL;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !pChunk || !pChunk->pfEmbedding || pChunk->uEmbeddingDim == 0u ) {
        return SQLITE_OK;
    }

    iRc = xllm__memory_sqlite_ensure_vector_table_locked(pMemory, pChunk->uEmbeddingDim);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    if ( !pMemory->bVectorTableReady ) {
        return SQLITE_OK;
    }

    sEmbeddingJson = xllm__memory_embedding_json_stringify(pChunk->pfEmbedding, pChunk->uEmbeddingDim);
    if ( !sEmbeddingJson ) {
        return SQLITE_NOMEM;
    }

    snprintf(
        sSql,
        sizeof(sSql),
        "INSERT INTO %s(rowid, embedding) VALUES(?1, ?2);",
        pMemory->sVectorTableName
    );
    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sSql, -1, &pStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        xrtFree(sEmbeddingJson);
        return iRc;
    }
    sqlite3_bind_int64(pStmt, 1, (sqlite3_int64)pChunk->iVectorRowId);
    sqlite3_bind_text(pStmt, 2, sEmbeddingJson, -1, SQLITE_TRANSIENT);
    iRc = sqlite3_step(pStmt);
    sqlite3_finalize(pStmt);
    xrtFree(sEmbeddingJson);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_query_vectors_locked(
    xllm_memory *pMemory,
    const float *pfQuery,
    uint32 uQueryDim,
    uint32 uMaxCandidates,
    xllm__memory_vector_candidate **ppCandidates,
    size_t *piCandidateCount
)
{
    sqlite3_stmt *pStmt = NULL;
    char sSql[320];
    char *sEmbeddingJson = NULL;
    int iRc;
    size_t iCapacity = 0u;

    if ( ppCandidates ) {
        *ppCandidates = NULL;
    }
    if ( piCandidateCount ) {
        *piCandidateCount = 0u;
    }
    if ( !pMemory || !pMemory->pSqliteDb || !pMemory->bVectorTableReady || !pMemory->sVectorTableName ||
         !pfQuery || uQueryDim == 0u || !ppCandidates || !piCandidateCount || uMaxCandidates == 0u ) {
        return SQLITE_OK;
    }
    if ( pMemory->uVectorDim > 0u && pMemory->uVectorDim != uQueryDim ) {
        return SQLITE_OK;
    }

    sEmbeddingJson = xllm__memory_embedding_json_stringify(pfQuery, uQueryDim);
    if ( !sEmbeddingJson ) {
        return SQLITE_NOMEM;
    }
    snprintf(
        sSql,
        sizeof(sSql),
        "SELECT rowid, distance FROM %s WHERE embedding MATCH ?1 AND k = ?2 ORDER BY distance ASC;",
        pMemory->sVectorTableName
    );
    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sSql, -1, &pStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        xrtFree(sEmbeddingJson);
        return iRc;
    }
    sqlite3_bind_text(pStmt, 1, sEmbeddingJson, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(pStmt, 2, (int)uMaxCandidates);

    while ( (iRc = sqlite3_step(pStmt)) == SQLITE_ROW ) {
        xllm__memory_vector_candidate tCandidate;
        double fDistance = sqlite3_column_double(pStmt, 1);
        memset(&tCandidate, 0, sizeof(tCandidate));
        tCandidate.iRowId = (int64)sqlite3_column_int64(pStmt, 0);
        tCandidate.fScore = 1.0 / (1.0 + (fDistance < 0.0 ? 0.0 : fDistance));
        if ( xllm__append_buffer(
                (void **)ppCandidates,
                sizeof(tCandidate),
                piCandidateCount,
                &iCapacity,
                &tCandidate
             ) != XRT_NET_OK ) {
            sqlite3_finalize(pStmt);
            xrtFree(sEmbeddingJson);
            if ( *ppCandidates ) {
                xrtFree(*ppCandidates);
                *ppCandidates = NULL;
            }
            *piCandidateCount = 0u;
            return SQLITE_NOMEM;
        }
    }
    sqlite3_finalize(pStmt);
    xrtFree(sEmbeddingJson);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_load_extension(xllm_memory *pMemory)
{
    int iRc;
    char *sError = NULL;
    char *sNormalizedPath = NULL;

    if ( !pMemory || !pMemory->pSqliteDb ) {
        return SQLITE_MISUSE;
    }
    if ( !pMemory->bLoadSqliteVectorExtension || !pMemory->sSqliteVectorExtensionPath || !pMemory->sSqliteVectorExtensionPath[0] ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_enable_load_extension(pMemory->pSqliteDb, 1);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    sNormalizedPath = xllm__memory_sqlite_normalize_path(pMemory->sSqliteVectorExtensionPath);
    if ( !sNormalizedPath ) {
        sqlite3_enable_load_extension(pMemory->pSqliteDb, 0);
        return SQLITE_NOMEM;
    }
    iRc = sqlite3_load_extension(pMemory->pSqliteDb, sNormalizedPath, NULL, &sError);
    if ( iRc != SQLITE_OK ) {
        if ( sError ) {
            sqlite3_free(sError);
            sError = NULL;
        }
        iRc = sqlite3_load_extension(pMemory->pSqliteDb, sNormalizedPath, "sqlite3_vec_init", &sError);
    }
    if ( sError ) {
        sqlite3_free(sError);
    }
    sqlite3_enable_load_extension(pMemory->pSqliteDb, 0);
    if ( iRc == SQLITE_OK ) {
        pMemory->bSqliteVectorExtensionLoaded = true;
    }
    xllm__free_cstr(&sNormalizedPath);
    return iRc;
}

static int xllm__memory_sqlite_load_chunks(
    xllm_memory *pMemory,
    xllm__memory_record_entry *pRecord
)
{
    static const char *sSql =
        "SELECT rowid, chunk_id, chunk_index, text_body, embedding_blob, embedding_dim, "
        "memory_profile_id, chunk_profile_id, retrieval_profile_id, embed_profile_id, index_profile_id, profile_version, "
        "content_hash, start_byte, end_byte, previous_chunk_id, next_chunk_id "
        "FROM xllm_memory_chunk "
        "WHERE namespace = ?1 AND scope = ?2 AND record_id = ?3 "
        "ORDER BY chunk_index ASC;";
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !pRecord || !pRecord->sRecordId ) {
        return SQLITE_MISUSE;
    }

    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sSql, -1, &pStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }

    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_int(pStmt, 2, (int)pRecord->eScope);
    sqlite3_bind_text(pStmt, 3, pRecord->sRecordId, -1, SQLITE_TRANSIENT);

    while ( (iRc = sqlite3_step(pStmt)) == SQLITE_ROW ) {
        xllm__memory_chunk_entry tChunk;
        memset(&tChunk, 0, sizeof(tChunk));

        tChunk.iVectorRowId = (int64)sqlite3_column_int64(pStmt, 0);
        tChunk.sChunkId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 1));
        tChunk.uChunkIndex = (uint32)sqlite3_column_int(pStmt, 2);
        tChunk.sText = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 3));
        tChunk.uEmbeddingDim = (uint32)sqlite3_column_int(pStmt, 5);
        tChunk.sMemoryProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 6));
        tChunk.sChunkProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 7));
        tChunk.sRetrievalProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 8));
        tChunk.sEmbedProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 9));
        tChunk.sIndexProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 10));
        tChunk.uProfileVersion = (uint32)sqlite3_column_int(pStmt, 11);
        tChunk.uContentHash = (uint64)sqlite3_column_int64(pStmt, 12);
        tChunk.iStartByte = (size_t)sqlite3_column_int64(pStmt, 13);
        tChunk.iEndByte = (size_t)sqlite3_column_int64(pStmt, 14);
        tChunk.sPreviousChunkId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 15));
        tChunk.sNextChunkId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 16));
        if ( tChunk.uContentHash == 0u ) {
            tChunk.uContentHash = xllm__memory_hash_text(tChunk.sText);
        }
        if ( tChunk.uEmbeddingDim > 0u ) {
            const void *pBlob = sqlite3_column_blob(pStmt, 4);
            int iBlobBytes = sqlite3_column_bytes(pStmt, 4);
            if ( pBlob && iBlobBytes == (int)(tChunk.uEmbeddingDim * (uint32)sizeof(float)) ) {
                tChunk.pfEmbedding = (float *)xrtCalloc((size_t)tChunk.uEmbeddingDim, sizeof(float));
                if ( !tChunk.pfEmbedding ) {
                    xllm__memory_chunk_free(&tChunk);
                    sqlite3_finalize(pStmt);
                    return SQLITE_NOMEM;
                }
                memcpy(tChunk.pfEmbedding, pBlob, (size_t)iBlobBytes);
            } else {
                tChunk.uEmbeddingDim = 0u;
            }
        }
        if ( !tChunk.sChunkId || !tChunk.sText ) {
            xllm__memory_chunk_free(&tChunk);
            sqlite3_finalize(pStmt);
            return SQLITE_NOMEM;
        }
        if ( xllm__memory_chunk_assign_default_profiles(pMemory, pRecord, &tChunk) != XRT_NET_OK ) {
            xllm__memory_chunk_free(&tChunk);
            sqlite3_finalize(pStmt);
            return SQLITE_NOMEM;
        }
        if ( xllm__append_buffer(
                (void **)&pRecord->pChunks,
                sizeof(tChunk),
                &pRecord->iChunkCount,
                &pRecord->iChunkCapacity,
                &tChunk
             ) != XRT_NET_OK ) {
            xllm__memory_chunk_free(&tChunk);
            sqlite3_finalize(pStmt);
            return SQLITE_NOMEM;
        }
    }
    if ( xllm__memory_record_assign_chunk_adjacency(pRecord) != XRT_NET_OK ) {
        sqlite3_finalize(pStmt);
        return SQLITE_NOMEM;
    }

    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_load_records(xllm_memory *pMemory)
{
    static const char *sSql =
        "SELECT scope, record_id, title, source_uri, text_body, metadata_json, vendor_extra_json, "
        "memory_profile_id, retrieval_profile_id, embed_profile_id, index_profile_id, profile_version "
        "FROM xllm_memory_record "
        "WHERE namespace = ?1 "
        "ORDER BY scope ASC, record_id ASC;";
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sSql, -1, &pStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }

    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    while ( (iRc = sqlite3_step(pStmt)) == SQLITE_ROW ) {
        xllm__memory_record_entry tRecord;
        int iChunkRc;

        memset(&tRecord, 0, sizeof(tRecord));
        tRecord.eScope = (xllm_memory_scope)sqlite3_column_int(pStmt, 0);
        tRecord.sRecordId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 1));
        tRecord.sTitle = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 2));
        tRecord.sSourceUri = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 3));
        tRecord.sText = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 4));
        tRecord.tMetadata = xllm__memory_json_parse((const char *)sqlite3_column_text(pStmt, 5));
        tRecord.tVendorExtra = xllm__memory_json_parse((const char *)sqlite3_column_text(pStmt, 6));
        tRecord.sMemoryProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 7));
        tRecord.sRetrievalProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 8));
        tRecord.sEmbedProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 9));
        tRecord.sIndexProfileId = xllm__dup_cstr((const char *)sqlite3_column_text(pStmt, 10));
        tRecord.uProfileVersion = (uint32)sqlite3_column_int(pStmt, 11);
        if ( !tRecord.sRecordId || !tRecord.sText ) {
            xllm__memory_record_free(&tRecord);
            sqlite3_finalize(pStmt);
            return SQLITE_NOMEM;
        }
        if ( xllm__memory_record_assign_default_profiles(pMemory, &tRecord) != XRT_NET_OK ) {
            xllm__memory_record_free(&tRecord);
            sqlite3_finalize(pStmt);
            return SQLITE_NOMEM;
        }

        iChunkRc = xllm__memory_sqlite_load_chunks(pMemory, &tRecord);
        if ( iChunkRc != SQLITE_OK ) {
            xllm__memory_record_free(&tRecord);
            sqlite3_finalize(pStmt);
            return iChunkRc;
        }
        if ( xllm__append_buffer(
                (void **)&pMemory->pRecords,
                sizeof(tRecord),
                &pMemory->iRecordCount,
                &pMemory->iRecordCapacity,
                &tRecord
             ) != XRT_NET_OK ) {
            xllm__memory_record_free(&tRecord);
            sqlite3_finalize(pStmt);
            return SQLITE_NOMEM;
        }
    }

    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_open(xllm_memory *pMemory)
{
    int iRc;

    if ( !pMemory || !pMemory->sSqlitePath || !pMemory->sSqlitePath[0] ) {
        return SQLITE_OK;
    }

    iRc = sqlite3_open_v2(
        pMemory->sSqlitePath,
        &pMemory->pSqliteDb,
        SQLITE_OPEN_CREATE | SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX,
        NULL
    );
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }

    sqlite3_busy_timeout(pMemory->pSqliteDb, 5000);
    iRc = xllm__memory_sqlite_create_schema(pMemory->pSqliteDb);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_sync_profile_meta_locked(pMemory);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_load_extension(pMemory);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    if ( pMemory->bSqliteVectorExtensionLoaded ) {
        iRc = xllm__memory_sqlite_meta_get_int_locked(pMemory, "embedding_dim", &pMemory->uVectorDim);
        if ( iRc != SQLITE_OK ) {
            return iRc;
        }
        if ( pMemory->uVectorDim > 0u ) {
            iRc = xllm__memory_sqlite_ensure_vector_table_locked(pMemory, pMemory->uVectorDim);
            if ( iRc != SQLITE_OK ) {
                return iRc;
            }
        }
    }
    return xllm__memory_sqlite_load_records(pMemory);
}

static void xllm__memory_sqlite_close(xllm_memory *pMemory)
{
    if ( pMemory && pMemory->pSqliteDb ) {
        sqlite3_close(pMemory->pSqliteDb);
        pMemory->pSqliteDb = NULL;
    }
}

static int xllm__memory_sqlite_delete_record_locked(
    xllm_memory *pMemory,
    xllm_memory_scope eScope,
    const char *sRecordId
)
{
    static const char *sSql =
        "DELETE FROM xllm_memory_record "
        "WHERE namespace = ?1 AND scope = ?2 AND record_id = ?3;";
    sqlite3_stmt *pStmt = NULL;
    int iRc;

    if ( !pMemory || !pMemory->pSqliteDb || !sRecordId ) {
        return SQLITE_OK;
    }
    iRc = xllm__memory_sqlite_delete_vectors_for_record_locked(pMemory, eScope, sRecordId);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    iRc = xllm__memory_sqlite_delete_sparse_postings_for_record_locked(pMemory, eScope, sRecordId);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }

    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sSql, -1, &pStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        return iRc;
    }
    sqlite3_bind_text(pStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_int(pStmt, 2, (int)eScope);
    sqlite3_bind_text(pStmt, 3, sRecordId, -1, SQLITE_TRANSIENT);
    iRc = sqlite3_step(pStmt);
    sqlite3_finalize(pStmt);
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}

static int xllm__memory_sqlite_persist_record_locked(
    xllm_memory *pMemory,
    const xllm__memory_record_entry *pRecord
)
{
    static const char *sInsertRecordSql =
        "INSERT INTO xllm_memory_record("
        "namespace, scope, record_id, title, source_uri, text_body, metadata_json, vendor_extra_json, "
        "memory_profile_id, retrieval_profile_id, embed_profile_id, index_profile_id, profile_version, updated_at"
        ") VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, CURRENT_TIMESTAMP);";
    static const char *sInsertChunkSql =
        "INSERT INTO xllm_memory_chunk("
        "namespace, scope, record_id, chunk_index, chunk_id, text_body, embedding_blob, embedding_dim, "
        "memory_profile_id, chunk_profile_id, retrieval_profile_id, embed_profile_id, index_profile_id, profile_version, "
        "content_hash, start_byte, end_byte, previous_chunk_id, next_chunk_id"
        ") VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18, ?19);";
    sqlite3_stmt *pRecordStmt = NULL;
    sqlite3_stmt *pChunkStmt = NULL;
    char *sMetadataJson = NULL;
    char *sVendorExtraJson = NULL;
    int iRc;
    size_t i;

    if ( !pMemory || !pRecord || !pMemory->pSqliteDb ) {
        return SQLITE_OK;
    }

    sMetadataJson = xllm__memory_json_stringify(pRecord->tMetadata);
    sVendorExtraJson = xllm__memory_json_stringify(pRecord->tVendorExtra);

    iRc = xllm__memory_sqlite_exec(pMemory->pSqliteDb, "BEGIN IMMEDIATE TRANSACTION;");
    if ( iRc != SQLITE_OK ) {
        goto cleanup;
    }

    iRc = xllm__memory_sqlite_delete_record_locked(pMemory, pRecord->eScope, pRecord->sRecordId);
    if ( iRc != SQLITE_OK ) {
        goto rollback;
    }

    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sInsertRecordSql, -1, &pRecordStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        goto rollback;
    }
    sqlite3_bind_text(pRecordStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
    sqlite3_bind_int(pRecordStmt, 2, (int)pRecord->eScope);
    sqlite3_bind_text(pRecordStmt, 3, pRecord->sRecordId, -1, SQLITE_TRANSIENT);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 4, pRecord->sTitle);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 5, pRecord->sSourceUri);
    sqlite3_bind_text(pRecordStmt, 6, pRecord->sText, -1, SQLITE_TRANSIENT);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 7, sMetadataJson);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 8, sVendorExtraJson);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 9, pRecord->sMemoryProfileId);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 10, pRecord->sRetrievalProfileId);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 11, pRecord->sEmbedProfileId);
    xllm__memory_sqlite_bind_nullable_text(pRecordStmt, 12, pRecord->sIndexProfileId);
    sqlite3_bind_int(pRecordStmt, 13, (int)pRecord->uProfileVersion);
    iRc = sqlite3_step(pRecordStmt);
    if ( iRc != SQLITE_DONE ) {
        goto rollback;
    }
    sqlite3_finalize(pRecordStmt);
    pRecordStmt = NULL;

    iRc = sqlite3_prepare_v2(pMemory->pSqliteDb, sInsertChunkSql, -1, &pChunkStmt, NULL);
    if ( iRc != SQLITE_OK ) {
        goto rollback;
    }
    for ( i = 0u; i < pRecord->iChunkCount; ++i ) {
        sqlite3_reset(pChunkStmt);
        sqlite3_clear_bindings(pChunkStmt);
        sqlite3_bind_text(pChunkStmt, 1, xllm__memory_namespace_key(pMemory), -1, SQLITE_STATIC);
        sqlite3_bind_int(pChunkStmt, 2, (int)pRecord->eScope);
        sqlite3_bind_text(pChunkStmt, 3, pRecord->sRecordId, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(pChunkStmt, 4, (int)pRecord->pChunks[i].uChunkIndex);
        sqlite3_bind_text(pChunkStmt, 5, pRecord->pChunks[i].sChunkId, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(pChunkStmt, 6, pRecord->pChunks[i].sText, -1, SQLITE_TRANSIENT);
        xllm__memory_sqlite_bind_nullable_embedding(
            pChunkStmt,
            7,
            8,
            pRecord->pChunks[i].pfEmbedding,
            pRecord->pChunks[i].uEmbeddingDim
        );
        xllm__memory_sqlite_bind_nullable_text(pChunkStmt, 9, pRecord->pChunks[i].sMemoryProfileId);
        xllm__memory_sqlite_bind_nullable_text(pChunkStmt, 10, pRecord->pChunks[i].sChunkProfileId);
        xllm__memory_sqlite_bind_nullable_text(pChunkStmt, 11, pRecord->pChunks[i].sRetrievalProfileId);
        xllm__memory_sqlite_bind_nullable_text(pChunkStmt, 12, pRecord->pChunks[i].sEmbedProfileId);
        xllm__memory_sqlite_bind_nullable_text(pChunkStmt, 13, pRecord->pChunks[i].sIndexProfileId);
        sqlite3_bind_int(pChunkStmt, 14, (int)pRecord->pChunks[i].uProfileVersion);
        sqlite3_bind_int64(pChunkStmt, 15, (sqlite3_int64)pRecord->pChunks[i].uContentHash);
        sqlite3_bind_int64(pChunkStmt, 16, (sqlite3_int64)pRecord->pChunks[i].iStartByte);
        sqlite3_bind_int64(pChunkStmt, 17, (sqlite3_int64)pRecord->pChunks[i].iEndByte);
        xllm__memory_sqlite_bind_nullable_text(pChunkStmt, 18, pRecord->pChunks[i].sPreviousChunkId);
        xllm__memory_sqlite_bind_nullable_text(pChunkStmt, 19, pRecord->pChunks[i].sNextChunkId);
        iRc = sqlite3_step(pChunkStmt);
        if ( iRc != SQLITE_DONE ) {
            goto rollback;
        }
        pRecord->pChunks[i].iVectorRowId = (int64)sqlite3_last_insert_rowid(pMemory->pSqliteDb);
        iRc = xllm__memory_sqlite_upsert_chunk_vector_locked(pMemory, &pRecord->pChunks[i]);
        if ( iRc != SQLITE_OK ) {
            goto rollback;
        }
        iRc = xllm__memory_sqlite_insert_sparse_postings_locked(pMemory, pRecord, &pRecord->pChunks[i]);
        if ( iRc != SQLITE_OK ) {
            goto rollback;
        }
    }

    sqlite3_finalize(pChunkStmt);
    pChunkStmt = NULL;
    iRc = xllm__memory_sqlite_exec(pMemory->pSqliteDb, "COMMIT;");
    if ( iRc != SQLITE_OK ) {
        goto rollback;
    }
    goto cleanup;

rollback:
    xllm__memory_sqlite_exec(pMemory->pSqliteDb, "ROLLBACK;");

cleanup:
    if ( pRecordStmt ) {
        sqlite3_finalize(pRecordStmt);
    }
    if ( pChunkStmt ) {
        sqlite3_finalize(pChunkStmt);
    }
    if ( sMetadataJson ) {
        xrtFree(sMetadataJson);
    }
    if ( sVendorExtraJson ) {
        xrtFree(sVendorExtraJson);
    }
    return iRc == SQLITE_DONE ? SQLITE_OK : iRc;
}
