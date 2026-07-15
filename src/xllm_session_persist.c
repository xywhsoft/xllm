#include "xllm_session_internal.h"

static bool xllm_session__buf_double(xllm_session_buf* pBuf, double fValue)
{
    char sValue[64];
    (void)snprintf(sValue, sizeof(sValue), "%.17g", fValue);
    return xllm_session__buf_cstr(pBuf, sValue);
}

static bool xllm_session__write_tool_call(xllm_session_buf* pJson, const xllm_tool_call* pCall)
{
    return xllm_session__buf_cstr(pJson, "{\"id\":") &&
        xllm_session__json_string(pJson, pCall->sId) &&
        xllm_session__buf_cstr(pJson, ",\"name\":") &&
        xllm_session__json_string(pJson, pCall->sName) &&
        xllm_session__buf_cstr(pJson, ",\"arguments\":") &&
        xllm_session__json_string(pJson, pCall->sArgumentsJson) &&
        xllm_session__buf_char(pJson, '}');
}

bool xllm_session__write_entry(xllm_session_buf* pJson, const xllm_session_entry* pEntry)
{
    size_t i;
    if ( !xllm_session__buf_cstr(pJson, "{\"sequence\":") ||
         !xllm_session__buf_u64(pJson, pEntry->uSequence) ||
         !xllm_session__buf_cstr(pJson, ",\"turn\":") ||
         !xllm_session__buf_u64(pJson, pEntry->uTurn) ||
         !xllm_session__buf_cstr(pJson, ",\"flags\":") ||
         !xllm_session__buf_u64(pJson, pEntry->uFlags) ||
         !xllm_session__buf_cstr(pJson, ",\"role\":") ||
         !xllm_session__buf_u64(pJson, (uint64_t)pEntry->tMessage.eRole) ||
         !xllm_session__buf_cstr(pJson, ",\"content\":") ) return false;
    if ( pEntry->tMessage.sContent ) {
        if ( !xllm_session__json_string(pJson, pEntry->tMessage.sContent) ) return false;
    } else if ( !xllm_session__buf_cstr(pJson, "null") ) return false;
    if ( !xllm_session__buf_cstr(pJson, ",\"reasoning\":") ) return false;
    if ( pEntry->tMessage.sReasoningContent ) {
        if ( !xllm_session__json_string(pJson, pEntry->tMessage.sReasoningContent) ) return false;
    } else if ( !xllm_session__buf_cstr(pJson, "null") ) return false;
    if ( !xllm_session__buf_cstr(pJson, ",\"tool_call_id\":") ) return false;
    if ( pEntry->tMessage.sToolCallId ) {
        if ( !xllm_session__json_string(pJson, pEntry->tMessage.sToolCallId) ) return false;
    } else if ( !xllm_session__buf_cstr(pJson, "null") ) return false;
    if ( !xllm_session__buf_cstr(pJson, ",\"tool_calls\":[") ) return false;
    for ( i = 0u; i < pEntry->tMessage.iToolCallCount; ++i ) {
        if ( i && !xllm_session__buf_char(pJson, ',') ) return false;
        if ( !xllm_session__write_tool_call(pJson, &pEntry->tMessage.pToolCalls[i]) ) return false;
    }
    return xllm_session__buf_cstr(pJson, "]}");
}

