#include "xllm_session_internal.h"

static bool xllm_session__journal_prefix(xllm_session_buf* pRecord,
    const xllm_session* pSession, const char* sOperation)
{
    if ( pSession->uJournalSequence == UINT64_MAX ) { return false; }
    return xllm_session__buf_cstr(pRecord,
            "{\"format\":\"xllm-session-journal\",\"version\":1,\"journal_sequence\":") &&
        xllm_session__buf_u64(pRecord, pSession->uJournalSequence + 1u) &&
        xllm_session__buf_cstr(pRecord, ",\"operation\":") &&
        xllm_session__json_string(pRecord, sOperation);
}

static bool xllm_session__journal_write(xllm_session* pSession, xllm_session_buf* pRecord)
{
    int iWritten;
    bool bJournalExisted;
    size_t iOriginalSize;
    if ( !pSession->sJournalPath ) { return true; }
    if ( pSession->uJournalSequence == UINT64_MAX ||
         !xllm_session__buf_cstr(pRecord, "}\n") || pRecord->iLen > INT_MAX ) {
        return false;
    }
    bJournalExisted = xrtFileExists((str)pSession->sJournalPath);
    iOriginalSize = bJournalExisted ? xrtFileGetSize((str)pSession->sJournalPath) : 0u;
    iWritten = xrtFileAppend((str)pSession->sJournalPath, (str)pRecord->pData, pRecord->iLen, 65001);
    if ( iWritten <= 0 || (size_t)iWritten != pRecord->iLen ) {
        if ( xrtFileExists((str)pSession->sJournalPath) ) {
            if ( iOriginalSize ) (void)xrtFileSetSize((str)pSession->sJournalPath, iOriginalSize);
            else (void)xrtFileDelete((str)pSession->sJournalPath);
        }
        return false;
    }
    ++pSession->uJournalSequence;
    return true;
}

bool xllm_session__journal_append_turn(xllm_session* pSession, uint64_t uTurn)
{
    xllm_session_buf tRecord = {0};
    bool bOk;
    if ( !pSession || !pSession->sJournalPath ) { return pSession != NULL; }
    bOk = xllm_session__journal_prefix(&tRecord, pSession, "begin_turn") &&
        xllm_session__buf_cstr(&tRecord, ",\"turn\":") &&
        xllm_session__buf_u64(&tRecord, uTurn) &&
        xllm_session__journal_write(pSession, &tRecord);
    xllm_session__buf_unit(&tRecord);
    return bOk;
}

bool xllm_session__journal_append_entry(xllm_session* pSession, const xllm_session_entry* pEntry)
{
    xllm_session_buf tRecord = {0};
    bool bOk;
    if ( !pSession || !pEntry || !pSession->sJournalPath ) { return pSession != NULL && pEntry != NULL; }
    bOk = xllm_session__journal_prefix(&tRecord, pSession, "add_message") &&
        xllm_session__buf_cstr(&tRecord, ",\"entry\":") &&
        xllm_session__write_entry(&tRecord, pEntry) &&
        xllm_session__journal_write(pSession, &tRecord);
    xllm_session__buf_unit(&tRecord);
    return bOk;
}

bool xllm_session__journal_append_compaction(xllm_session* pSession, uint64_t uThroughSequence,
    uint64_t uCompactionCount, const char* sSummary)
{
    xllm_session_buf tRecord = {0};
    bool bOk;
    if ( !pSession || !sSummary || !pSession->sJournalPath ) { return pSession != NULL && sSummary != NULL; }
    bOk = xllm_session__journal_prefix(&tRecord, pSession, "compact") &&
        xllm_session__buf_cstr(&tRecord, ",\"through_sequence\":") &&
        xllm_session__buf_u64(&tRecord, uThroughSequence) &&
        xllm_session__buf_cstr(&tRecord, ",\"compaction_count\":") &&
        xllm_session__buf_u64(&tRecord, uCompactionCount) &&
        xllm_session__buf_cstr(&tRecord, ",\"summary\":") &&
        xllm_session__json_string(&tRecord, sSummary) &&
        xllm_session__journal_write(pSession, &tRecord);
    xllm_session__buf_unit(&tRecord);
    return bOk;
}

static bool xllm_session__replay_message(xllm_session* pSession, xvalue tRoot)
{
    xvalue tEntry = xllm_session__json_get(tRoot, "entry");
    xllm_message tMessage;
    uint64_t uTurn;
    uint64_t uSequence;
    uint32_t uFlags;
    if ( !tEntry || !xvoIsTable(tEntry) ) { return false; }
    uTurn = xllm_session__json_u64(tEntry, "turn", UINT64_MAX);
    uSequence = xllm_session__json_u64(tEntry, "sequence", 0u);
    uFlags = (uint32_t)xllm_session__json_u64(tEntry, "flags", 0u);
    if ( uTurn > pSession->uCurrentTurn || uSequence == 0u ||
         uSequence != pSession->uNextSequence ||
         !xllm_session__load_message(&tMessage, tEntry) ) {
        return false;
    }
    if ( !xllmSessionAddMessage(pSession, uTurn, &tMessage, uFlags) ) {
        xllmMessageUnit(&tMessage);
        return false;
    }
    xllmMessageUnit(&tMessage);
    return true;
}

