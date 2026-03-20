#include "xllm_session.h"

#include <stdarg.h>

typedef struct {
    xllm *pLlm;
    xllm_turn tTurn;
    xllm_call_options tOptions;
    bool bHasOptions;
} xllm__send_async_task;

typedef struct {
    xllm_session *pSession;
    xllm_turn tTurn;
    xllm_call_options tOptions;
    bool bHasOptions;
} xllm__session_async_chat_task;

#define XLLM__AUTO_TOOL_LOOP_MAX_ROUNDS 8u

static int xllm__session_options_clone(xllm_session_options *pOut, const xllm_session_options *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    *pOut = *pIn;
    pOut->sProfileId = xllm__dup_cstr(pIn->sProfileId);
    pOut->sSystemPrompt = xllm__dup_cstr(pIn->sSystemPrompt);
    pOut->sSummarizerProfileId = xllm__dup_cstr(pIn->sSummarizerProfileId);
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__session_options_reset(xllm_session_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    xllm__free_cstr((char **)&pOptions->sProfileId);
    xllm__free_cstr((char **)&pOptions->sSystemPrompt);
    xllm__free_cstr((char **)&pOptions->sSummarizerProfileId);
    xllm__xvalue_release(&pOptions->tVendorExtra);
    memset(pOptions, 0, sizeof(*pOptions));
}

typedef struct {
    char *sText;
    size_t iLength;
    size_t iCapacity;
    size_t iMaxLength;
    bool bTruncated;
} xllm__text_builder;

typedef struct {
    bool bRemoteSummaryAttempted;
    bool bRemoteSummarySucceeded;
    bool bLocalFallbackUsed;
    xllm_compact_strategy eStrategy;
    uint32 uKeepRecentTurns;
    uint32 uRemovedTurns;
    uint32 uSummaryTurnsBefore;
    uint32 uSummaryTurnsAfter;
    uint32 uInputTokensBefore;
    uint32 uInputTokensAfter;
    uint32 uHistoryTurnsAfter;
    const char *sSummaryProfileId;
} xllm__session_compact_trace_state;

static const char *xllm__kSessionSummarySystemPrompt =
    "You maintain a rolling session summary for a chat assistant.\n"
    "Merge the previous summary with the newly compacted conversation.\n"
    "Keep only durable facts, user preferences, unresolved tasks, tool state, and concise recent context.\n"
    "Do not invent missing information.\n"
    "Return plain text only using exactly these sections:\n"
    "Facts:\n"
    "Open items:\n"
    "Tool state:\n"
    "Recent context:\n";

static void xllm__text_builder_init(xllm__text_builder *pBuilder, size_t iMaxLength)
{
    if ( !pBuilder ) {
        return;
    }

    memset(pBuilder, 0, sizeof(*pBuilder));
    pBuilder->iMaxLength = iMaxLength;
}

static void xllm__text_builder_reset(xllm__text_builder *pBuilder)
{
    if ( !pBuilder ) {
        return;
    }

    xrtFree(pBuilder->sText);
    memset(pBuilder, 0, sizeof(*pBuilder));
}

static void xllm__trace_table_set_text(xvalue tPayload, const char *sKey, const char *sValue)
{
    if ( tPayload && sKey && sValue ) {
        xvoTableSetText(tPayload, (str)sKey, 0u, (str)sValue, 0u, TRUE);
    }
}

static void xllm__trace_table_set_bool(xvalue tPayload, const char *sKey, bool bValue)
{
    if ( tPayload && sKey ) {
        xvoTableSetBool(tPayload, (str)sKey, 0u, bValue);
    }
}

static void xllm__trace_table_set_u32(xvalue tPayload, const char *sKey, uint32 uValue)
{
    if ( tPayload && sKey ) {
        xvoTableSetInt(tPayload, (str)sKey, 0u, (int64)uValue);
    }
}

static void xllm__trace_table_set_i32(xvalue tPayload, const char *sKey, int32 iValue)
{
    if ( tPayload && sKey ) {
        xvoTableSetInt(tPayload, (str)sKey, 0u, (int64)iValue);
    }
}

static void xllm__session_logf(
    xllm_session *pSession,
    xllm_log_level eLevel,
    const char *sComponent,
    const char *sFormat,
    ...
)
{
    char sBuffer[512];
    va_list tArgs;

    if ( !pSession || !pSession->pRuntime || !pSession->pRuntime->tOptions.pfnLog || !sComponent || !sFormat ) {
        return;
    }

    va_start(tArgs, sFormat);
    (void)vsnprintf(sBuffer, sizeof(sBuffer), sFormat, tArgs);
    va_end(tArgs);
    sBuffer[sizeof(sBuffer) - 1u] = '\0';

    pSession->pRuntime->tOptions.pfnLog(
        pSession->pRuntime->tOptions.pLogCtx,
        eLevel,
        sComponent,
        sBuffer
    );
}

static void xllm__llm_logf(
    xllm *pLlm,
    xllm_log_level eLevel,
    const char *sComponent,
    const char *sFormat,
    ...
)
{
    char sBuffer[512];
    va_list tArgs;

    if ( !pLlm || !pLlm->pRuntime || !pLlm->pRuntime->tOptions.pfnLog || !sComponent || !sFormat ) {
        return;
    }

    va_start(tArgs, sFormat);
    (void)vsnprintf(sBuffer, sizeof(sBuffer), sFormat, tArgs);
    va_end(tArgs);
    sBuffer[sizeof(sBuffer) - 1u] = '\0';

    pLlm->pRuntime->tOptions.pfnLog(
        pLlm->pRuntime->tOptions.pLogCtx,
        eLevel,
        sComponent,
        sBuffer
    );
}

static void xllm__session_trace_emit(xllm_session *pSession, xllm_trace_kind eKind, xvalue tPayload)
{
    if ( pSession &&
         pSession->pRuntime &&
         pSession->pRuntime->tOptions.pfnTrace &&
         tPayload ) {
        pSession->pRuntime->tOptions.pfnTrace(
            pSession->pRuntime->tOptions.pTraceCtx,
            eKind,
            &tPayload
        );
    }
    xllm__xvalue_release(&tPayload);
}

static void xllm__session_trace_auto_compact_check(
    xllm_session *pSession,
    bool bTriggered,
    uint32 uCommittedTurns,
    uint32 uKeepRecentTurns,
    uint32 uInputTokens,
    uint32 uTargetInputTokens,
    uint32 uCompactTriggerTurns,
    double fCompactTriggerRatio
)
{
    xvalue tPayload;

    if ( !pSession || !pSession->pRuntime || !pSession->pRuntime->tOptions.pfnTrace ) {
        return;
    }

    tPayload = xvoCreateTable();
    if ( !tPayload ) {
        return;
    }

    xllm__trace_table_set_text(tPayload, "phase", "auto_check");
    xllm__trace_table_set_bool(tPayload, "triggered", bTriggered);
    xllm__trace_table_set_u32(tPayload, "committed_turns", uCommittedTurns);
    xllm__trace_table_set_u32(tPayload, "keep_recent_turns", uKeepRecentTurns);
    xllm__trace_table_set_u32(tPayload, "input_tokens", uInputTokens);
    xllm__trace_table_set_u32(tPayload, "target_input_tokens", uTargetInputTokens);
    xllm__trace_table_set_u32(tPayload, "trigger_turns", uCompactTriggerTurns);
    if ( tPayload ) {
        xvoTableSetFloat(tPayload, (str)"trigger_ratio", 0u, fCompactTriggerRatio);
    }
    xllm__session_trace_emit(pSession, XLLM_TRACE_COMPACT, tPayload);
}

static const char *xllm__compact_strategy_name(xllm_compact_strategy eStrategy)
{
    switch ( eStrategy ) {
        case XLLM_COMPACT_TRUNCATE:
            return "truncate";
        case XLLM_COMPACT_SUMMARIZE:
            return "summarize";
        case XLLM_COMPACT_CUSTOM:
            return "custom";
        default:
            return "unknown";
    }
}

static void xllm__session_trace_compact_result(
    xllm_session *pSession,
    const xllm__session_compact_trace_state *pState,
    const xllm_compact_result *pResult
)
{
    xvalue tPayload;

    if ( !pSession || !pState || !pResult ||
         !pSession->pRuntime || !pSession->pRuntime->tOptions.pfnTrace ) {
        return;
    }

    tPayload = xvoCreateTable();
    if ( !tPayload ) {
        return;
    }

    xllm__trace_table_set_text(tPayload, "phase", "compact_result");
    xllm__trace_table_set_text(tPayload, "strategy", xllm__compact_strategy_name(pState->eStrategy));
    xllm__trace_table_set_text(
        tPayload,
        "summary_source",
        pState->bRemoteSummarySucceeded ? "remote" : (pState->bLocalFallbackUsed ? "local_fallback" : "none")
    );
    if ( pState->sSummaryProfileId ) {
        xllm__trace_table_set_text(tPayload, "summary_profile_id", pState->sSummaryProfileId);
    }
    xllm__trace_table_set_bool(tPayload, "compacted", pResult->bCompacted);
    xllm__trace_table_set_bool(tPayload, "summarized", pResult->bSummarized);
    xllm__trace_table_set_bool(tPayload, "remote_summary_attempted", pState->bRemoteSummaryAttempted);
    xllm__trace_table_set_bool(tPayload, "remote_summary_succeeded", pState->bRemoteSummarySucceeded);
    xllm__trace_table_set_bool(tPayload, "local_fallback_used", pState->bLocalFallbackUsed);
    xllm__trace_table_set_u32(tPayload, "keep_recent_turns", pState->uKeepRecentTurns);
    xllm__trace_table_set_u32(tPayload, "removed_turns", pState->uRemovedTurns);
    xllm__trace_table_set_u32(tPayload, "summary_turns_before", pState->uSummaryTurnsBefore);
    xllm__trace_table_set_u32(tPayload, "summary_turns_after", pState->uSummaryTurnsAfter);
    xllm__trace_table_set_u32(tPayload, "history_turns_after", pState->uHistoryTurnsAfter);
    xllm__trace_table_set_u32(tPayload, "input_tokens_before", pState->uInputTokensBefore);
    xllm__trace_table_set_u32(tPayload, "input_tokens_after", pState->uInputTokensAfter);
    xllm__session_trace_emit(pSession, XLLM_TRACE_COMPACT, tPayload);
}

static const char *xllm__response_status_name(xllm_response_status eStatus)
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

static void xllm__tool_loop_trace_emit(xllm *pLlm, xvalue tPayload)
{
    if ( pLlm &&
         pLlm->pRuntime &&
         pLlm->pRuntime->tOptions.pfnTrace &&
         tPayload ) {
        pLlm->pRuntime->tOptions.pfnTrace(
            pLlm->pRuntime->tOptions.pTraceCtx,
            XLLM_TRACE_TOOL_LOOP,
            &tPayload
        );
    }
    xllm__xvalue_release(&tPayload);
}

static void xllm__tool_loop_trace_round_response(
    xllm *pLlm,
    uint32 uRound,
    const xllm_response *pResponse,
    uint32 uToolCallCount
)
{
    xvalue tPayload;

    if ( !pLlm || !pLlm->pRuntime || !pLlm->pRuntime->tOptions.pfnTrace || !pResponse ) {
        return;
    }

    tPayload = xvoCreateTable();
    if ( !tPayload ) {
        return;
    }

    xllm__trace_table_set_text(tPayload, "phase", "round_response");
    xllm__trace_table_set_u32(tPayload, "round", uRound);
    xllm__trace_table_set_text(tPayload, "response_status", xllm__response_status_name(pResponse->eStatus));
    xllm__trace_table_set_u32(tPayload, "tool_call_count", uToolCallCount);
    if ( pResponse->sId ) {
        xllm__trace_table_set_text(tPayload, "response_id", pResponse->sId);
    }
    if ( pResponse->sFinishReason ) {
        xllm__trace_table_set_text(tPayload, "finish_reason", pResponse->sFinishReason);
    }
    xllm__tool_loop_trace_emit(pLlm, tPayload);
}

static void xllm__tool_loop_trace_tool_result(
    xllm *pLlm,
    uint32 uRound,
    const xllm_output_tool_call *pToolCall,
    const xllm_tool_def *pToolDef,
    int32 iExecStatus,
    const xllm_tool_exec_result *pResult
)
{
    xvalue tPayload;

    if ( !pLlm || !pLlm->pRuntime || !pLlm->pRuntime->tOptions.pfnTrace ) {
        return;
    }

    tPayload = xvoCreateTable();
    if ( !tPayload ) {
        return;
    }

    xllm__trace_table_set_text(tPayload, "phase", "tool_result");
    xllm__trace_table_set_u32(tPayload, "round", uRound);
    xllm__trace_table_set_i32(tPayload, "exec_status", iExecStatus);
    if ( pToolCall ) {
        if ( pToolCall->sCallId ) {
            xllm__trace_table_set_text(tPayload, "call_id", pToolCall->sCallId);
        }
        if ( pToolCall->sToolId ) {
            xllm__trace_table_set_text(tPayload, "tool_id", pToolCall->sToolId);
        }
        if ( pToolCall->sToolName ) {
            xllm__trace_table_set_text(tPayload, "tool_name", pToolCall->sToolName);
        }
    }
    if ( pToolDef ) {
        if ( pToolDef->sToolId ) {
            xllm__trace_table_set_text(tPayload, "resolved_tool_id", pToolDef->sToolId);
        }
        if ( pToolDef->sWireName ) {
            xllm__trace_table_set_text(tPayload, "resolved_wire_name", pToolDef->sWireName);
        }
    }
    if ( pResult ) {
        xllm__trace_table_set_u32(tPayload, "result_part_count", (uint32)pResult->iPartCount);
    }
    xllm__tool_loop_trace_emit(pLlm, tPayload);
}

static void xllm__tool_loop_trace_stop(
    xllm *pLlm,
    uint32 uRoundsCompleted,
    const char *sReason,
    int32 iChatStatus,
    const xllm_response *pResponse,
    uint32 uToolCallCount
)
{
    xvalue tPayload;

    if ( !pLlm || !pLlm->pRuntime || !pLlm->pRuntime->tOptions.pfnTrace ) {
        return;
    }

    tPayload = xvoCreateTable();
    if ( !tPayload ) {
        return;
    }

    xllm__trace_table_set_text(tPayload, "phase", "stop");
    xllm__trace_table_set_u32(tPayload, "rounds_completed", uRoundsCompleted);
    xllm__trace_table_set_i32(tPayload, "chat_status", iChatStatus);
    xllm__trace_table_set_u32(tPayload, "tool_call_count", uToolCallCount);
    if ( sReason ) {
        xllm__trace_table_set_text(tPayload, "reason", sReason);
    }
    if ( pResponse ) {
        xllm__trace_table_set_text(tPayload, "response_status", xllm__response_status_name(pResponse->eStatus));
        if ( pResponse->sId ) {
            xllm__trace_table_set_text(tPayload, "response_id", pResponse->sId);
        }
    }
    xllm__tool_loop_trace_emit(pLlm, tPayload);
}

static int xllm__text_builder_reserve(xllm__text_builder *pBuilder, size_t iNeed)
{
    char *sNewText;
    size_t iNewCapacity;

    if ( !pBuilder ) {
        return XRT_NET_ERROR;
    }

    if ( iNeed <= pBuilder->iCapacity ) {
        return XRT_NET_OK;
    }

    iNewCapacity = pBuilder->iCapacity ? pBuilder->iCapacity : 128u;
    while ( iNewCapacity < iNeed ) {
        iNewCapacity *= 2u;
    }

    sNewText = (char *)xrtRealloc(pBuilder->sText, iNewCapacity);
    if ( !sNewText ) {
        return XRT_NET_ERROR;
    }

    pBuilder->sText = sNewText;
    pBuilder->iCapacity = iNewCapacity;
    return XRT_NET_OK;
}

static int xllm__text_builder_append_n(xllm__text_builder *pBuilder, const char *sText, size_t iTextLen)
{
    size_t iWritable;

    if ( !pBuilder || (!sText && iTextLen != 0u) ) {
        return XRT_NET_ERROR;
    }
    if ( iTextLen == 0u || pBuilder->bTruncated ) {
        return XRT_NET_OK;
    }

    iWritable = iTextLen;
    if ( pBuilder->iMaxLength != 0u && pBuilder->iLength + iWritable > pBuilder->iMaxLength ) {
        if ( pBuilder->iLength >= pBuilder->iMaxLength ) {
            pBuilder->bTruncated = true;
            return XRT_NET_OK;
        }
        iWritable = pBuilder->iMaxLength - pBuilder->iLength;
        pBuilder->bTruncated = true;
    }

    if ( xllm__text_builder_reserve(pBuilder, pBuilder->iLength + iWritable + 1u) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    memcpy(pBuilder->sText + pBuilder->iLength, sText, iWritable);
    pBuilder->iLength += iWritable;
    pBuilder->sText[pBuilder->iLength] = '\0';
    return XRT_NET_OK;
}

static int xllm__text_builder_append_cstr(xllm__text_builder *pBuilder, const char *sText)
{
    if ( !sText ) {
        return XRT_NET_OK;
    }
    return xllm__text_builder_append_n(pBuilder, sText, strlen(sText));
}

static int xllm__text_builder_append_char(xllm__text_builder *pBuilder, char ch)
{
    return xllm__text_builder_append_n(pBuilder, &ch, 1u);
}

static int xllm__text_builder_append_snippet(xllm__text_builder *pBuilder, const char *sText, size_t iMaxChars)
{
    size_t iRead = 0u;

    if ( !pBuilder || !sText ) {
        return XRT_NET_OK;
    }

    while ( sText[iRead] != '\0' && iRead < iMaxChars ) {
        char ch = sText[iRead++];
        if ( ch == '\r' || ch == '\n' || ch == '\t' ) {
            ch = ' ';
        }
        if ( xllm__text_builder_append_char(pBuilder, ch) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
    }

    if ( sText[iRead] != '\0' && !pBuilder->bTruncated ) {
        (void)xllm__text_builder_append_cstr(pBuilder, "...");
    }

    return XRT_NET_OK;
}

static char *xllm__dup_trimmed_cstr(const char *sText)
{
    const char *sBegin;
    const char *sEnd;
    size_t iLen;
    char *sCopy;

    if ( !sText ) {
        return NULL;
    }

    sBegin = sText;
    while ( *sBegin != '\0' && (*sBegin == ' ' || *sBegin == '\r' || *sBegin == '\n' || *sBegin == '\t') ) {
        ++sBegin;
    }

    sEnd = sText + strlen(sText);
    while ( sEnd > sBegin &&
            (sEnd[-1] == ' ' || sEnd[-1] == '\r' || sEnd[-1] == '\n' || sEnd[-1] == '\t') ) {
        --sEnd;
    }

    iLen = (size_t)(sEnd - sBegin);
    sCopy = (char *)xrtCalloc(iLen + 1u, sizeof(char));
    if ( !sCopy ) {
        return NULL;
    }

    if ( iLen != 0u ) {
        memcpy(sCopy, sBegin, iLen);
    }
    sCopy[iLen] = '\0';
    return sCopy;
}

static const xllm_call_options *xllm__resolve_call_options(
    const xllm_call_options *pDefaultOptions,
    const xllm_call_options *pCallOptions
)
{
    return pCallOptions ? pCallOptions : pDefaultOptions;
}

static int xllm__request_insert_owned_messages(
    xllm_request *pRequest,
    size_t iInsertAt,
    xllm_message *pOwnedMessages,
    size_t iOwnedCount
);

static const xllm_tool_def *xllm__request_find_tool_def(
    const xllm_request *pRequest,
    const xllm_output_tool_call *pToolCall
)
{
    size_t i;

    if ( !pRequest || !pToolCall ) {
        return NULL;
    }

    for ( i = 0; i < pRequest->iToolCount; ++i ) {
        const xllm_tool_def *pTool = &pRequest->pTools[i];
        const char *sWireName = pTool->sWireName ? pTool->sWireName : pTool->sToolId;

        if ( pToolCall->sToolId && pTool->sToolId && strcmp(pToolCall->sToolId, pTool->sToolId) == 0 ) {
            return pTool;
        }
        if ( pToolCall->sToolName && pTool->sToolId && strcmp(pToolCall->sToolName, pTool->sToolId) == 0 ) {
            return pTool;
        }
        if ( pToolCall->sToolName && sWireName && strcmp(pToolCall->sToolName, sWireName) == 0 ) {
            return pTool;
        }
    }

    return NULL;
}

static int xllm__tool_exec_result_ensure_default_part(xllm_tool_exec_result *pResult)
{
    if ( !pResult ) {
        return XRT_NET_ERROR;
    }

    if ( pResult->iPartCount != 0u || pResult->pParts ) {
        return XRT_NET_OK;
    }

    pResult->pParts = (xllm_content_part *)xrtCalloc(1u, sizeof(xllm_content_part));
    if ( !pResult->pParts ) {
        return XRT_NET_ERROR;
    }

    pResult->iPartCount = 1u;
    pResult->pParts[0].eKind = XLLM_PART_TEXT;
    pResult->pParts[0].as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
    pResult->pParts[0].as.tSource.sMimeType = xllm__dup_cstr("text/plain");
    pResult->pParts[0].as.tSource.as.sText = xllm__dup_cstr("");
    if ( !pResult->pParts[0].as.tSource.sMimeType ||
         !pResult->pParts[0].as.tSource.as.sText ) {
        xllm__tool_exec_result_release(pResult);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__tool_loop_build_assistant_message(
    xllm_message *pOut,
    const xllm_response *pResponse
)
{
    size_t i;
    size_t iToolCount = 0u;
    size_t iWrite = 0u;

    if ( !pOut || !pResponse ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->eRole = XLLM_ROLE_ASSISTANT;

    for ( i = 0; i < pResponse->iOutputCount; ++i ) {
        if ( pResponse->pOutputs[i].eKind == XLLM_OUTPUT_TOOL_CALL ) {
            ++iToolCount;
        }
    }

    if ( iToolCount == 0u ) {
        return XRT_NET_ERROR;
    }

    pOut->pToolCalls = (xllm_tool_call *)xrtCalloc(iToolCount, sizeof(xllm_tool_call));
    if ( !pOut->pToolCalls ) {
        return XRT_NET_ERROR;
    }

    pOut->iToolCallCount = iToolCount;
    for ( i = 0; i < pResponse->iOutputCount; ++i ) {
        const xllm_output_item *pOutput = &pResponse->pOutputs[i];
        xllm_tool_call *pToolCall;

        if ( pOutput->eKind != XLLM_OUTPUT_TOOL_CALL ) {
            continue;
        }

        pToolCall = &pOut->pToolCalls[iWrite++];
        pToolCall->sCallId = xllm__dup_cstr(pOutput->as.tToolCall.sCallId);
        pToolCall->sToolId = xllm__dup_cstr(pOutput->as.tToolCall.sToolId);
        pToolCall->sToolName = xllm__dup_cstr(
            pOutput->as.tToolCall.sToolName ? pOutput->as.tToolCall.sToolName : pOutput->as.tToolCall.sToolId
        );
        pToolCall->sArgumentsJson = xllm__dup_cstr(pOutput->as.tToolCall.sArgumentsJson);
        pToolCall->tContinuation = pOutput->as.tToolCall.tContinuation;
        pToolCall->tVendorExtra = pOutput->as.tToolCall.tVendorExtra;
        xllm__xvalue_addref(pToolCall->tContinuation);
        xllm__xvalue_addref(pToolCall->tVendorExtra);
        if ( (pOutput->as.tToolCall.sCallId && !pToolCall->sCallId) ||
             (pOutput->as.tToolCall.sToolId && !pToolCall->sToolId) ||
             ((pOutput->as.tToolCall.sToolName || pOutput->as.tToolCall.sToolId) && !pToolCall->sToolName) ||
             (pOutput->as.tToolCall.sArgumentsJson && !pToolCall->sArgumentsJson) ) {
            xllm__message_free(pOut);
            return XRT_NET_ERROR;
        }
    }

    return XRT_NET_OK;
}

static int xllm__tool_loop_build_tool_message(
    xllm_message *pOut,
    const xllm_output_tool_call *pToolCall,
    const xllm_tool_exec_result *pResult
)
{
    size_t i;

    if ( !pOut || !pToolCall || !pResult ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->eRole = XLLM_ROLE_TOOL;
    pOut->sToolCallId = xllm__dup_cstr(pToolCall->sCallId);
    pOut->sToolName = xllm__dup_cstr(pToolCall->sToolName ? pToolCall->sToolName : pToolCall->sToolId);
    pOut->tVendorExtra = pResult->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    if ( (pToolCall->sCallId && !pOut->sToolCallId) ||
         ((pToolCall->sToolName || pToolCall->sToolId) && !pOut->sToolName) ) {
        xllm__message_free(pOut);
        return XRT_NET_ERROR;
    }

    pOut->pParts = (xllm_content_part *)xrtCalloc(pResult->iPartCount, sizeof(xllm_content_part));
    if ( !pOut->pParts ) {
        xllm__message_free(pOut);
        return XRT_NET_ERROR;
    }

    pOut->iPartCount = pResult->iPartCount;
    for ( i = 0; i < pResult->iPartCount; ++i ) {
        if ( xllm__content_part_clone(&pOut->pParts[i], &pResult->pParts[i]) != XRT_NET_OK ) {
            xllm__message_free(pOut);
            return XRT_NET_ERROR;
        }
    }

    return XRT_NET_OK;
}

static int xllm__request_append_owned_messages(
    xllm_request *pRequest,
    xllm_message *pOwnedMessages,
    size_t iOwnedCount
)
{
    return xllm__request_insert_owned_messages(
        pRequest,
        pRequest ? pRequest->iMessageCount : 0u,
        pOwnedMessages,
        iOwnedCount
    );
}

static int xllm__tool_loop_append_round_messages(
    xllm_request *pRequest,
    const xllm_response *pResponse,
    const xllm_output_tool_call *const *ppToolCalls,
    const xllm_tool_exec_result *pResults,
    size_t iToolCount
)
{
    xllm_message *pOwnedMessages;
    size_t i;

    if ( !pRequest || !pResponse || !ppToolCalls || (!pResults && iToolCount != 0u) ) {
        return XRT_NET_ERROR;
    }

    pOwnedMessages = (xllm_message *)xrtCalloc(iToolCount + 1u, sizeof(xllm_message));
    if ( !pOwnedMessages ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__tool_loop_build_assistant_message(&pOwnedMessages[0], pResponse) != XRT_NET_OK ) {
        xllm__message_array_free(pOwnedMessages, iToolCount + 1u);
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iToolCount; ++i ) {
        if ( xllm__tool_loop_build_tool_message(&pOwnedMessages[i + 1u], ppToolCalls[i], &pResults[i]) != XRT_NET_OK ) {
            xllm__message_array_free(pOwnedMessages, iToolCount + 1u);
            return XRT_NET_ERROR;
        }
    }

    return xllm__request_append_owned_messages(pRequest, pOwnedMessages, iToolCount + 1u);
}

static bool xllm__tool_loop_can_run(const xllm *pLlm)
{
    return pLlm && pLlm->bHasToolExecutor && pLlm->tToolExecutor.pfnExecute;
}

static int xllm__tool_loop_execute_sync(
    xllm *pLlm,
    const xllm_tool_exec_request *pExecRequest,
    xllm_tool_exec_result *pExecResult
)
{
    xllm_error tError;
    int32 iStatus;

    if ( !pLlm || !pExecRequest || !pExecResult || !xllm__tool_loop_can_run(pLlm) ) {
        return XRT_NET_ERROR;
    }

    xllm_error_init(&tError);
    memset(pExecResult, 0, sizeof(*pExecResult));
    iStatus = pLlm->tToolExecutor.pfnExecute(
        pLlm->tToolExecutor.pCtx,
        pExecRequest,
        pExecResult,
        &tError
    );
    xllm_error_free(&tError);
    if ( iStatus != XRT_NET_OK ) {
        xllm__tool_exec_result_release(pExecResult);
        return iStatus;
    }

    if ( xllm__tool_exec_result_ensure_default_part(pExecResult) != XRT_NET_OK ) {
        xllm__tool_exec_result_release(pExecResult);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__send_with_tool_loop(
    xllm *pLlm,
    xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse
)
{
    xllm_response *pCurrent = NULL;
    uint32 uRounds = 0u;
    int32 iStatus;

    if ( !pLlm || !pRequest || !ppResponse ) {
        return XRT_NET_ERROR;
    }

    *ppResponse = NULL;

    for (;;) {
        size_t i;
        size_t iToolCount = 0u;
        const xllm_output_tool_call **ppToolCalls = NULL;
        xllm_tool_exec_result *pResults = NULL;
        bool bAutoLoopReady = true;
        const char *sStopReason = NULL;
        int32 iExecStatus = XRT_NET_OK;

        iStatus = xllm_chat(pLlm->pRuntime, pRequest, pOptions, &pCurrent);
        if ( iStatus != XRT_NET_OK ) {
            xllm__llm_logf(
                pLlm,
                XLLM_LOG_WARN,
                "xllm.tool_loop",
                "tool loop aborted: chat error status=%d completed_rounds=%u",
                iStatus,
                (unsigned)uRounds
            );
            xllm__tool_loop_trace_stop(pLlm, uRounds, "chat_error", iStatus, NULL, 0u);
            return iStatus;
        }

        iToolCount = pCurrent ? (uint32)xllm_response_get_tool_call_count(pCurrent) : 0u;
        if ( pCurrent ) {
            xllm__llm_logf(
                pLlm,
                XLLM_LOG_DEBUG,
                "xllm.tool_loop",
                "round=%u response_status=%s tool_calls=%u",
                (unsigned)(uRounds + 1u),
                xllm__response_status_name(pCurrent->eStatus),
                (unsigned)iToolCount
            );
            xllm__tool_loop_trace_round_response(pLlm, uRounds + 1u, pCurrent, (uint32)iToolCount);
        }

        if ( !pCurrent ||
             pCurrent->eStatus != XLLM_STATUS_TOOL_CALL_REQUIRED ||
             !xllm__tool_loop_can_run(pLlm) ||
             uRounds >= XLLM__AUTO_TOOL_LOOP_MAX_ROUNDS ) {
            if ( !pCurrent ) {
                sStopReason = "null_response";
            } else if ( pCurrent->eStatus != XLLM_STATUS_TOOL_CALL_REQUIRED ) {
                sStopReason = "response_final";
            } else if ( !xllm__tool_loop_can_run(pLlm) ) {
                sStopReason = "executor_unavailable";
            } else {
                sStopReason = "max_rounds";
            }
            xllm__llm_logf(
                pLlm,
                pCurrent && pCurrent->eStatus != XLLM_STATUS_TOOL_CALL_REQUIRED ? XLLM_LOG_INFO : XLLM_LOG_DEBUG,
                "xllm.tool_loop",
                "tool loop stop: reason=%s completed_rounds=%u",
                sStopReason,
                (unsigned)uRounds
            );
            xllm__tool_loop_trace_stop(pLlm, uRounds, sStopReason, iStatus, pCurrent, (uint32)iToolCount);
            *ppResponse = pCurrent;
            return XRT_NET_OK;
        }

        if ( iToolCount == 0u ) {
            xllm__llm_logf(
                pLlm,
                XLLM_LOG_WARN,
                "xllm.tool_loop",
                "tool loop stop: empty tool call list at round=%u",
                (unsigned)(uRounds + 1u)
            );
            xllm__tool_loop_trace_stop(pLlm, uRounds, "empty_tool_calls", iStatus, pCurrent, 0u);
            *ppResponse = pCurrent;
            return XRT_NET_OK;
        }

        ppToolCalls = (const xllm_output_tool_call **)xrtCalloc(iToolCount, sizeof(*ppToolCalls));
        pResults = (xllm_tool_exec_result *)xrtCalloc(iToolCount, sizeof(*pResults));
        if ( !ppToolCalls || !pResults ) {
            xrtFree(ppToolCalls);
            xrtFree(pResults);
            xllm__llm_logf(
                pLlm,
                XLLM_LOG_ERROR,
                "xllm.tool_loop",
                "tool loop stop: allocation failed for %u tool call(s)",
                (unsigned)iToolCount
            );
            xllm__tool_loop_trace_stop(pLlm, uRounds, "allocation_failed", iStatus, pCurrent, (uint32)iToolCount);
            *ppResponse = pCurrent;
            return XRT_NET_OK;
        }

        for ( i = 0; i < iToolCount; ++i ) {
            const xllm_output_tool_call *pToolCall = xllm_response_get_tool_call(pCurrent, i);
            const xllm_tool_def *pToolDef;
            xllm_tool_exec_request tExecRequest;

            if ( !pToolCall ) {
                bAutoLoopReady = false;
                sStopReason = "tool_call_missing";
                break;
            }

            pToolDef = xllm__request_find_tool_def(pRequest, pToolCall);
            if ( !pToolDef || pToolDef->eKind != XLLM_TOOL_CLIENT ) {
                bAutoLoopReady = false;
                sStopReason = "tool_unavailable";
                xllm__llm_logf(
                    pLlm,
                    XLLM_LOG_WARN,
                    "xllm.tool_loop",
                    "tool loop cannot resolve client executor for call_id=%s tool=%s",
                    pToolCall->sCallId ? pToolCall->sCallId : "(null)",
                    pToolCall->sToolName ? pToolCall->sToolName : "(null)"
                );
                xllm__tool_loop_trace_tool_result(
                    pLlm,
                    uRounds + 1u,
                    pToolCall,
                    pToolDef,
                    XRT_NET_ERROR,
                    NULL
                );
                break;
            }

            memset(&tExecRequest, 0, sizeof(tExecRequest));
            tExecRequest.sToolId = pToolDef->sToolId ? pToolDef->sToolId : pToolCall->sToolId;
            tExecRequest.sWireName = pToolDef->sWireName ? pToolDef->sWireName : pToolCall->sToolName;
            tExecRequest.sCallId = pToolCall->sCallId;
            tExecRequest.sArgumentsJson = pToolCall->sArgumentsJson;
            tExecRequest.tContinuation = pToolCall->tContinuation;
            tExecRequest.tVendorExtra = pToolCall->tVendorExtra;

            iExecStatus = xllm__tool_loop_execute_sync(pLlm, &tExecRequest, &pResults[i]);
            xllm__llm_logf(
                pLlm,
                iExecStatus == XRT_NET_OK ? XLLM_LOG_DEBUG : XLLM_LOG_WARN,
                "xllm.tool_loop",
                "tool execute: round=%u tool=%s call_id=%s status=%d",
                (unsigned)(uRounds + 1u),
                tExecRequest.sToolId ? tExecRequest.sToolId : "(null)",
                tExecRequest.sCallId ? tExecRequest.sCallId : "(null)",
                iExecStatus
            );
            xllm__tool_loop_trace_tool_result(
                pLlm,
                uRounds + 1u,
                pToolCall,
                pToolDef,
                iExecStatus,
                iExecStatus == XRT_NET_OK ? &pResults[i] : NULL
            );
            if ( iExecStatus != XRT_NET_OK ) {
                bAutoLoopReady = false;
                sStopReason = "tool_exec_failed";
                break;
            }

            ppToolCalls[i] = pToolCall;
        }

        if ( !bAutoLoopReady ) {
            for ( i = 0; i < iToolCount; ++i ) {
                xllm__tool_exec_result_release(&pResults[i]);
            }
            xrtFree(ppToolCalls);
            xrtFree(pResults);
            xllm__llm_logf(
                pLlm,
                XLLM_LOG_WARN,
                "xllm.tool_loop",
                "tool loop stop: reason=%s completed_rounds=%u",
                sStopReason ? sStopReason : "tool_loop_aborted",
                (unsigned)uRounds
            );
            xllm__tool_loop_trace_stop(
                pLlm,
                uRounds,
                sStopReason ? sStopReason : "tool_loop_aborted",
                iStatus,
                pCurrent,
                (uint32)iToolCount
            );
            *ppResponse = pCurrent;
            return XRT_NET_OK;
        }
        if ( xllm__tool_loop_append_round_messages(pRequest, pCurrent, ppToolCalls, pResults, iToolCount) != XRT_NET_OK ) {
            for ( i = 0; i < iToolCount; ++i ) {
                xllm__tool_exec_result_release(&pResults[i]);
            }
            xrtFree(ppToolCalls);
            xrtFree(pResults);
            xllm__llm_logf(
                pLlm,
                XLLM_LOG_WARN,
                "xllm.tool_loop",
                "tool loop stop: append failed for round=%u",
                (unsigned)(uRounds + 1u)
            );
            xllm__tool_loop_trace_stop(pLlm, uRounds, "append_failed", iStatus, pCurrent, (uint32)iToolCount);
            *ppResponse = pCurrent;
            return XRT_NET_OK;
        }

        for ( i = 0; i < iToolCount; ++i ) {
            xllm__tool_exec_result_release(&pResults[i]);
        }
        xrtFree(ppToolCalls);
        xrtFree(pResults);
        xllm__llm_logf(
            pLlm,
            XLLM_LOG_DEBUG,
            "xllm.tool_loop",
            "tool loop continue: completed round=%u with %u tool result(s)",
            (unsigned)(uRounds + 1u),
            (unsigned)iToolCount
        );
        xllm_response_free(pCurrent);
        pCurrent = NULL;
        ++uRounds;
    }
}

static void xllm__session_lock(xllm_session *pSession)
{
    if ( pSession && pSession->pMutex ) {
        xrtMutexLock(pSession->pMutex);
    }
}

static void xllm__session_unlock(xllm_session *pSession)
{
    if ( pSession && pSession->pMutex ) {
        xrtMutexUnlock(pSession->pMutex);
    }
}

static void xllm__session_history_reset_locked(xllm_session *pSession)
{
    if ( !pSession ) {
        return;
    }

    xllm__message_array_free(pSession->pHistory, pSession->iHistoryCount);
    pSession->pHistory = NULL;
    pSession->iHistoryCount = 0u;
    pSession->iHistoryCapacity = 0u;
    pSession->uCommittedTurns = 0u;
}

static void xllm__session_summary_reset_locked(xllm_session *pSession)
{
    if ( !pSession ) {
        return;
    }

    xllm__free_cstr(&pSession->sSessionSummary);
    pSession->uSummaryTurns = 0u;
}

static void xllm__session_reset_locked(xllm_session *pSession)
{
    if ( !pSession ) {
        return;
    }

    xllm__session_history_reset_locked(pSession);
    xllm__session_summary_reset_locked(pSession);
}

static uint32 xllm__session_history_count_turns(
    const xllm_message *pHistory,
    size_t iHistoryCount
)
{
    uint32 uTurns = 0u;
    size_t i;

    for ( i = 0; i < iHistoryCount; ++i ) {
        if ( pHistory[i].eRole == XLLM_ROLE_USER ) {
            ++uTurns;
        }
    }

    return uTurns;
}

static uint32 xllm__session_history_count_turns_prefix(
    const xllm_message *pHistory,
    size_t iHistoryCount,
    size_t iPrefixCount
)
{
    if ( iPrefixCount > iHistoryCount ) {
        iPrefixCount = iHistoryCount;
    }
    return xllm__session_history_count_turns(pHistory, iPrefixCount);
}

static size_t xllm__session_history_keep_start_index(
    const xllm_message *pHistory,
    size_t iHistoryCount,
    uint32 uKeepRecentTurns
)
{
    uint32 uSeenTurns = 0u;
    size_t i;

    if ( !pHistory || iHistoryCount == 0u ) {
        return 0u;
    }

    if ( uKeepRecentTurns == 0u ) {
        return iHistoryCount;
    }

    for ( i = iHistoryCount; i > 0u; --i ) {
        if ( pHistory[i - 1u].eRole == XLLM_ROLE_USER ) {
            ++uSeenTurns;
            if ( uSeenTurns == uKeepRecentTurns ) {
                return i - 1u;
            }
        }
    }

    return 0u;
}

static int xllm__session_append_history_clone_locked(xllm_session *pSession, const xllm_message *pMessage)
{
    xllm_message tCopy;

    if ( !pSession || !pMessage ) {
        return XRT_NET_ERROR;
    }

    memset(&tCopy, 0, sizeof(tCopy));
    if ( xllm__message_clone(&tCopy, pMessage) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__append_buffer(
            (void **)&pSession->pHistory,
            sizeof(tCopy),
            &pSession->iHistoryCount,
            &pSession->iHistoryCapacity,
            &tCopy
         ) != XRT_NET_OK ) {
        xllm__message_free(&tCopy);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__session_append_history_array_locked(
    xllm_session *pSession,
    const xllm_message *pMessages,
    size_t iMessageCount
)
{
    size_t i;

    if ( !pSession || (!pMessages && iMessageCount != 0u) ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iMessageCount; ++i ) {
        if ( xllm__session_append_history_clone_locked(pSession, &pMessages[i]) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
    }

    return XRT_NET_OK;
}

static int xllm__session_append_response_message_locked(
    xllm_session *pSession,
    const xllm_output_message *pOutput
)
{
    xllm_message tMessage;
    size_t i;

    if ( !pSession || !pOutput ) {
        return XRT_NET_ERROR;
    }

    memset(&tMessage, 0, sizeof(tMessage));
    tMessage.eRole = XLLM_ROLE_ASSISTANT;
    if ( pOutput->iPartCount != 0u ) {
        tMessage.pParts = (xllm_content_part *)xrtCalloc(pOutput->iPartCount, sizeof(xllm_content_part));
        if ( !tMessage.pParts ) {
            return XRT_NET_ERROR;
        }
        tMessage.iPartCount = pOutput->iPartCount;
        for ( i = 0; i < pOutput->iPartCount; ++i ) {
            if ( xllm__content_part_clone(&tMessage.pParts[i], &pOutput->pParts[i]) != XRT_NET_OK ) {
                xllm__message_free(&tMessage);
                return XRT_NET_ERROR;
            }
        }
    }

    if ( xllm__append_buffer(
            (void **)&pSession->pHistory,
            sizeof(tMessage),
            &pSession->iHistoryCount,
            &pSession->iHistoryCapacity,
            &tMessage
         ) != XRT_NET_OK ) {
        xllm__message_free(&tMessage);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__session_append_response_tool_call_locked(
    xllm_session *pSession,
    const xllm_output_tool_call *pOutput
)
{
    xllm_message tMessage;

    if ( !pSession || !pOutput ) {
        return XRT_NET_ERROR;
    }

    memset(&tMessage, 0, sizeof(tMessage));
    tMessage.eRole = XLLM_ROLE_ASSISTANT;
    tMessage.pToolCalls = (xllm_tool_call *)xrtCalloc(1, sizeof(xllm_tool_call));
    if ( !tMessage.pToolCalls ) {
        return XRT_NET_ERROR;
    }

    tMessage.iToolCallCount = 1u;
    tMessage.pToolCalls[0].sCallId = xllm__dup_cstr(pOutput->sCallId);
    tMessage.pToolCalls[0].sToolId = xllm__dup_cstr(pOutput->sToolId);
    tMessage.pToolCalls[0].sToolName = xllm__dup_cstr(pOutput->sToolName);
    tMessage.pToolCalls[0].sArgumentsJson = xllm__dup_cstr(pOutput->sArgumentsJson);
    tMessage.pToolCalls[0].tContinuation = pOutput->tContinuation;
    tMessage.pToolCalls[0].tVendorExtra = pOutput->tVendorExtra;
    xllm__xvalue_addref(tMessage.pToolCalls[0].tContinuation);
    xllm__xvalue_addref(tMessage.pToolCalls[0].tVendorExtra);

    if ( xllm__append_buffer(
            (void **)&pSession->pHistory,
            sizeof(tMessage),
            &pSession->iHistoryCount,
            &pSession->iHistoryCapacity,
            &tMessage
         ) != XRT_NET_OK ) {
        xllm__message_free(&tMessage);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__session_append_response_refusal_locked(
    xllm_session *pSession,
    const xllm_output_refusal *pOutput
)
{
    xllm_message tMessage;

    if ( !pSession || !pOutput || !pOutput->sText ) {
        return XRT_NET_OK;
    }

    memset(&tMessage, 0, sizeof(tMessage));
    tMessage.eRole = XLLM_ROLE_ASSISTANT;
    tMessage.pParts = (xllm_content_part *)xrtCalloc(1, sizeof(xllm_content_part));
    if ( !tMessage.pParts ) {
        return XRT_NET_ERROR;
    }

    tMessage.iPartCount = 1u;
    tMessage.pParts[0].eKind = XLLM_PART_TEXT;
    tMessage.pParts[0].as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
    tMessage.pParts[0].as.tSource.sMimeType = xllm__dup_cstr("text/plain");
    tMessage.pParts[0].as.tSource.as.sText = xllm__dup_cstr(pOutput->sText);
    if ( !tMessage.pParts[0].as.tSource.as.sText ) {
        xllm__message_free(&tMessage);
        return XRT_NET_ERROR;
    }

    if ( xllm__append_buffer(
            (void **)&pSession->pHistory,
            sizeof(tMessage),
            &pSession->iHistoryCount,
            &pSession->iHistoryCapacity,
            &tMessage
         ) != XRT_NET_OK ) {
        xllm__message_free(&tMessage);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__session_commit_response_locked(xllm_session *pSession, const xllm_response *pResponse)
{
    size_t i;

    if ( !pSession || !pResponse ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < pResponse->iOutputCount; ++i ) {
        const xllm_output_item *pOutput = &pResponse->pOutputs[i];
        switch ( pOutput->eKind ) {
            case XLLM_OUTPUT_MESSAGE:
                if ( xllm__session_append_response_message_locked(pSession, &pOutput->as.tMessage) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                break;
            case XLLM_OUTPUT_TOOL_CALL:
                if ( xllm__session_append_response_tool_call_locked(pSession, &pOutput->as.tToolCall) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                break;
            case XLLM_OUTPUT_REFUSAL:
                if ( xllm__session_append_response_refusal_locked(pSession, &pOutput->as.tRefusal) != XRT_NET_OK ) {
                    return XRT_NET_ERROR;
                }
                break;
            case XLLM_OUTPUT_THINKING:
            default:
                break;
        }
    }

    return XRT_NET_OK;
}

static size_t xllm__request_leading_system_count(const xllm_request *pRequest)
{
    size_t i = 0u;

    if ( !pRequest ) {
        return 0u;
    }

    while ( i < pRequest->iMessageCount && pRequest->pMessages[i].eRole == XLLM_ROLE_SYSTEM ) {
        ++i;
    }

    return i;
}

static int xllm__request_insert_owned_messages(
    xllm_request *pRequest,
    size_t iInsertAt,
    xllm_message *pOwnedMessages,
    size_t iOwnedCount
)
{
    xllm_message *pNewMessages;
    size_t i;

    if ( !pRequest ) {
        return XRT_NET_ERROR;
    }

    if ( !pOwnedMessages || iOwnedCount == 0u ) {
        return XRT_NET_OK;
    }

    if ( iInsertAt > pRequest->iMessageCount ) {
        iInsertAt = pRequest->iMessageCount;
    }

    pNewMessages = (xllm_message *)xrtCalloc(pRequest->iMessageCount + iOwnedCount, sizeof(xllm_message));
    if ( !pNewMessages ) {
        xllm__message_array_free(pOwnedMessages, iOwnedCount);
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iInsertAt; ++i ) {
        pNewMessages[i] = pRequest->pMessages[i];
        memset(&pRequest->pMessages[i], 0, sizeof(xllm_message));
    }
    for ( i = 0; i < iOwnedCount; ++i ) {
        pNewMessages[iInsertAt + i] = pOwnedMessages[i];
        memset(&pOwnedMessages[i], 0, sizeof(xllm_message));
    }
    for ( i = iInsertAt; i < pRequest->iMessageCount; ++i ) {
        pNewMessages[iOwnedCount + i] = pRequest->pMessages[i];
        memset(&pRequest->pMessages[i], 0, sizeof(xllm_message));
    }

    xrtFree(pRequest->pMessages);
    xrtFree(pOwnedMessages);
    pRequest->pMessages = pNewMessages;
    pRequest->iMessageCount += iOwnedCount;
    return XRT_NET_OK;
}

static int xllm__summary_append_part_snippet(xllm__text_builder *pBuilder, const xllm_content_part *pPart)
{
    if ( !pBuilder || !pPart ) {
        return XRT_NET_ERROR;
    }

    switch ( pPart->eKind ) {
        case XLLM_PART_TEXT:
        case XLLM_PART_JSON:
            if ( pPart->as.tSource.eKind == XLLM_SOURCE_INLINE_TEXT && pPart->as.tSource.as.sText ) {
                return xllm__text_builder_append_snippet(pBuilder, pPart->as.tSource.as.sText, 120u);
            }
            return xllm__text_builder_append_cstr(pBuilder, pPart->eKind == XLLM_PART_JSON ? "[json]" : "[text]");
        case XLLM_PART_IMAGE:
            return xllm__text_builder_append_cstr(pBuilder, "[image]");
        case XLLM_PART_FILE:
            return xllm__text_builder_append_cstr(pBuilder, "[file]");
        case XLLM_PART_AUDIO:
            return xllm__text_builder_append_cstr(pBuilder, "[audio]");
        case XLLM_PART_VIDEO:
            return xllm__text_builder_append_cstr(pBuilder, "[video]");
        default:
            return xllm__text_builder_append_cstr(pBuilder, "[part]");
    }
}

static int xllm__summary_append_message_line(xllm__text_builder *pBuilder, const xllm_message *pMessage)
{
    size_t i;
    bool bHasContent = false;

    if ( !pBuilder || !pMessage ) {
        return XRT_NET_ERROR;
    }

    switch ( pMessage->eRole ) {
        case XLLM_ROLE_SYSTEM:
            if ( xllm__text_builder_append_cstr(pBuilder, "system: ") != XRT_NET_OK ) return XRT_NET_ERROR;
            break;
        case XLLM_ROLE_USER:
            if ( xllm__text_builder_append_cstr(pBuilder, "user: ") != XRT_NET_OK ) return XRT_NET_ERROR;
            break;
        case XLLM_ROLE_ASSISTANT:
            if ( xllm__text_builder_append_cstr(pBuilder, "assistant: ") != XRT_NET_OK ) return XRT_NET_ERROR;
            break;
        case XLLM_ROLE_TOOL:
            if ( xllm__text_builder_append_cstr(pBuilder, "tool: ") != XRT_NET_OK ) return XRT_NET_ERROR;
            break;
        default:
            if ( xllm__text_builder_append_cstr(pBuilder, "message: ") != XRT_NET_OK ) return XRT_NET_ERROR;
            break;
    }

    if ( pMessage->eRole == XLLM_ROLE_TOOL && pMessage->sToolCallId ) {
        if ( xllm__text_builder_append_cstr(pBuilder, "call_id=") != XRT_NET_OK ||
             xllm__text_builder_append_snippet(pBuilder, pMessage->sToolCallId, 48u) != XRT_NET_OK ||
             xllm__text_builder_append_cstr(pBuilder, " ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
    }

    for ( i = 0; i < pMessage->iToolCallCount; ++i ) {
        const xllm_tool_call *pToolCall = &pMessage->pToolCalls[i];

        if ( bHasContent && xllm__text_builder_append_cstr(pBuilder, " | ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__text_builder_append_cstr(pBuilder, "tool_call ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__text_builder_append_snippet(
                pBuilder,
                pToolCall->sToolName ? pToolCall->sToolName : pToolCall->sToolId,
                48u
             ) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( pToolCall->sArgumentsJson ) {
            if ( xllm__text_builder_append_cstr(pBuilder, "(") != XRT_NET_OK ||
                 xllm__text_builder_append_snippet(pBuilder, pToolCall->sArgumentsJson, 96u) != XRT_NET_OK ||
                 xllm__text_builder_append_cstr(pBuilder, ")") != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
        }
        bHasContent = true;
    }

    for ( i = 0; i < pMessage->iPartCount; ++i ) {
        if ( bHasContent && xllm__text_builder_append_cstr(pBuilder, " | ") != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__summary_append_part_snippet(pBuilder, &pMessage->pParts[i]) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        bHasContent = true;
    }

    if ( !bHasContent && xllm__text_builder_append_cstr(pBuilder, "(empty)") != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    return xllm__text_builder_append_cstr(pBuilder, "\n");
}

static char *xllm__session_build_rolling_summary(
    const char *sPreviousSummary,
    const xllm_message *pMessages,
    size_t iMessageCount
)
{
    xllm__text_builder tBuilder;
    size_t i;

    xllm__text_builder_init(&tBuilder, 4096u);

    if ( sPreviousSummary && sPreviousSummary[0] != '\0' ) {
        if ( xllm__text_builder_append_cstr(&tBuilder, "Previous summary:\n") != XRT_NET_OK ||
             xllm__text_builder_append_snippet(&tBuilder, sPreviousSummary, 1536u) != XRT_NET_OK ||
             xllm__text_builder_append_cstr(&tBuilder, "\n\n") != XRT_NET_OK ) {
            xllm__text_builder_reset(&tBuilder);
            return NULL;
        }
    }

    if ( pMessages && iMessageCount != 0u ) {
        if ( xllm__text_builder_append_cstr(&tBuilder, "Recently compacted turns:\n") != XRT_NET_OK ) {
            xllm__text_builder_reset(&tBuilder);
            return NULL;
        }
        for ( i = 0; i < iMessageCount; ++i ) {
            if ( xllm__summary_append_message_line(&tBuilder, &pMessages[i]) != XRT_NET_OK ) {
                xllm__text_builder_reset(&tBuilder);
                return NULL;
            }
        }
    }

    if ( !tBuilder.sText ) {
        return xllm__dup_cstr("");
    }

    return tBuilder.sText;
}

static char *xllm__session_build_summary_prompt_text(
    const char *sPreviousSummary,
    const xllm_message *pMessages,
    size_t iMessageCount
)
{
    xllm__text_builder tBuilder;
    size_t i;

    xllm__text_builder_init(&tBuilder, 12288u);
    if ( xllm__text_builder_append_cstr(&tBuilder, "Update the rolling session summary.\n\n") != XRT_NET_OK ||
         xllm__text_builder_append_cstr(&tBuilder, "Previous summary:\n") != XRT_NET_OK ) {
        xllm__text_builder_reset(&tBuilder);
        return NULL;
    }

    if ( sPreviousSummary && sPreviousSummary[0] != '\0' ) {
        if ( xllm__text_builder_append_cstr(&tBuilder, sPreviousSummary) != XRT_NET_OK ) {
            xllm__text_builder_reset(&tBuilder);
            return NULL;
        }
    } else if ( xllm__text_builder_append_cstr(&tBuilder, "(none)") != XRT_NET_OK ) {
        xllm__text_builder_reset(&tBuilder);
        return NULL;
    }

    if ( xllm__text_builder_append_cstr(&tBuilder, "\n\nNewly compacted conversation:\n") != XRT_NET_OK ) {
        xllm__text_builder_reset(&tBuilder);
        return NULL;
    }

    if ( pMessages && iMessageCount != 0u ) {
        for ( i = 0; i < iMessageCount; ++i ) {
            if ( xllm__summary_append_message_line(&tBuilder, &pMessages[i]) != XRT_NET_OK ) {
                xllm__text_builder_reset(&tBuilder);
                return NULL;
            }
        }
    } else if ( xllm__text_builder_append_cstr(&tBuilder, "(none)\n") != XRT_NET_OK ) {
        xllm__text_builder_reset(&tBuilder);
        return NULL;
    }

    if ( xllm__text_builder_append_cstr(&tBuilder, "\nWrite the updated summary now.\n") != XRT_NET_OK ) {
        xllm__text_builder_reset(&tBuilder);
        return NULL;
    }

    if ( !tBuilder.sText ) {
        return xllm__dup_cstr("");
    }

    return tBuilder.sText;
}

static char *xllm__session_try_model_summary_locked(
    xllm_session *pSession,
    const char *sPreviousSummary,
    const xllm_message *pMessages,
    size_t iMessageCount,
    xllm__session_compact_trace_state *pTraceState
)
{
    const char *sSummaryProfileId;
    xllm_turn tTurn;
    xllm_request tRequest;
    xllm_call_options tCallOptions;
    xllm_response *pResponse = NULL;
    char *sPromptText = NULL;
    char *sSummaryText = NULL;
    int32 iStatus;

    if ( !pSession || !pSession->pRuntime ) {
        return NULL;
    }

    sSummaryProfileId = pSession->tOptions.sSummarizerProfileId;
    if ( !sSummaryProfileId ||
         !xllm__runtime_find_profile(pSession->pRuntime, sSummaryProfileId) ) {
        sSummaryProfileId = pSession->sProfileId;
    }
    if ( !sSummaryProfileId ||
         !xllm__runtime_find_profile(pSession->pRuntime, sSummaryProfileId) ) {
        return NULL;
    }
    if ( pTraceState ) {
        pTraceState->bRemoteSummaryAttempted = true;
        pTraceState->sSummaryProfileId = sSummaryProfileId;
    }

    sPromptText = xllm__session_build_summary_prompt_text(
        sPreviousSummary,
        pMessages,
        iMessageCount
    );
    if ( !sPromptText ) {
        return NULL;
    }

    xllm_turn_init(&tTurn);
    xllm_request_init(&tRequest);
    xllm_call_options_init(&tCallOptions);
    tTurn.eSlot = XLLM_SLOT_TEXT;
    tTurn.eSystemMode = XLLM_SYSTEM_REPLACE;
    tTurn.tGeneration.tTemperature.bSet = true;
    tTurn.tGeneration.tTemperature.fValue = 0.1;
    tTurn.tGeneration.tMaxOutputTokens.bSet = true;
    tTurn.tGeneration.tMaxOutputTokens.iValue = 512u;
    tTurn.tReasoning.tEnabled.bSet = true;
    tTurn.tReasoning.tEnabled.bValue = false;
    tCallOptions.eStreamMode = XLLM_STREAM_OFF;

    iStatus = xllm_turn_set_system_prompt(&tTurn, xllm__kSessionSummarySystemPrompt);
    if ( iStatus == XRT_NET_OK ) {
        iStatus = xllm_turn_add_user_text(&tTurn, sPromptText);
    }
    if ( iStatus == XRT_NET_OK ) {
        iStatus = xllm__build_request_from_turn(&tRequest, sSummaryProfileId, NULL, &tTurn);
    }
    if ( iStatus == XRT_NET_OK ) {
        iStatus = xllm_chat(pSession->pRuntime, &tRequest, &tCallOptions, &pResponse);
    }
    if ( iStatus == XRT_NET_OK &&
         pResponse &&
         pResponse->eStatus != XLLM_STATUS_CANCELLED &&
         pResponse->eStatus != XLLM_STATUS_ERRORED &&
         pResponse->eStatus != XLLM_STATUS_TOOL_CALL_REQUIRED ) {
        sSummaryText = xllm__dup_trimmed_cstr(xllm_response_get_text(pResponse));
        if ( sSummaryText && sSummaryText[0] == '\0' ) {
            xllm__free_cstr(&sSummaryText);
        }
        if ( sSummaryText && pTraceState ) {
            pTraceState->bRemoteSummarySucceeded = true;
        }
    }

    xllm_response_free(pResponse);
    xllm_request_reset(&tRequest);
    xllm_turn_reset(&tTurn);
    xllm__free_cstr(&sPromptText);
    return sSummaryText;
}

static int xllm__session_build_summary_message_array(
    const char *sSummary,
    uint32 uSummaryTurns,
    xllm_message **ppMessages,
    size_t *piMessageCount
)
{
    xllm_message *pMessages;
    char sPrefix[96];
    xllm__text_builder tBuilder;

    if ( !ppMessages || !piMessageCount ) {
        return XRT_NET_ERROR;
    }

    *ppMessages = NULL;
    *piMessageCount = 0u;
    if ( !sSummary || sSummary[0] == '\0' ) {
        return XRT_NET_OK;
    }

    pMessages = (xllm_message *)xrtCalloc(1u, sizeof(xllm_message));
    if ( !pMessages ) {
        return XRT_NET_ERROR;
    }

    xllm__text_builder_init(&tBuilder, 0u);
    if ( snprintf(sPrefix, sizeof(sPrefix), "Session summary (%u turns):\n", (unsigned)uSummaryTurns) <= 0 ||
         xllm__text_builder_append_cstr(&tBuilder, sPrefix) != XRT_NET_OK ||
         xllm__text_builder_append_cstr(&tBuilder, sSummary) != XRT_NET_OK ) {
        xllm__text_builder_reset(&tBuilder);
        xrtFree(pMessages);
        return XRT_NET_ERROR;
    }

    pMessages[0].eRole = XLLM_ROLE_SYSTEM;
    pMessages[0].pParts = (xllm_content_part *)xrtCalloc(1u, sizeof(xllm_content_part));
    if ( !pMessages[0].pParts ) {
        xllm__text_builder_reset(&tBuilder);
        xrtFree(pMessages);
        return XRT_NET_ERROR;
    }

    pMessages[0].iPartCount = 1u;
    pMessages[0].pParts[0].eKind = XLLM_PART_TEXT;
    pMessages[0].pParts[0].as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
    pMessages[0].pParts[0].as.tSource.sMimeType = xllm__dup_cstr("text/plain");
    pMessages[0].pParts[0].as.tSource.as.sText = tBuilder.sText;
    if ( !pMessages[0].pParts[0].as.tSource.sMimeType || !pMessages[0].pParts[0].as.tSource.as.sText ) {
        tBuilder.sText = NULL;
        xllm__text_builder_reset(&tBuilder);
        xllm__message_array_free(pMessages, 1u);
        return XRT_NET_ERROR;
    }

    tBuilder.sText = NULL;
    xllm__text_builder_reset(&tBuilder);
    *ppMessages = pMessages;
    *piMessageCount = 1u;
    return XRT_NET_OK;
}

static int xllm__session_build_request_snapshot(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    xllm_request *pOut
)
{
    xllm_message *pHistorySnapshot = NULL;
    xllm_message *pSummaryMessages = NULL;
    size_t iHistoryCount = 0u;
    size_t iSummaryMessageCount = 0u;
    char *sProfileId = NULL;
    char *sSystemPrompt = NULL;
    char *sSessionSummary = NULL;
    uint32 uSummaryTurns = 0u;
    int32 iStatus;

    if ( !pSession || !pTurn || !pOut ) {
        return XRT_NET_ERROR;
    }

    xllm_request_init(pOut);

    xllm__session_lock(pSession);
    sProfileId = xllm__dup_cstr(pSession->sProfileId);
    sSystemPrompt = xllm__dup_cstr(pSession->sSystemPrompt);
    sSessionSummary = xllm__dup_cstr(pSession->sSessionSummary);
    uSummaryTurns = pSession->uSummaryTurns;
    if ( sProfileId &&
         xllm__message_array_clone(&pHistorySnapshot, &iHistoryCount, pSession->pHistory, pSession->iHistoryCount) != XRT_NET_OK ) {
        xllm__session_unlock(pSession);
        xllm__free_cstr(&sProfileId);
        xllm__free_cstr(&sSystemPrompt);
        xllm__free_cstr(&sSessionSummary);
        return XRT_NET_ERROR;
    }
    xllm__session_unlock(pSession);

    if ( !sProfileId ) {
        xllm__message_array_free(pHistorySnapshot, iHistoryCount);
        xllm__free_cstr(&sSystemPrompt);
        xllm__free_cstr(&sSessionSummary);
        return XRT_NET_ERROR;
    }

    iStatus = xllm__build_request_from_turn(pOut, sProfileId, sSystemPrompt, pTurn);
    xllm__free_cstr(&sProfileId);
    xllm__free_cstr(&sSystemPrompt);
    if ( iStatus != XRT_NET_OK ) {
        xllm__message_array_free(pHistorySnapshot, iHistoryCount);
        xllm__free_cstr(&sSessionSummary);
        return iStatus;
    }

    if ( xllm__session_build_summary_message_array(
            sSessionSummary,
            uSummaryTurns,
            &pSummaryMessages,
            &iSummaryMessageCount
         ) != XRT_NET_OK ) {
        xllm__free_cstr(&sSessionSummary);
        xllm__message_array_free(pHistorySnapshot, iHistoryCount);
        xllm_request_reset(pOut);
        return XRT_NET_ERROR;
    }
    xllm__free_cstr(&sSessionSummary);

    if ( xllm__request_insert_owned_messages(
            pOut,
            xllm__request_leading_system_count(pOut),
            pHistorySnapshot,
            iHistoryCount
         ) != XRT_NET_OK ) {
        xllm__message_array_free(pSummaryMessages, iSummaryMessageCount);
        xllm_request_reset(pOut);
        return XRT_NET_ERROR;
    }

    if ( xllm__request_insert_owned_messages(
            pOut,
            xllm__request_leading_system_count(pOut),
            pSummaryMessages,
            iSummaryMessageCount
         ) != XRT_NET_OK ) {
        xllm_request_reset(pOut);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static uint32 xllm__session_snapshot_input_tokens(xllm_session *pSession)
{
    xllm_turn tTurn;
    xllm_request tRequest;
    xllm_token_count_result tTokens;
    uint32 uInputTokens = 0u;

    if ( !pSession ) {
        return 0u;
    }

    xllm_turn_init(&tTurn);
    if ( xllm__session_build_request_snapshot(pSession, &tTurn, &tRequest) == XRT_NET_OK ) {
        memset(&tTokens, 0, sizeof(tTokens));
        if ( xllm_count_tokens(pSession->pRuntime, &tRequest, &tTokens, NULL) == XRT_NET_OK ) {
            uInputTokens = tTokens.uInputTokens;
        }
        xllm_request_reset(&tRequest);
    }
    xllm_turn_reset(&tTurn);
    return uInputTokens;
}

static int xllm__session_snapshot_budget(
    xllm_session *pSession,
    uint32 *puInputTokens,
    uint32 *puTargetInputTokens
)
{
    xllm_turn tTurn;
    xllm_request tRequest;
    xllm_token_count_result tTokens;
    const xllm_profile *pProfile;
    const xllm_model_binding *pBinding = NULL;
    uint32 uReservedOutputTokens = 0u;
    int32 iStatus;

    if ( puInputTokens ) {
        *puInputTokens = 0u;
    }
    if ( puTargetInputTokens ) {
        *puTargetInputTokens = 0u;
    }
    if ( !pSession ) {
        return XRT_NET_ERROR;
    }

    xllm__session_lock(pSession);
    uReservedOutputTokens = pSession->tOptions.uReserveOutputTokens;
    xllm__session_unlock(pSession);

    xllm_turn_init(&tTurn);
    iStatus = xllm__session_build_request_snapshot(pSession, &tTurn, &tRequest);
    if ( iStatus != XRT_NET_OK ) {
        xllm_turn_reset(&tTurn);
        return iStatus;
    }

    memset(&tTokens, 0, sizeof(tTokens));
    iStatus = xllm_count_tokens(pSession->pRuntime, &tRequest, &tTokens, NULL);
    if ( iStatus != XRT_NET_OK ) {
        xllm_request_reset(&tRequest);
        xllm_turn_reset(&tTurn);
        return iStatus;
    }

    if ( puInputTokens ) {
        *puInputTokens = tTokens.uInputTokens;
    }

    pProfile = xllm__runtime_find_profile(pSession->pRuntime, tRequest.sProfileId);
    if ( pProfile ) {
        pBinding = xllm__request_requires_multimodal(&tRequest)
            ? &pProfile->tModels.tMultimodal
            : &pProfile->tModels.tText;
    }

    if ( uReservedOutputTokens == 0u ) {
        uReservedOutputTokens = tTokens.uEstimatedOutputReserve;
    }
    if ( uReservedOutputTokens == 0u && pBinding ) {
        uReservedOutputTokens = pBinding->tCaps.uRecommendedOutputReserve;
    }
    if ( uReservedOutputTokens == 0u && pBinding ) {
        uReservedOutputTokens = pBinding->tCaps.uMaxOutputTokens;
    }
    if ( uReservedOutputTokens == 0u ) {
        uReservedOutputTokens = 1024u;
    }

    if ( puTargetInputTokens && pBinding ) {
        if ( pBinding->tCaps.uMaxInputTokens != 0u ) {
            *puTargetInputTokens = pBinding->tCaps.uMaxInputTokens;
        } else if ( pBinding->tCaps.uMaxContextTokens > uReservedOutputTokens ) {
            *puTargetInputTokens = pBinding->tCaps.uMaxContextTokens - uReservedOutputTokens;
        } else if ( pBinding->tCaps.uMaxContextTokens != 0u && uReservedOutputTokens == 0u ) {
            *puTargetInputTokens = pBinding->tCaps.uMaxContextTokens;
        }
    }

    xllm_request_reset(&tRequest);
    xllm_turn_reset(&tTurn);
    return XRT_NET_OK;
}

static bool xllm__session_should_auto_compact(xllm_session *pSession)
{
    bool bEnableAutoCompact;
    bool bTriggered;
    double fCompactTriggerRatio;
    uint32 uCompactTriggerTurns;
    uint32 uKeepRecentTurns;
    uint32 uCommittedTurns;
    uint32 uInputTokens = 0u;
    uint32 uTargetInputTokens = 0u;

    if ( !pSession ) {
        return false;
    }

    xllm__session_lock(pSession);
    bEnableAutoCompact = pSession->tOptions.bEnableAutoCompact;
    fCompactTriggerRatio = pSession->tOptions.fCompactTriggerRatio;
    uCompactTriggerTurns = pSession->tOptions.uCompactTriggerTurns;
    uKeepRecentTurns = pSession->tOptions.uKeepRecentTurns;
    uCommittedTurns = pSession->uCommittedTurns;
    xllm__session_unlock(pSession);

    if ( !bEnableAutoCompact || uCommittedTurns == 0u ) {
        xllm__session_trace_auto_compact_check(
            pSession,
            false,
            uCommittedTurns,
            uKeepRecentTurns,
            0u,
            0u,
            uCompactTriggerTurns,
            fCompactTriggerRatio
        );
        return false;
    }
    if ( uCompactTriggerTurns != 0u && uCommittedTurns < uCompactTriggerTurns ) {
        xllm__session_trace_auto_compact_check(
            pSession,
            false,
            uCommittedTurns,
            uKeepRecentTurns,
            0u,
            0u,
            uCompactTriggerTurns,
            fCompactTriggerRatio
        );
        return false;
    }
    if ( uKeepRecentTurns != 0u && uCommittedTurns <= uKeepRecentTurns ) {
        xllm__session_trace_auto_compact_check(
            pSession,
            false,
            uCommittedTurns,
            uKeepRecentTurns,
            0u,
            0u,
            uCompactTriggerTurns,
            fCompactTriggerRatio
        );
        return false;
    }

    if ( xllm__session_snapshot_budget(pSession, &uInputTokens, &uTargetInputTokens) != XRT_NET_OK ) {
        xllm__session_trace_auto_compact_check(
            pSession,
            false,
            uCommittedTurns,
            uKeepRecentTurns,
            uInputTokens,
            uTargetInputTokens,
            uCompactTriggerTurns,
            fCompactTriggerRatio
        );
        return false;
    }
    if ( uTargetInputTokens == 0u ) {
        xllm__session_trace_auto_compact_check(
            pSession,
            false,
            uCommittedTurns,
            uKeepRecentTurns,
            uInputTokens,
            uTargetInputTokens,
            uCompactTriggerTurns,
            fCompactTriggerRatio
        );
        return false;
    }

    if ( fCompactTriggerRatio <= 0.0 || fCompactTriggerRatio > 1.0 ) {
        fCompactTriggerRatio = 0.85;
    }

    bTriggered = (double)uInputTokens >= ((double)uTargetInputTokens * fCompactTriggerRatio);
    if ( bTriggered ) {
        xllm__session_logf(
            pSession,
            XLLM_LOG_DEBUG,
            "xllm.session",
            "auto compact triggered: committed_turns=%u input_tokens=%u target_input_tokens=%u ratio=%.2f",
            (unsigned)uCommittedTurns,
            (unsigned)uInputTokens,
            (unsigned)uTargetInputTokens,
            fCompactTriggerRatio
        );
    }
    xllm__session_trace_auto_compact_check(
        pSession,
        bTriggered,
        uCommittedTurns,
        uKeepRecentTurns,
        uInputTokens,
        uTargetInputTokens,
        uCompactTriggerTurns,
        fCompactTriggerRatio
    );
    return bTriggered;
}

static int xllm__session_commit_turn(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    const xllm_response *pResponse
)
{
    int32 iStatus = XRT_NET_OK;

    if ( !pSession || !pTurn || !pResponse ) {
        return XRT_NET_ERROR;
    }

    xllm__session_lock(pSession);
    if ( xllm__session_append_history_array_locked(pSession, pTurn->pMessages, pTurn->iMessageCount) != XRT_NET_OK ||
         xllm__session_commit_response_locked(pSession, pResponse) != XRT_NET_OK ) {
        iStatus = XRT_NET_ERROR;
    } else {
        ++pSession->uCommittedTurns;
    }
    xllm__session_unlock(pSession);
    return iStatus;
}

static xllm__send_async_task *xllm__send_async_task_create(
    xllm *pLlm,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions
)
{
    xllm__send_async_task *pTask;

    if ( !pLlm || !pTurn ) {
        return NULL;
    }

    pTask = (xllm__send_async_task *)xrtCalloc(1, sizeof(*pTask));
    if ( !pTask ) {
        return NULL;
    }

    pTask->pLlm = pLlm;
    if ( xllm__turn_clone(&pTask->tTurn, pTurn) != XRT_NET_OK ) {
        xrtFree(pTask);
        return NULL;
    }

    if ( pOptions ) {
        if ( xllm__call_options_clone(&pTask->tOptions, pOptions) != XRT_NET_OK ) {
            xllm_turn_reset(&pTask->tTurn);
            xrtFree(pTask);
            return NULL;
        }
        pTask->bHasOptions = true;
    }

    return pTask;
}

static void xllm__send_async_task_destroy(xllm__send_async_task *pTask)
{
    if ( !pTask ) {
        return;
    }

    xllm_turn_reset(&pTask->tTurn);
    if ( pTask->bHasOptions ) {
        xllm__call_options_reset(&pTask->tOptions);
    }
    xrtFree(pTask);
}

static int32 xllm__send_async_task_run(xllm__send_async_task *pTask, xfuture_result *pOut)
{
    xllm_response *pResponse = NULL;
    int32 iStatus;

    if ( !pTask ) {
        return xllm__async_future_result_error(pOut, XRT_NET_ERROR, "xllm send async task is null");
    }

    iStatus = xllm_send(
        pTask->pLlm,
        &pTask->tTurn,
        pTask->bHasOptions ? &pTask->tOptions : NULL,
        &pResponse
    );

    if ( iStatus == XRT_NET_OK ) {
        memset(pOut, 0, sizeof(*pOut));
        pOut->iStatus = XRT_NET_OK;
        pOut->pValue = pResponse;
    } else {
        if ( pResponse ) {
            xllm_response_free(pResponse);
        }
        (void)xllm__async_future_result_error(pOut, iStatus, "xllm async send failed");
    }

    xllm__send_async_task_destroy(pTask);
    return pOut ? pOut->iStatus : iStatus;
}

static int32 xllm__send_async_task_thread_fn(ptr pArg, xfuture_result *pOut)
{
    return xllm__send_async_task_run((xllm__send_async_task *)pArg, pOut);
}

static int32 xllm__send_async_task_engine_fn(xnetworker *pWorker, ptr pArg, xfuture_result *pOut)
{
    (void)pWorker;
    return xllm__send_async_task_run((xllm__send_async_task *)pArg, pOut);
}

static int32 xllm__send_async_task_co_fn(ptr pArg, xfuture_result *pOut)
{
    return xllm__send_async_task_run((xllm__send_async_task *)pArg, pOut);
}

static xllm__session_async_chat_task *xllm__session_async_chat_task_create(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions
)
{
    xllm__session_async_chat_task *pTask;

    if ( !pSession || !pTurn ) {
        return NULL;
    }

    pTask = (xllm__session_async_chat_task *)xrtCalloc(1, sizeof(*pTask));
    if ( !pTask ) {
        return NULL;
    }

    pTask->pSession = pSession;
    if ( xllm__turn_clone(&pTask->tTurn, pTurn) != XRT_NET_OK ) {
        xrtFree(pTask);
        return NULL;
    }

    if ( pOptions ) {
        if ( xllm__call_options_clone(&pTask->tOptions, pOptions) != XRT_NET_OK ) {
            xllm_turn_reset(&pTask->tTurn);
            xrtFree(pTask);
            return NULL;
        }
        pTask->bHasOptions = true;
    }

    return pTask;
}

static void xllm__session_async_chat_task_destroy(xllm__session_async_chat_task *pTask)
{
    if ( !pTask ) {
        return;
    }

    xllm_turn_reset(&pTask->tTurn);
    if ( pTask->bHasOptions ) {
        xllm__call_options_reset(&pTask->tOptions);
    }
    xrtFree(pTask);
}

static int32 xllm__session_async_chat_task_run(xllm__session_async_chat_task *pTask, xfuture_result *pOut)
{
    xllm_response *pResponse = NULL;
    int32 iStatus;

    if ( !pTask ) {
        return xllm__async_future_result_error(pOut, XRT_NET_ERROR, "xllm session async task is null");
    }

    iStatus = xllm_session_chat(
        pTask->pSession,
        &pTask->tTurn,
        pTask->bHasOptions ? &pTask->tOptions : NULL,
        &pResponse
    );

    if ( iStatus == XRT_NET_OK ) {
        memset(pOut, 0, sizeof(*pOut));
        pOut->iStatus = XRT_NET_OK;
        pOut->pValue = pResponse;
    } else {
        if ( pResponse ) {
            xllm_response_free(pResponse);
        }
        (void)xllm__async_future_result_error(pOut, iStatus, "xllm session async chat failed");
    }

    xllm__session_async_chat_task_destroy(pTask);
    return pOut ? pOut->iStatus : iStatus;
}

static int32 xllm__session_async_chat_task_thread_fn(ptr pArg, xfuture_result *pOut)
{
    return xllm__session_async_chat_task_run((xllm__session_async_chat_task *)pArg, pOut);
}

static int32 xllm__session_async_chat_task_engine_fn(xnetworker *pWorker, ptr pArg, xfuture_result *pOut)
{
    (void)pWorker;
    return xllm__session_async_chat_task_run((xllm__session_async_chat_task *)pArg, pOut);
}

static int32 xllm__session_async_chat_task_co_fn(ptr pArg, xfuture_result *pOut)
{
    return xllm__session_async_chat_task_run((xllm__session_async_chat_task *)pArg, pOut);
}

XLLM_API xllm *xllm_create(xllm_runtime *pRuntime, const xllm_create_options *pOptions)
{
    xllm *pLlm;

    if ( !pRuntime ) {
        return NULL;
    }

    pLlm = (xllm *)xrtCalloc(1, sizeof(*pLlm));
    if ( !pLlm ) {
        return NULL;
    }

    pLlm->pRuntime = pRuntime;
    xllm_call_options_init(&pLlm->tDefaultCallOptions);

    if ( pOptions ) {
        if ( pOptions->sInitialProfileId ) {
            if ( !xllm__runtime_find_profile(pRuntime, pOptions->sInitialProfileId) ) {
                xrtFree(pLlm);
                return NULL;
            }
            pLlm->sProfileId = xllm__dup_cstr(pOptions->sInitialProfileId);
        }
        pLlm->sSystemPrompt = xllm__dup_cstr(pOptions->sSystemPrompt);
        if ( xllm__call_options_clone(&pLlm->tDefaultCallOptions, &pOptions->tDefaultCallOptions) != XRT_NET_OK ) {
            xllm__free_cstr(&pLlm->sProfileId);
            xllm__free_cstr(&pLlm->sSystemPrompt);
            xrtFree(pLlm);
            return NULL;
        }
    }

    return pLlm;
}

XLLM_API void xllm_destroy(xllm *pLlm)
{
    if ( !pLlm ) {
        return;
    }

    xllm__free_cstr(&pLlm->sProfileId);
    xllm__free_cstr(&pLlm->sSystemPrompt);
    xllm__call_options_reset(&pLlm->tDefaultCallOptions);
    xrtFree(pLlm);
}

XLLM_API int xllm_bind_profile(xllm *pLlm, const char *sProfileId)
{
    char *sCopy;

    if ( !pLlm || !sProfileId || !xllm__runtime_find_profile(pLlm->pRuntime, sProfileId) ) {
        return XRT_NET_ERROR;
    }

    sCopy = xllm__dup_cstr(sProfileId);
    if ( !sCopy ) {
        return XRT_NET_ERROR;
    }

    xllm__free_cstr(&pLlm->sProfileId);
    pLlm->sProfileId = sCopy;
    return XRT_NET_OK;
}

XLLM_API int xllm_set_system_prompt(xllm *pLlm, const char *sText)
{
    char *sCopy = NULL;

    if ( !pLlm ) {
        return XRT_NET_ERROR;
    }

    if ( sText ) {
        sCopy = xllm__dup_cstr(sText);
        if ( !sCopy ) {
            return XRT_NET_ERROR;
        }
    }

    xllm__free_cstr(&pLlm->sSystemPrompt);
    pLlm->sSystemPrompt = sCopy;
    return XRT_NET_OK;
}

XLLM_API const char *xllm_get_system_prompt(const xllm *pLlm)
{
    return pLlm ? pLlm->sSystemPrompt : NULL;
}

XLLM_API int xllm_set_tool_executor(xllm *pLlm, const xllm_tool_executor *pExecutor)
{
    if ( !pLlm ) {
        return XRT_NET_ERROR;
    }

    if ( pExecutor ) {
        pLlm->tToolExecutor = *pExecutor;
        pLlm->bHasToolExecutor = true;
    } else {
        memset(&pLlm->tToolExecutor, 0, sizeof(pLlm->tToolExecutor));
        pLlm->bHasToolExecutor = false;
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_set_tool_executor_async(xllm *pLlm, const xllm_tool_executor_async *pExecutor)
{
    if ( !pLlm ) {
        return XRT_NET_ERROR;
    }

    if ( pExecutor ) {
        pLlm->tToolExecutorAsync = *pExecutor;
        pLlm->bHasToolExecutorAsync = true;
    } else {
        memset(&pLlm->tToolExecutorAsync, 0, sizeof(pLlm->tToolExecutorAsync));
        pLlm->bHasToolExecutorAsync = false;
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_send(
    xllm *pLlm,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse
)
{
    xllm_request tRequest;
    int32 iStatus;

    if ( !pLlm || !pTurn || !ppResponse || !pLlm->sProfileId ) {
        return XRT_NET_ERROR;
    }

    xllm_request_init(&tRequest);
    iStatus = xllm__build_request_from_turn(&tRequest, pLlm->sProfileId, pLlm->sSystemPrompt, pTurn);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    iStatus = xllm__send_with_tool_loop(
        pLlm,
        &tRequest,
        xllm__resolve_call_options(&pLlm->tDefaultCallOptions, pOptions),
        ppResponse
    );
    xllm_request_reset(&tRequest);
    return iStatus;
}

XLLM_API xfuture *xllm_send_async_thread(
    xllm *pLlm,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions
)
{
    xllm__send_async_task *pTask;
    xfuture *pFuture;

    if ( !pLlm || !pTurn || !pLlm->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm send arguments are invalid");
    }

    pTask = xllm__send_async_task_create(pLlm, pTurn, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build request");
    }

    pFuture = xTaskRunThread(xllm__send_async_task_thread_fn, pTask, 0u);
    if ( !pFuture ) {
        xllm__send_async_task_destroy(pTask);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm async send task create failed");
    }
    return pFuture;
}

XLLM_API xfuture *xllm_send_async_engine(
    xllm *pLlm,
    xnetengine *pEngine,
    uint32 uAffinityKey,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions
)
{
    xllm__send_async_task *pTask;
    xfuture *pFuture;

    if ( !pLlm || !pTurn || !pLlm->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm send arguments are invalid");
    }

    pTask = xllm__send_async_task_create(pLlm, pTurn, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build request");
    }

    pFuture = xTaskRunEngine(pEngine, uAffinityKey, xllm__send_async_task_engine_fn, pTask);
    if ( !pFuture ) {
        xllm__send_async_task_destroy(pTask);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm async engine send task create failed");
    }
    return pFuture;
}

XLLM_API xfuture *xllm_send_async_co(
    xllm *pLlm,
    xcosched *pSched,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions,
    size_t iStackSize
)
{
    xllm__send_async_task *pTask;
    xfuture *pFuture;

    if ( !pLlm || !pTurn || !pLlm->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm send arguments are invalid");
    }

    pTask = xllm__send_async_task_create(pLlm, pTurn, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build request");
    }

    pFuture = xTaskRunCo(pSched, xllm__send_async_task_co_fn, pTask, iStackSize);
    if ( !pFuture ) {
        xllm__send_async_task_destroy(pTask);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm async coroutine send task create failed");
    }
    return pFuture;
}

XLLM_API int xllm_session_create(
    xllm_runtime *pRuntime,
    const xllm_session_options *pOptions,
    xllm_session **ppSession
)
{
    xllm_session *pSession;

    if ( !pRuntime || !ppSession ) {
        return XRT_NET_ERROR;
    }

    *ppSession = NULL;
    pSession = (xllm_session *)xrtCalloc(1, sizeof(*pSession));
    if ( !pSession ) {
        return XRT_NET_ERROR;
    }

    pSession->pRuntime = pRuntime;
    pSession->pMutex = xrtMutexCreate();
    if ( !pSession->pMutex ) {
        xrtFree(pSession);
        return XRT_NET_ERROR;
    }
    xllm_session_options_init(&pSession->tOptions);
    if ( pOptions ) {
        if ( xllm__session_options_clone(&pSession->tOptions, pOptions) != XRT_NET_OK ) {
            xrtMutexDestroy(pSession->pMutex);
            xrtFree(pSession);
            return XRT_NET_ERROR;
        }
    }

    if ( pSession->tOptions.sProfileId ) {
        pSession->sProfileId = xllm__dup_cstr(pSession->tOptions.sProfileId);
    }
    if ( pSession->tOptions.sSystemPrompt ) {
        pSession->sSystemPrompt = xllm__dup_cstr(pSession->tOptions.sSystemPrompt);
    }

    *ppSession = pSession;
    return XRT_NET_OK;
}

XLLM_API void xllm_session_destroy(xllm_session *pSession)
{
    if ( !pSession ) {
        return;
    }

    xllm__session_reset_locked(pSession);
    xllm__free_cstr(&pSession->sProfileId);
    xllm__free_cstr(&pSession->sSystemPrompt);
    xllm__session_options_reset(&pSession->tOptions);
    if ( pSession->pMutex ) {
        xrtMutexDestroy(pSession->pMutex);
    }
    xrtFree(pSession);
}

XLLM_API int xllm_session_set_system_prompt(xllm_session *pSession, const char *sText)
{
    char *sCopy = NULL;

    if ( !pSession ) {
        return XRT_NET_ERROR;
    }

    if ( sText ) {
        sCopy = xllm__dup_cstr(sText);
        if ( !sCopy ) {
            return XRT_NET_ERROR;
        }
    }

    xllm__free_cstr(&pSession->sSystemPrompt);
    pSession->sSystemPrompt = sCopy;
    return XRT_NET_OK;
}

XLLM_API int xllm_session_clear_history(xllm_session *pSession)
{
    if ( !pSession ) {
        return XRT_NET_ERROR;
    }

    xllm__session_lock(pSession);
    xllm__session_reset_locked(pSession);
    xllm__session_unlock(pSession);
    return XRT_NET_OK;
}

XLLM_API int xllm_session_compact(
    xllm_session *pSession,
    const xllm_compact_options *pOptions,
    xllm_compact_result *pResult
)
{
    xllm_message *pNewHistory = NULL;
    size_t iNewHistoryCount = 0u;
    xllm_compact_strategy eStrategy;
    uint32 uKeepRecentTurns;
    uint32 uRemovedTurns = 0u;
    uint32 uNewSummaryTurns = 0u;
    size_t iKeepStart;
    char *sOldSummary = NULL;
    char *sNewSummary = NULL;
    xllm__session_compact_trace_state tTraceState;

    if ( !pSession || !pResult ) {
        return XRT_NET_ERROR;
    }

    memset(pResult, 0, sizeof(*pResult));
    memset(&tTraceState, 0, sizeof(tTraceState));

    pResult->uInputTokensBefore = xllm__session_snapshot_input_tokens(pSession);
    tTraceState.uInputTokensBefore = pResult->uInputTokensBefore;

    xllm__session_lock(pSession);
    eStrategy = pOptions ? pOptions->eStrategy : pSession->tOptions.eCompactStrategy;
    if ( eStrategy == XLLM_COMPACT_CUSTOM ) {
        eStrategy = pSession->tOptions.eCompactStrategy;
    }
    if ( pOptions && pOptions->eMode == XLLM_COMPACT_TRUNCATE_ONLY ) {
        eStrategy = XLLM_COMPACT_TRUNCATE;
    }
    uKeepRecentTurns = pSession->tOptions.uKeepRecentTurns ? pSession->tOptions.uKeepRecentTurns : 4u;
    if ( pOptions && pOptions->eMode == XLLM_COMPACT_SUMMARIZE_OLDER_THAN_TURN ) {
        if ( pOptions->uOlderThanTurn >= pSession->uCommittedTurns ) {
            uKeepRecentTurns = 0u;
        } else {
            uKeepRecentTurns = pSession->uCommittedTurns - pOptions->uOlderThanTurn;
        }
    }
    tTraceState.eStrategy = eStrategy;
    tTraceState.uKeepRecentTurns = uKeepRecentTurns;
    tTraceState.uSummaryTurnsBefore = pSession->uSummaryTurns;

    iKeepStart = xllm__session_history_keep_start_index(
        pSession->pHistory,
        pSession->iHistoryCount,
        uKeepRecentTurns
    );
    uRemovedTurns = xllm__session_history_count_turns_prefix(pSession->pHistory, pSession->iHistoryCount, iKeepStart);
    tTraceState.uRemovedTurns = uRemovedTurns;
    if ( iKeepStart > 0u && iKeepStart < pSession->iHistoryCount ) {
        if ( eStrategy == XLLM_COMPACT_SUMMARIZE ) {
            sOldSummary = xllm__dup_cstr(pSession->sSessionSummary);
            if ( pSession->uSummaryTurns > 0u ) {
                uNewSummaryTurns = pSession->uSummaryTurns;
            }
            /* Hold the session lock so compaction sees a stable history snapshot while the
             * optional model-based summarizer runs. */
            sNewSummary = xllm__session_try_model_summary_locked(
                pSession,
                sOldSummary,
                pSession->pHistory,
                iKeepStart,
                &tTraceState
            );
            if ( !sNewSummary ) {
                sNewSummary = xllm__session_build_rolling_summary(
                    sOldSummary,
                    pSession->pHistory,
                    iKeepStart
                );
                if ( sNewSummary ) {
                    tTraceState.bLocalFallbackUsed = true;
                }
            }
            xllm__free_cstr(&sOldSummary);
        }
        if ( xllm__message_array_clone(
                &pNewHistory,
                &iNewHistoryCount,
                pSession->pHistory + iKeepStart,
                pSession->iHistoryCount - iKeepStart
             ) == XRT_NET_OK ) {
            xllm__session_history_reset_locked(pSession);
            pSession->pHistory = pNewHistory;
            pSession->iHistoryCount = iNewHistoryCount;
            pSession->iHistoryCapacity = iNewHistoryCount;
            pSession->uCommittedTurns = xllm__session_history_count_turns(pSession->pHistory, pSession->iHistoryCount);
            if ( eStrategy == XLLM_COMPACT_SUMMARIZE && sNewSummary ) {
                xllm__free_cstr(&pSession->sSessionSummary);
                pSession->sSessionSummary = sNewSummary;
                sNewSummary = NULL;
                pSession->uSummaryTurns = uNewSummaryTurns + uRemovedTurns;
                pResult->bSummarized = true;
            }
            pResult->bCompacted = true;
            tTraceState.uHistoryTurnsAfter = pSession->uCommittedTurns;
        }
    } else if ( iKeepStart >= pSession->iHistoryCount && pSession->iHistoryCount > 0u ) {
        if ( eStrategy == XLLM_COMPACT_SUMMARIZE ) {
            sOldSummary = xllm__dup_cstr(pSession->sSessionSummary);
            if ( pSession->uSummaryTurns > 0u ) {
                uNewSummaryTurns = pSession->uSummaryTurns;
            }
            sNewSummary = xllm__session_try_model_summary_locked(
                pSession,
                sOldSummary,
                pSession->pHistory,
                pSession->iHistoryCount,
                &tTraceState
            );
            if ( !sNewSummary ) {
                sNewSummary = xllm__session_build_rolling_summary(
                    sOldSummary,
                    pSession->pHistory,
                    pSession->iHistoryCount
                );
                if ( sNewSummary ) {
                    tTraceState.bLocalFallbackUsed = true;
                }
            }
            xllm__free_cstr(&sOldSummary);
        }
        xllm__session_history_reset_locked(pSession);
        if ( eStrategy == XLLM_COMPACT_SUMMARIZE && sNewSummary ) {
            xllm__free_cstr(&pSession->sSessionSummary);
            pSession->sSessionSummary = sNewSummary;
            sNewSummary = NULL;
            pSession->uSummaryTurns = uNewSummaryTurns + uRemovedTurns;
            pResult->bSummarized = true;
        }
        pResult->bCompacted = true;
        tTraceState.uHistoryTurnsAfter = pSession->uCommittedTurns;
    }
    tTraceState.uSummaryTurnsAfter = pSession->uSummaryTurns;
    xllm__session_unlock(pSession);
    xllm__free_cstr(&sOldSummary);
    xllm__free_cstr(&sNewSummary);

    pResult->uInputTokensAfter = xllm__session_snapshot_input_tokens(pSession);
    tTraceState.uInputTokensAfter = pResult->uInputTokensAfter;
    if ( !pResult->bCompacted ) {
        pResult->uInputTokensAfter = pResult->uInputTokensBefore;
        tTraceState.uInputTokensAfter = pResult->uInputTokensAfter;
    }
    xllm__session_logf(
        pSession,
        pResult->bCompacted ? XLLM_LOG_INFO : XLLM_LOG_DEBUG,
        "xllm.session",
        "compact result: compacted=%s summarized=%s strategy=%s removed_turns=%u input_before=%u input_after=%u summary_source=%s",
        pResult->bCompacted ? "true" : "false",
        pResult->bSummarized ? "true" : "false",
        xllm__compact_strategy_name(tTraceState.eStrategy),
        (unsigned)tTraceState.uRemovedTurns,
        (unsigned)tTraceState.uInputTokensBefore,
        (unsigned)tTraceState.uInputTokensAfter,
        tTraceState.bRemoteSummarySucceeded ? "remote" : (tTraceState.bLocalFallbackUsed ? "local_fallback" : "none")
    );
    xllm__session_trace_compact_result(pSession, &tTraceState, pResult);
    return XRT_NET_OK;
}

XLLM_API int xllm_session_chat(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse
)
{
    xllm_request tRequest;
    xllm_compact_result tCompactResult;
    bool bShouldAutoCompact = false;
    int32 iStatus;

    if ( !pSession || !pTurn || !ppResponse || !pSession->sProfileId ) {
        return XRT_NET_ERROR;
    }

    iStatus = xllm__session_build_request_snapshot(pSession, pTurn, &tRequest);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    iStatus = xllm_chat(pSession->pRuntime, &tRequest, pOptions, ppResponse);
    if ( iStatus == XRT_NET_OK && *ppResponse ) {
        if ( xllm__session_commit_turn(pSession, pTurn, *ppResponse) == XRT_NET_OK ) {
            bShouldAutoCompact = xllm__session_should_auto_compact(pSession);
        }
    }
    xllm_request_reset(&tRequest);

    if ( bShouldAutoCompact ) {
        memset(&tCompactResult, 0, sizeof(tCompactResult));
        (void)xllm_session_compact(pSession, NULL, &tCompactResult);
    }
    return iStatus;
}

XLLM_API xfuture *xllm_session_chat_async_thread(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions
)
{
    if ( !pSession || !pTurn || !pSession->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm session arguments are invalid");
    }

    {
        xllm__session_async_chat_task *pTask = xllm__session_async_chat_task_create(pSession, pTurn, pOptions);
        if ( !pTask ) {
            return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build session async task");
        }
        return xTaskRunThread(xllm__session_async_chat_task_thread_fn, pTask, 0);
    }
}

XLLM_API xfuture *xllm_session_chat_async_engine(
    xllm_session *pSession,
    xnetengine *pEngine,
    uint32 uAffinityKey,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions
)
{
    xllm__session_async_chat_task *pTask;

    if ( !pSession || !pTurn || !pSession->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm session arguments are invalid");
    }
    if ( !pEngine ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm engine is null");
    }

    pTask = xllm__session_async_chat_task_create(pSession, pTurn, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build session async task");
    }

    return xTaskRunEngine(pEngine, uAffinityKey, xllm__session_async_chat_task_engine_fn, pTask);
}

XLLM_API xfuture *xllm_session_chat_async_co(
    xllm_session *pSession,
    xcosched *pSched,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions,
    size_t iStackSize
)
{
    xllm__session_async_chat_task *pTask;

    if ( !pSession || !pTurn || !pSession->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm session arguments are invalid");
    }
    if ( !pSched ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm coroutine scheduler is null");
    }

    pTask = xllm__session_async_chat_task_create(pSession, pTurn, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build session async task");
    }

#if !defined(XRT_NO_COROUTINE)
    return xTaskRunCo(pSched, xllm__session_async_chat_task_co_fn, pTask, iStackSize);
#else
    xllm__session_async_chat_task_destroy(pTask);
    return xllm__make_error_future(XRT_NET_ERROR, "xrt coroutine support is disabled");
#endif
}

XLLM_API int xllm_session_export_state(
    xllm_session *pSession,
    xllm_session_state **ppState
)
{
    xllm_session_state *pState;

    if ( !pSession || !ppState ) {
        return XRT_NET_ERROR;
    }

    *ppState = NULL;
    pState = (xllm_session_state *)xrtCalloc(1, sizeof(*pState));
    if ( !pState ) {
        return XRT_NET_ERROR;
    }

    xllm__session_lock(pSession);
    pState->sProfileId = xllm__dup_cstr(pSession->sProfileId);
    pState->sSystemPrompt = xllm__dup_cstr(pSession->sSystemPrompt);
    pState->sSessionSummary = xllm__dup_cstr(pSession->sSessionSummary);
    pState->uCommittedTurns = pSession->uCommittedTurns;
    pState->uSummaryTurns = pSession->uSummaryTurns;
    pState->tVendorExtra = pSession->tOptions.tVendorExtra;
    xllm__xvalue_addref(pState->tVendorExtra);
    if ( xllm__message_array_clone(&pState->pHistory, &pState->iHistoryCount, pSession->pHistory, pSession->iHistoryCount) != XRT_NET_OK ) {
        xllm__session_unlock(pSession);
        xllm_session_state_free(pState);
        return XRT_NET_ERROR;
    }
    xllm__session_unlock(pSession);

    *ppState = pState;
    return XRT_NET_OK;
}

XLLM_API int xllm_session_import_state(
    xllm_runtime *pRuntime,
    const xllm_session_state *pState,
    xllm_session **ppSession
)
{
    xllm_session_options tOptions;
    int32 iStatus;

    if ( !pRuntime || !pState || !ppSession ) {
        return XRT_NET_ERROR;
    }

    xllm_session_options_init(&tOptions);
    tOptions.sProfileId = pState->sProfileId;
    tOptions.sSystemPrompt = pState->sSystemPrompt;
    tOptions.tVendorExtra = pState->tVendorExtra;
    iStatus = xllm_session_create(pRuntime, &tOptions, ppSession);
    if ( iStatus == XRT_NET_OK && *ppSession ) {
        xllm__session_lock(*ppSession);
        (*ppSession)->sSessionSummary = xllm__dup_cstr(pState->sSessionSummary);
        if ( pState->sSessionSummary && !(*ppSession)->sSessionSummary ) {
            xllm__session_unlock(*ppSession);
            xllm_session_destroy(*ppSession);
            *ppSession = NULL;
            return XRT_NET_ERROR;
        }
        if ( xllm__message_array_clone(&(*ppSession)->pHistory, &(*ppSession)->iHistoryCount, pState->pHistory, pState->iHistoryCount) != XRT_NET_OK ) {
            xllm__session_unlock(*ppSession);
            xllm_session_destroy(*ppSession);
            *ppSession = NULL;
            return XRT_NET_ERROR;
        }
        (*ppSession)->iHistoryCapacity = (*ppSession)->iHistoryCount;
        (*ppSession)->uCommittedTurns = pState->uCommittedTurns;
        (*ppSession)->uSummaryTurns = pState->uSummaryTurns;
        xllm__session_unlock(*ppSession);
    }
    return iStatus;
}

XLLM_API void xllm_session_state_free(xllm_session_state *pState)
{
    if ( !pState ) {
        return;
    }

    xllm__free_cstr(&pState->sProfileId);
    xllm__free_cstr(&pState->sSystemPrompt);
    xllm__free_cstr(&pState->sSessionSummary);
    xllm__message_array_free(pState->pHistory, pState->iHistoryCount);
    xllm__xvalue_release(&pState->tVendorExtra);
    xrtFree(pState);
}
