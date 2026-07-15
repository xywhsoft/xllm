#include "xllm_internal.h"

static xvalue xllm__json_get(xvalue tObject, const char* sKey)
{
    xvalue tValue = (tObject && xvoIsTable(tObject)) ? xvoTableGetValue(tObject, sKey, 0u) : NULL;
    return (tValue && !xvoIsNull(tValue)) ? tValue : NULL;
}

static const char* xllm__json_text(xvalue tObject, const char* sKey)
{
    xvalue tValue = xllm__json_get(tObject, sKey);
    return (tValue && xvoIsText(tValue)) ? (const char*)xvoGetText(tValue) : NULL;
}

static uint64_t xllm__json_u64(xvalue tObject, const char* sKey)
{
    xvalue tValue = xllm__json_get(tObject, sKey);
    if ( !tValue || !xvoIsNumber(tValue) ) { return 0u; }
    return (uint64_t)xvoGetInt(tValue);
}

static bool xllm__response_replace(char** ppDst, const char* sText)
{
    if ( !sText ) { return true; }
    return xllm__replace(ppDst, sText);
}

xllm_response* xllm__ensure_response(xllm_call* pCall)
{
    if ( !pCall ) { return NULL; }
    if ( !pCall->pResponse ) {
        pCall->pResponse = (xllm_response*)calloc(1u, sizeof(*pCall->pResponse));
        if ( !pCall->pResponse ) {
            xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to allocate model response");
            return NULL;
        }
        pCall->pResponse->uHttpStatus = pCall->uHttpStatus;
        if ( pCall->sRequestId[0] ) {
            pCall->pResponse->sRequestId = xllm__strdup(pCall->sRequestId);
            if ( !pCall->pResponse->sRequestId ) {
                xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to allocate request id");
                return NULL;
            }
        }
    }
    return pCall->pResponse;
}

bool xllm__emit(xllm_call* pCall, const xllm_event* pEvent)
{
    if ( !pCall || !pEvent || !pCall->tCallbacks.OnEvent ) { return true; }
    if ( pCall->tCallbacks.OnEvent(pCall->tCallbacks.pUserData, pEvent) ) { return true; }
    pCall->bCallbackCancelled = true;
    xllm__error_set(&pCall->tError, XLLM_ERROR_CANCELLED, "stream callback cancelled the model call");
    return false;
}

static bool xllm__emit_text(xllm_call* pCall, xllm_event_kind eKind, const char* sText)
{
    xllm_event tEvent;
    if ( !sText || !sText[0] ) { return true; }
    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eKind = eKind;
    tEvent.as.tText.sData = sText;
    tEvent.as.tText.iLen = strlen(sText);
    return xllm__emit(pCall, &tEvent);
}

static bool xllm__append_tool_delta(
    xllm_call* pCall,
    size_t iIndex,
    const char* sId,
    const char* sName,
    const char* sArguments
)
{
    xllm_response* pResponse = xllm__ensure_response(pCall);
    xllm_tool_call* pCallOut;
    xllm_event tEvent;
    if ( !pResponse || !xllm__response_ensure_tool(pResponse, iIndex) ) goto oom;
    pCallOut = &pResponse->pToolCalls[iIndex];
    if ( sId && sId[0] && !xllm__response_append_text(&pCallOut->sId, sId, strlen(sId)) ) goto oom;
    if ( sName && sName[0] && !xllm__response_append_text(&pCallOut->sName, sName, strlen(sName)) ) goto oom;
    if ( sArguments && sArguments[0] && !xllm__response_append_text(&pCallOut->sArgumentsJson, sArguments, strlen(sArguments)) ) goto oom;
    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eKind = XLLM_EVENT_TOOL_CALL_DELTA;
    tEvent.as.tToolCall.iIndex = iIndex;
    tEvent.as.tToolCall.sIdDelta = sId;
    tEvent.as.tToolCall.sNameDelta = sName;
    tEvent.as.tToolCall.sArgumentsDelta = sArguments;
    return xllm__emit(pCall, &tEvent);
oom:
    xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to append tool-call delta");
    return false;
}