static bool xllm_session__replay_compaction(xllm_session* pSession, xvalue tRoot)
{
    uint64_t uThrough = xllm_session__json_u64(tRoot, "through_sequence", 0u);
    uint64_t uCount = xllm_session__json_u64(tRoot, "compaction_count", 0u);
    const char* sSummary = xllm_session__json_text(tRoot, "summary");
    char* sCopy;
    if ( !sSummary || !sSummary[0] || uThrough <= pSession->uCompactedThrough ||
         uThrough >= pSession->uNextSequence || uCount != pSession->uCompactionCount + 1u ||
         xllmEstimateTextTokens(sSummary) > pSession->tConfig.uSummaryMaxTokens ) {
        return false;
    }
    sCopy = xllm_session__strdup(sSummary);
    if ( !sCopy ) { return false; }
    free(pSession->sSummary);
    pSession->sSummary = sCopy;
    pSession->uCompactedThrough = uThrough;
    pSession->uCompactionCount = uCount;
    return true;
}

static bool xllm_session__replay_record(xllm_session* pSession, const char* pData,
    size_t iLen, xllm_error* pError)
{
    char* sRecord = (char*)malloc(iLen + 1u);
    xvalue tRoot;
    uint64_t uSequence = 0u;
    const char* sFormat = NULL;
    const char* sOperation = NULL;
    bool bOk = false;
    if ( !sRecord ) {
        xllm_session__error(pError, XLLM_ERROR_OUT_OF_MEMORY, "failed to buffer a session journal record");
        return false;
    }
    memcpy(sRecord, pData, iLen);
    sRecord[iLen] = '\0';
    tRoot = xrtParseJSON((str)sRecord, iLen);
    free(sRecord);
    if ( !tRoot || !xvoIsTable(tRoot) ) { goto invalid; }
    sFormat = xllm_session__json_text(tRoot, "format");
    sOperation = xllm_session__json_text(tRoot, "operation");
    uSequence = xllm_session__json_u64(tRoot, "journal_sequence", 0u);
    if ( !sFormat || strcmp(sFormat, "xllm-session-journal") != 0 ||
         xllm_session__json_u64(tRoot, "version", 0u) != 1u || !sOperation || uSequence == 0u ) {
        goto invalid;
    }
    if ( uSequence <= pSession->uJournalSequence ) {
        xvoUnref(tRoot);
        return true;
    }
    if ( pSession->uJournalSequence == UINT64_MAX || uSequence != pSession->uJournalSequence + 1u ) {
        goto invalid;
    }
    if ( strcmp(sOperation, "begin_turn") == 0 ) {
        uint64_t uTurn = xllm_session__json_u64(tRoot, "turn", 0u);
        bOk = uTurn == pSession->uCurrentTurn + 1u && xllmSessionBeginTurn(pSession) == uTurn;
    } else if ( strcmp(sOperation, "add_message") == 0 ) {
        bOk = xllm_session__replay_message(pSession, tRoot);
    } else if ( strcmp(sOperation, "compact") == 0 ) {
        bOk = xllm_session__replay_compaction(pSession, tRoot);
    }
    if ( !bOk ) { goto invalid; }
    pSession->uJournalSequence = uSequence;
    xvoUnref(tRoot);
    return true;
invalid:
    {
        char sMessage[256];
        (void)snprintf(sMessage, sizeof(sMessage),
            "invalid session journal record: sequence=%llu expected=%llu operation=%s turn=%llu next_message=%llu",
            (unsigned long long)uSequence,
            (unsigned long long)(pSession->uJournalSequence == UINT64_MAX ? UINT64_MAX : pSession->uJournalSequence + 1u),
            sOperation ? sOperation : "unknown",
            (unsigned long long)pSession->uCurrentTurn,
            (unsigned long long)pSession->uNextSequence);
        xllm_session__error(pError, XLLM_ERROR_PARSE, sMessage);
    }
    if ( tRoot ) { xvoUnref(tRoot); }
    return false;
}