bool xllmSessionSave(const xllm_session* pSession, const char* sPath, xllm_error* pError)
{
    xllm_session_buf tJson = {0};
    char* sJson = NULL;
    size_t i;
    bool bOk = false;
    if ( pError ) { xllmErrorInit(pError); }
    if ( !pSession || !sPath || !sPath[0] ) {
        xllm_session__error(pError, XLLM_ERROR_INVALID_ARGUMENT, "session path is required");
        return false;
    }
    if ( !xllm_session__buf_cstr(&tJson, "{\"format\":\"xllm-session\",\"version\":1,\"config\":{\"context_window_tokens\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uContextWindowTokens) ||
         !xllm_session__buf_cstr(&tJson, ",\"max_output_tokens\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uMaxOutputTokens) ||
         !xllm_session__buf_cstr(&tJson, ",\"output_reserve_tokens\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uOutputReserveTokens) ||
         !xllm_session__buf_cstr(&tJson, ",\"safety_reserve_tokens\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uSafetyReserveTokens) ||
         !xllm_session__buf_cstr(&tJson, ",\"recent_turns_to_keep\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uRecentTurnsToKeep) ||
         !xllm_session__buf_cstr(&tJson, ",\"tool_prune_bytes\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uToolPruneBytes) ||
         !xllm_session__buf_cstr(&tJson, ",\"summary_max_tokens\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uSummaryMaxTokens) ||
         !xllm_session__buf_cstr(&tJson, ",\"summary_min_tokens\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uSummaryMinTokens) ||
         !xllm_session__buf_cstr(&tJson, ",\"compaction_required_sections\":") ||
         !xllm_session__buf_u64(&tJson, pSession->tConfig.uCompactionRequiredSections) ||
         !xllm_session__buf_cstr(&tJson, ",\"prune_trigger\":") ||
         !xllm_session__buf_double(&tJson, pSession->tConfig.fPruneTrigger) ||
         !xllm_session__buf_cstr(&tJson, ",\"compact_trigger\":") ||
         !xllm_session__buf_double(&tJson, pSession->tConfig.fCompactTrigger) ||
         !xllm_session__buf_cstr(&tJson, "},\"next_sequence\":") ||
         !xllm_session__buf_u64(&tJson, pSession->uNextSequence) ||
         !xllm_session__buf_cstr(&tJson, ",\"journal_sequence\":") ||
         !xllm_session__buf_u64(&tJson, pSession->uJournalSequence) ||
         !xllm_session__buf_cstr(&tJson, ",\"current_turn\":") ||
         !xllm_session__buf_u64(&tJson, pSession->uCurrentTurn) ||
         !xllm_session__buf_cstr(&tJson, ",\"compacted_through\":") ||
         !xllm_session__buf_u64(&tJson, pSession->uCompactedThrough) ||
         !xllm_session__buf_cstr(&tJson, ",\"compaction_count\":") ||
         !xllm_session__buf_u64(&tJson, pSession->uCompactionCount) ||
         !xllm_session__buf_cstr(&tJson, ",\"summary\":") ) goto oom;
    if ( pSession->sSummary ) {
        if ( !xllm_session__json_string(&tJson, pSession->sSummary) ) goto oom;
    } else if ( !xllm_session__buf_cstr(&tJson, "null") ) goto oom;
    if ( !xllm_session__buf_cstr(&tJson, ",\"entries\":[") ) goto oom;
    for ( i = 0u; i < pSession->iEntryCount; ++i ) {
        if ( i && !xllm_session__buf_char(&tJson, ',') ) goto oom;
        if ( !xllm_session__write_entry(&tJson, &pSession->pEntries[i]) ) goto oom;
    }
    if ( !xllm_session__buf_cstr(&tJson, "]}") ) goto oom;
    sJson = xllm_session__buf_detach(&tJson);
    if ( !sJson ) goto oom;
    bOk = xrtFileWriteAllAtomic((str)sPath, (str)sJson, strlen(sJson), 65001);
    if ( !bOk ) { xllm_session__error(pError, XLLM_ERROR_NETWORK, "failed to atomically write session state"); }
    free(sJson);
    return bOk;
oom:
    free(sJson);
    xllm_session__buf_unit(&tJson);
    xllm_session__error(pError, XLLM_ERROR_OUT_OF_MEMORY, "failed to serialize session state");
    return false;
}

xvalue xllm_session__json_get(xvalue tObject, const char* sKey)
{
    xvalue tValue = (tObject && xvoIsTable(tObject)) ? xvoTableGetValue(tObject, sKey, 0u) : NULL;
    return (tValue && !xvoIsNull(tValue)) ? tValue : NULL;
}

const char* xllm_session__json_text(xvalue tObject, const char* sKey)
{
    xvalue tValue = xllm_session__json_get(tObject, sKey);
    return (tValue && xvoIsText(tValue)) ? (const char*)xvoGetText(tValue) : NULL;
}

uint64_t xllm_session__json_u64(xvalue tObject, const char* sKey, uint64_t uDefault)
{
    xvalue tValue = xllm_session__json_get(tObject, sKey);
    return (tValue && xvoIsNumber(tValue)) ? (uint64_t)xvoGetInt(tValue) : uDefault;
}

double xllm_session__json_double(xvalue tObject, const char* sKey, double fDefault)
{
    xvalue tValue = xllm_session__json_get(tObject, sKey);
    return (tValue && xvoIsNumber(tValue)) ? xvoGetFloat(tValue) : fDefault;
}

bool xllm_session__load_message(xllm_message* pMessage, xvalue tEntry)
{
    xvalue tCalls;
    uint32_t i;
    int64_t iRole = (int64_t)xllm_session__json_u64(tEntry, "role", UINT64_MAX);
    const char* sText;
    if ( iRole < XLLM_ROLE_SYSTEM || iRole > XLLM_ROLE_TOOL ) { return false; }
    xllmMessageInit(pMessage, (xllm_role)iRole);
    sText = xllm_session__json_text(tEntry, "content");
    if ( sText && !xllmMessageSetContent(pMessage, sText) ) goto fail;
    sText = xllm_session__json_text(tEntry, "reasoning");
    if ( sText && !xllmMessageSetReasoning(pMessage, sText) ) goto fail;
    sText = xllm_session__json_text(tEntry, "tool_call_id");
    if ( sText && !xllmMessageSetToolCallId(pMessage, sText) ) goto fail;
    tCalls = xllm_session__json_get(tEntry, "tool_calls");
    if ( tCalls && xvoIsArray(tCalls) ) {
        uint32_t uCount = xvoArrayItemCount(tCalls);
        for ( i = 0u; i < uCount; ++i ) {
            xvalue tCall = xvoArrayGetValue(tCalls, i);
            const char* sId = xllm_session__json_text(tCall, "id");
            const char* sName = xllm_session__json_text(tCall, "name");
            const char* sArguments = xllm_session__json_text(tCall, "arguments");
            if ( !sName || !xllmMessageAddToolCall(pMessage, sId, sName, sArguments) ) goto fail;
        }
    }
    return true;
fail:
    xllmMessageUnit(pMessage);
    return false;
}

xllm_session* xllmSessionLoad(const char* sPath, xllm_error* pError)
{
    char* sJson = NULL;
    size_t iJsonLen = 0u;
    xvalue tRoot = NULL;
    xvalue tConfig;
    xvalue tEntries;
    xllm_session_config tSessionConfig;
    xllm_session* pSession = NULL;
    uint64_t uSavedNext;
    uint64_t uSavedJournal;
    uint64_t uSavedCompacted;
    uint64_t uSavedCompactions;
    const char* sSummary;
    uint32_t i;
    if ( pError ) { xllmErrorInit(pError); }
    if ( !sPath || !sPath[0] ) {
        xllm_session__error(pError, XLLM_ERROR_INVALID_ARGUMENT, "session path is required");
        return NULL;
    }
    sJson = (char*)xrtFileReadAll((str)sPath, 65001, &iJsonLen);
    if ( !sJson ) {
        xllm_session__error(pError, XLLM_ERROR_NETWORK, "failed to read session state");
        return NULL;
    }
    tRoot = xrtParseJSON((str)sJson, iJsonLen);
    xrtFree(sJson);
    if ( !tRoot || !xvoIsTable(tRoot) || strcmp(xllm_session__json_text(tRoot, "format") ? xllm_session__json_text(tRoot, "format") : "", "xllm-session") != 0 ||
         xllm_session__json_u64(tRoot, "version", 0u) != 1u ) {
        xllm_session__error(pError, XLLM_ERROR_PARSE, "unsupported or invalid session state");
        if ( tRoot ) xvoUnref(tRoot);
        return NULL;
    }
    xllmSessionConfigInit(&tSessionConfig);
    tConfig = xllm_session__json_get(tRoot, "config");
    tSessionConfig.uContextWindowTokens = xllm_session__json_u64(tConfig, "context_window_tokens", tSessionConfig.uContextWindowTokens);
    tSessionConfig.uMaxOutputTokens = (uint32_t)xllm_session__json_u64(tConfig, "max_output_tokens", tSessionConfig.uMaxOutputTokens);
    tSessionConfig.uOutputReserveTokens = (uint32_t)xllm_session__json_u64(tConfig, "output_reserve_tokens", 0u);
    tSessionConfig.uSafetyReserveTokens = (uint32_t)xllm_session__json_u64(tConfig, "safety_reserve_tokens", 0u);
    tSessionConfig.uRecentTurnsToKeep = (uint32_t)xllm_session__json_u64(tConfig, "recent_turns_to_keep", tSessionConfig.uRecentTurnsToKeep);
    tSessionConfig.uToolPruneBytes = (uint32_t)xllm_session__json_u64(tConfig, "tool_prune_bytes", tSessionConfig.uToolPruneBytes);
    tSessionConfig.uSummaryMaxTokens = (uint32_t)xllm_session__json_u64(tConfig, "summary_max_tokens", tSessionConfig.uSummaryMaxTokens);
    tSessionConfig.uSummaryMinTokens = (uint32_t)xllm_session__json_u64(tConfig, "summary_min_tokens", tSessionConfig.uSummaryMinTokens);
    tSessionConfig.uCompactionRequiredSections = (uint32_t)xllm_session__json_u64(tConfig,
        "compaction_required_sections", tSessionConfig.uCompactionRequiredSections);
    tSessionConfig.fPruneTrigger = xllm_session__json_double(tConfig, "prune_trigger", tSessionConfig.fPruneTrigger);
    tSessionConfig.fCompactTrigger = xllm_session__json_double(tConfig, "compact_trigger", tSessionConfig.fCompactTrigger);
    pSession = xllmSessionCreate(&tSessionConfig, pError);
    if ( !pSession ) { xvoUnref(tRoot); return NULL; }
    pSession->uCurrentTurn = xllm_session__json_u64(tRoot, "current_turn", 0u);
    uSavedNext = xllm_session__json_u64(tRoot, "next_sequence", 1u);
    uSavedJournal = xllm_session__json_u64(tRoot, "journal_sequence", 0u);
    uSavedCompacted = xllm_session__json_u64(tRoot, "compacted_through", 0u);
    uSavedCompactions = xllm_session__json_u64(tRoot, "compaction_count", 0u);
    sSummary = xllm_session__json_text(tRoot, "summary");
    if ( sSummary ) {
        pSession->sSummary = xllm_session__strdup(sSummary);
        if ( !pSession->sSummary ) goto fail;
    }
    tEntries = xllm_session__json_get(tRoot, "entries");
    if ( !tEntries || !xvoIsArray(tEntries) ) goto fail;
    for ( i = 0u; i < xvoArrayItemCount(tEntries); ++i ) {
        xvalue tEntry = xvoArrayGetValue(tEntries, i);
        xllm_message tMessage;
        uint64_t uTurn = xllm_session__json_u64(tEntry, "turn", UINT64_MAX);
        uint64_t uSequence = xllm_session__json_u64(tEntry, "sequence", 0u);
        uint32_t uFlags = (uint32_t)xllm_session__json_u64(tEntry, "flags", 0u);
        if ( uTurn == UINT64_MAX || uTurn > pSession->uCurrentTurn || !xllm_session__load_message(&tMessage, tEntry) ) goto fail;
        if ( !xllmSessionAddMessage(pSession, uTurn, &tMessage, uFlags) ) {
            xllmMessageUnit(&tMessage);
            goto fail;
        }
        xllmMessageUnit(&tMessage);
        if ( uSequence ) { pSession->pEntries[pSession->iEntryCount - 1u].uSequence = uSequence; }
        if ( pSession->uNextSequence <= uSequence ) { pSession->uNextSequence = uSequence + 1u; }
    }
    if ( pSession->uNextSequence < uSavedNext ) { pSession->uNextSequence = uSavedNext; }
    pSession->uJournalSequence = uSavedJournal;
    pSession->uCompactedThrough = uSavedCompacted;
    pSession->uCompactionCount = uSavedCompactions;
    xvoUnref(tRoot);
    return pSession;
fail:
    xvoUnref(tRoot);
    xllmSessionDestroy(pSession);
    xllm_session__error(pError, XLLM_ERROR_PARSE, "invalid session entry data");
    return NULL;
}