static bool xllm__apply_usage(xllm_call* pCall, xvalue tUsage)
{
    xllm_response* pResponse;
    xvalue tPromptDetails;
    xvalue tCompletionDetails;
    xllm_event tEvent;
    if ( !tUsage || !xvoIsTable(tUsage) ) { return true; }
    pResponse = xllm__ensure_response(pCall);
    if ( !pResponse ) { return false; }
    pResponse->tUsage.uInputTokens = xllm__json_u64(tUsage, "prompt_tokens");
    pResponse->tUsage.uOutputTokens = xllm__json_u64(tUsage, "completion_tokens");
    pResponse->tUsage.uTotalTokens = xllm__json_u64(tUsage, "total_tokens");
    tPromptDetails = xllm__json_get(tUsage, "prompt_tokens_details");
    tCompletionDetails = xllm__json_get(tUsage, "completion_tokens_details");
    pResponse->tUsage.uCachedInputTokens = xllm__json_u64(tPromptDetails, "cached_tokens");
    pResponse->tUsage.uReasoningTokens = xllm__json_u64(tCompletionDetails, "reasoning_tokens");
    if ( pResponse->tUsage.uReasoningTokens == 0u ) {
        pResponse->tUsage.uReasoningTokens = xllm__json_u64(tUsage, "reasoning_tokens");
    }
    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eKind = XLLM_EVENT_USAGE;
    tEvent.as.tUsage = pResponse->tUsage;
    return xllm__emit(pCall, &tEvent);
}

static void xllm__fill_provider_error(xllm_call* pCall, xvalue tRoot)
{
    xvalue tError = xllm__json_get(tRoot, "error");
    xvalue tCode = xllm__json_get(tError, "code");
    const char* sMessage = xllm__json_text(tError, "message");
    const char* sCode = xllm__json_text(tError, "code");
    if ( !sMessage ) { sMessage = xllm__json_text(tRoot, "message"); }
    if ( !sCode ) {
        if ( !tCode ) { tCode = xllm__json_get(tRoot, "code"); }
        sCode = xllm__json_text(tRoot, "code");
    }
    if ( sMessage ) { xllm__copy_text(pCall->tError.sProviderMessage, sizeof(pCall->tError.sProviderMessage), sMessage); }
    if ( sCode ) {
        xllm__copy_text(pCall->tError.sProviderCode, sizeof(pCall->tError.sProviderCode), sCode);
    } else if ( tCode && xvoIsNumber(tCode) ) {
        (void)snprintf(pCall->tError.sProviderCode, sizeof(pCall->tError.sProviderCode),
            "%lld", (long long)xvoGetInt(tCode));
    }
    if ( !pCall->tError.sMessage[0] ) {
        xllm__error_set(&pCall->tError, XLLM_ERROR_UPSTREAM, sMessage ? sMessage : (sCode ? sCode : "provider returned an error"));
    }
}

void xllm__parse_error_body(xllm_call* pCall, const char* sData, size_t iLen)
{
    xvalue tRoot;
    if ( !pCall || !sData || iLen == 0u ) { return; }
    if ( !xrtJsonValid((str)sData, iLen) ) {
        size_t iCopy = iLen;
        if ( iCopy >= sizeof(pCall->tError.sProviderMessage) ) {
            iCopy = sizeof(pCall->tError.sProviderMessage) - 1u;
        }
        memcpy(pCall->tError.sProviderMessage, sData, iCopy);
        pCall->tError.sProviderMessage[iCopy] = '\0';
        return;
    }
    tRoot = xrtParseJSON((str)sData, iLen);
    if ( !tRoot ) {
        size_t iCopy = iLen;
        if ( iCopy >= sizeof(pCall->tError.sProviderMessage) ) {
            iCopy = sizeof(pCall->tError.sProviderMessage) - 1u;
        }
        memcpy(pCall->tError.sProviderMessage, sData, iCopy);
        pCall->tError.sProviderMessage[iCopy] = '\0';
        return;
    }
    xllm__fill_provider_error(pCall, tRoot);
    xvoUnref(tRoot);
}