static bool xllm_session__replay_journal(xllm_session* pSession, const char* sJournalPath,
    xllm_error* pError)
{
    char* pData;
    size_t iLen = 0u;
    size_t iOffset = 0u;
    if ( !xrtFileExists((str)sJournalPath) || xrtFileGetSize((str)sJournalPath) == 0u ) { return true; }
    pData = (char*)xrtFileReadAll((str)sJournalPath, 65001, &iLen);
    if ( !pData ) {
        xllm_session__error(pError, XLLM_ERROR_NETWORK, "failed to read session journal");
        return false;
    }
    while ( iOffset < iLen ) {
        char* pEnd = (char*)memchr(pData + iOffset, '\n', iLen - iOffset);
        size_t iRecordLen;
        if ( !pEnd ) { break; }
        iRecordLen = (size_t)(pEnd - (pData + iOffset));
        if ( iRecordLen && pData[iOffset + iRecordLen - 1u] == '\r' ) { --iRecordLen; }
        if ( iRecordLen && !xllm_session__replay_record(pSession, pData + iOffset, iRecordLen, pError) ) {
            xrtFree(pData);
            return false;
        }
        iOffset = (size_t)(pEnd - pData) + 1u;
    }
    if ( iOffset < iLen && !xrtFileSetSize((str)sJournalPath, iOffset) ) {
        xrtFree(pData);
        xllm_session__error(pError, XLLM_ERROR_NETWORK,
            "failed to discard an incomplete session journal tail");
        return false;
    }
    xrtFree(pData);
    return true;
}

static bool xllm_session__set_journal_path(xllm_session* pSession, const char* sJournalPath,
    xllm_error* pError)
{
    char* sCopy;
    if ( !pSession || !sJournalPath || !sJournalPath[0] ) {
        xllm_session__error(pError, XLLM_ERROR_INVALID_ARGUMENT, "session and journal path are required");
        return false;
    }
    sCopy = xllm_session__strdup(sJournalPath);
    if ( !sCopy ) {
        xllm_session__error(pError, XLLM_ERROR_OUT_OF_MEMORY, "failed to store session journal path");
        return false;
    }
    free(pSession->sJournalPath);
    pSession->sJournalPath = sCopy;
    return true;
}

bool xllmSessionEnableJournal(xllm_session* pSession, const char* sJournalPath, xllm_error* pError)
{
    if ( pError ) { xllmErrorInit(pError); }
    if ( sJournalPath && sJournalPath[0] && xrtFileExists((str)sJournalPath) &&
         xrtFileGetSize((str)sJournalPath) != 0u ) {
        xllm_session__error(pError, XLLM_ERROR_INVALID_ARGUMENT,
            "journal is not empty; recover it instead of attaching it directly");
        return false;
    }
    return xllm_session__set_journal_path(pSession, sJournalPath, pError);
}

void xllmSessionDisableJournal(xllm_session* pSession)
{
    if ( !pSession ) { return; }
    free(pSession->sJournalPath);
    pSession->sJournalPath = NULL;
}

const char* xllmSessionJournalPath(const xllm_session* pSession)
{
    return pSession ? pSession->sJournalPath : NULL;
}

bool xllmSessionCheckpoint(xllm_session* pSession, const char* sSnapshotPath, xllm_error* pError)
{
    if ( pError ) { xllmErrorInit(pError); }
    if ( !pSession || !sSnapshotPath || !sSnapshotPath[0] ) {
        xllm_session__error(pError, XLLM_ERROR_INVALID_ARGUMENT, "session and snapshot path are required");
        return false;
    }
    if ( !xllmSessionSave(pSession, sSnapshotPath, pError) ) { return false; }
    if ( pSession->sJournalPath && xrtFileExists((str)pSession->sJournalPath) &&
         !xrtFileDelete((str)pSession->sJournalPath) ) {
        xllm_session__error(pError, XLLM_ERROR_NETWORK,
            "session checkpoint is durable but covered journal records could not be removed");
        return false;
    }
    return true;
}

xllm_session* xllmSessionRecover(const char* sSnapshotPath, const char* sJournalPath,
    const xllm_session_config* pConfigIfNew, xllm_error* pError)
{
    xllm_session* pSession;
    if ( pError ) { xllmErrorInit(pError); }
    if ( !sSnapshotPath || !sSnapshotPath[0] || !sJournalPath || !sJournalPath[0] ) {
        xllm_session__error(pError, XLLM_ERROR_INVALID_ARGUMENT,
            "snapshot and journal paths are required for recovery");
        return NULL;
    }
    if ( xrtFileExists((str)sSnapshotPath) ) {
        pSession = xllmSessionLoad(sSnapshotPath, pError);
    } else {
        pSession = xllmSessionCreate(pConfigIfNew, pError);
    }
    if ( !pSession ) { return NULL; }
    if ( !xllm_session__replay_journal(pSession, sJournalPath, pError) ||
         !xllm_session__set_journal_path(pSession, sJournalPath, pError) ) {
        xllmSessionDestroy(pSession);
        return NULL;
    }
    return pSession;
}