static bool xllm__apply_choice_delta(xllm_call* pCall, xvalue tChoice)
{
    xvalue tDelta = xllm__json_get(tChoice, "delta");
    xvalue tToolCalls;
    const char* sContent;
    const char* sReasoning;
    const char* sFinish;
    xllm_response* pResponse = xllm__ensure_response(pCall);
    uint32_t i;
    if ( !pResponse ) { return false; }
    if ( !tDelta || !xvoIsTable(tDelta) ) { tDelta = xllm__json_get(tChoice, "message"); }
    sContent = xllm__json_text(tDelta, "content");
    sReasoning = xllm__json_text(tDelta, "reasoning_content");
    if ( !sReasoning ) { sReasoning = xllm__json_text(tDelta, "reasoning"); }
    if ( !sReasoning ) { sReasoning = xllm__json_text(tDelta, "thinking"); }
    if ( sContent && sContent[0] ) {
        if ( !xllm__response_append_text(&pResponse->sContent, sContent, strlen(sContent)) ) goto oom;
        if ( !xllm__emit_text(pCall, XLLM_EVENT_TEXT_DELTA, sContent) ) return false;
    }
    if ( sReasoning && sReasoning[0] ) {
        if ( !xllm__response_append_text(&pResponse->sReasoningContent, sReasoning, strlen(sReasoning)) ) goto oom;
        if ( !xllm__emit_text(pCall, XLLM_EVENT_REASONING_DELTA, sReasoning) ) return false;
    }
    tToolCalls = xllm__json_get(tDelta, "tool_calls");
    if ( tToolCalls && xvoIsArray(tToolCalls) ) {
        uint32_t uCount = xvoArrayItemCount(tToolCalls);
        for ( i = 0u; i < uCount; ++i ) {
            xvalue tCall = xvoArrayGetValue(tToolCalls, i);
            xvalue tFunction = xllm__json_get(tCall, "function");
            xvalue tIndex = xllm__json_get(tCall, "index");
            size_t iIndex = (tIndex && xvoIsNumber(tIndex)) ? (size_t)xvoGetInt(tIndex) : (size_t)i;
            if ( !xllm__append_tool_delta(
                    pCall,
                    iIndex,
                    xllm__json_text(tCall, "id"),
                    xllm__json_text(tFunction, "name"),
                    xllm__json_text(tFunction, "arguments")
                 ) ) return false;
        }
    }
    sFinish = xllm__json_text(tChoice, "finish_reason");
    if ( sFinish && !xllm__response_replace(&pResponse->sFinishReason, sFinish) ) goto oom;
    return true;
oom:
    xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to append model stream delta");
    return false;
}

bool xllm__parse_stream_event(xllm_call* pCall, const char* sData, size_t iLen)
{
    xvalue tRoot;
    xvalue tChoices;
    xllm_response* pResponse;
    const char* sId;
    const char* sModel;
    uint32_t i;
    if ( !pCall || !sData ) { return false; }
    while ( iLen && isspace((unsigned char)*sData) ) { ++sData; --iLen; }
    while ( iLen && isspace((unsigned char)sData[iLen - 1u]) ) { --iLen; }
    if ( iLen == 0u ) { return true; }
    if ( iLen == 6u && memcmp(sData, "[DONE]", 6u) == 0 ) { pCall->bDone = true; return true; }
    if ( !xrtJsonValid((str)sData, iLen) ) {
        xllm__error_set(&pCall->tError, XLLM_ERROR_PARSE, "invalid JSON in provider event stream");
        return false;
    }
    tRoot = xrtParseJSON((str)sData, iLen);
    if ( !tRoot ) {
        xllm__error_set(&pCall->tError, XLLM_ERROR_PARSE, "invalid JSON in provider event stream");
        return false;
    }
    if ( xllm__json_get(tRoot, "error") ) {
        xllm__fill_provider_error(pCall, tRoot);
        xvoUnref(tRoot);
        return false;
    }
    pResponse = xllm__ensure_response(pCall);
    if ( !pResponse ) { xvoUnref(tRoot); return false; }
    sId = xllm__json_text(tRoot, "id");
    sModel = xllm__json_text(tRoot, "model");
    if ( sId && !xllm__response_replace(&pResponse->sId, sId) ) goto oom;
    if ( sModel && !xllm__response_replace(&pResponse->sModel, sModel) ) goto oom;
    tChoices = xllm__json_get(tRoot, "choices");
    if ( tChoices && xvoIsArray(tChoices) ) {
        uint32_t uCount = xvoArrayItemCount(tChoices);
        for ( i = 0u; i < uCount; ++i ) {
            xvalue tChoice = xvoArrayGetValue(tChoices, i);
            xvalue tIndex = xllm__json_get(tChoice, "index");
            if ( tIndex && xvoIsNumber(tIndex) && xvoGetInt(tIndex) != 0 ) { continue; }
            if ( !xllm__apply_choice_delta(pCall, tChoice) ) { xvoUnref(tRoot); return false; }
            break;
        }
    }
    if ( !xllm__apply_usage(pCall, xllm__json_get(tRoot, "usage")) ) { xvoUnref(tRoot); return false; }
    pCall->bSawEvent = true;
    xvoUnref(tRoot);
    return true;
oom:
    xvoUnref(tRoot);
    xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to copy provider metadata");
    return false;
}

static bool xllm__sse_process_block(xllm_call* pCall)
{
    bool bOk = true;
    if ( pCall->tEventData.iLen ) {
        bOk = xllm__parse_stream_event(pCall, pCall->tEventData.pData, pCall->tEventData.iLen);
    }
    pCall->tEventData.iLen = 0u;
    if ( pCall->tEventData.pData ) { pCall->tEventData.pData[0] = '\0'; }
    return bOk;
}

static bool xllm__sse_process_line(xllm_call* pCall, const char* sLine, size_t iLen)
{
    const char* sValue;
    size_t iValueLen;
    if ( iLen && sLine[iLen - 1u] == '\r' ) { --iLen; }
    if ( iLen == 0u ) { return xllm__sse_process_block(pCall); }
    if ( sLine[0] == ':' ) { return true; }
    if ( iLen < 5u || memcmp(sLine, "data:", 5u) != 0 ) { return true; }
    sValue = sLine + 5u;
    iValueLen = iLen - 5u;
    if ( iValueLen && *sValue == ' ' ) { ++sValue; --iValueLen; }
    if ( pCall->tEventData.iLen && !xllm__buf_append_char(&pCall->tEventData, '\n') ) return false;
    return xllm__buf_append(&pCall->tEventData, sValue, iValueLen);
}

bool xllm__sse_feed(xllm_call* pCall, const void* pData, size_t iLen)
{
    const unsigned char* p = (const unsigned char*)pData;
    size_t iStart = 0u;
    size_t i;
    if ( !pCall || (!pData && iLen) ) { return false; }
    for ( i = 0u; i < iLen; ++i ) {
        if ( p[i] != '\n' ) { continue; }
        if ( i > iStart && !xllm__buf_append(&pCall->tLine, p + iStart, i - iStart) ) goto oom;
        if ( !xllm__sse_process_line(pCall, pCall->tLine.pData ? pCall->tLine.pData : "", pCall->tLine.iLen) ) return false;
        pCall->tLine.iLen = 0u;
        if ( pCall->tLine.pData ) { pCall->tLine.pData[0] = '\0'; }
        iStart = i + 1u;
    }
    if ( iStart < iLen && !xllm__buf_append(&pCall->tLine, p + iStart, iLen - iStart) ) goto oom;
    return true;
oom:
    xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to buffer provider event stream");
    return false;
}

bool xllm__sse_finish(xllm_call* pCall)
{
    if ( !pCall ) { return false; }
    if ( pCall->tLine.iLen ) {
        if ( !xllm__sse_process_line(pCall, pCall->tLine.pData, pCall->tLine.iLen) ) return false;
        pCall->tLine.iLen = 0u;
    }
    if ( pCall->tEventData.iLen && !xllm__sse_process_block(pCall) ) return false;
    return true;
}

bool xllm__parse_json_response(xllm_call* pCall, const char* sData, size_t iLen)
{
    xvalue tRoot;
    xvalue tChoices;
    xvalue tChoice;
    xvalue tMessage;
    xvalue tTools;
    xllm_response* pResponse;
    const char* sText;
    const char* sReasoning;
    uint32_t i;
    if ( !pCall || !sData || !iLen ) { return false; }
    if ( !xrtJsonValid((str)sData, iLen) ) {
        xllm__error_set(&pCall->tError, XLLM_ERROR_PARSE, "invalid JSON provider response");
        return false;
    }
    tRoot = xrtParseJSON((str)sData, iLen);
    if ( !tRoot ) {
        xllm__error_set(&pCall->tError, XLLM_ERROR_PARSE, "invalid JSON provider response");
        return false;
    }
    if ( xllm__json_get(tRoot, "error") ) {
        xllm__fill_provider_error(pCall, tRoot);
        xvoUnref(tRoot);
        return false;
    }
    pResponse = xllm__ensure_response(pCall);
    if ( !pResponse ) { xvoUnref(tRoot); return false; }
    if ( !xllm__response_replace(&pResponse->sId, xllm__json_text(tRoot, "id")) ||
         !xllm__response_replace(&pResponse->sModel, xllm__json_text(tRoot, "model")) ) goto oom;
    tChoices = xllm__json_get(tRoot, "choices");
    tChoice = (tChoices && xvoIsArray(tChoices) && xvoArrayItemCount(tChoices)) ? xvoArrayGetValue(tChoices, 0u) : NULL;
    tMessage = xllm__json_get(tChoice, "message");
    if ( !tMessage ) {
        xvoUnref(tRoot);
        xllm__error_set(&pCall->tError, XLLM_ERROR_PARSE, "provider response has no assistant message");
        return false;
    }
    sText = xllm__json_text(tMessage, "content");
    sReasoning = xllm__json_text(tMessage, "reasoning_content");
    if ( sText && !xllm__response_append_text(&pResponse->sContent, sText, strlen(sText)) ) goto oom;
    if ( sReasoning && !xllm__response_append_text(&pResponse->sReasoningContent, sReasoning, strlen(sReasoning)) ) goto oom;
    if ( !xllm__response_replace(&pResponse->sFinishReason, xllm__json_text(tChoice, "finish_reason")) ) goto oom;
    tTools = xllm__json_get(tMessage, "tool_calls");
    if ( tTools && xvoIsArray(tTools) ) {
        uint32_t uCount = xvoArrayItemCount(tTools);
        for ( i = 0u; i < uCount; ++i ) {
            xvalue tCall = xvoArrayGetValue(tTools, i);
            xvalue tFunction = xllm__json_get(tCall, "function");
            if ( !xllm__append_tool_delta(
                    pCall,
                    i,
                    xllm__json_text(tCall, "id"),
                    xllm__json_text(tFunction, "name"),
                    xllm__json_text(tFunction, "arguments")
                 ) ) { xvoUnref(tRoot); return false; }
        }
    }
    if ( !xllm__apply_usage(pCall, xllm__json_get(tRoot, "usage")) ) { xvoUnref(tRoot); return false; }
    xvoUnref(tRoot);
    return true;
oom:
    xvoUnref(tRoot);
    xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to copy provider response");
    return false;
}
