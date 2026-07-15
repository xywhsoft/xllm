#include "xllm_internal.h"

#define XLLM_MAX_FALLBACK_BODY (64u * 1024u * 1024u)
#define XLLM_MAX_ATTEMPTS 8u

static char* xllm__normalize_url(const char* sBaseUrl)
{
    static const char sSuffix[] = "/chat/completions";
    size_t iLen;
    size_t iSuffixLen = sizeof(sSuffix) - 1u;
    char* sUrl;
    if ( !sBaseUrl || !sBaseUrl[0] ) { return NULL; }
    if ( strstr(sBaseUrl, "/chat/completions") ) { return xllm__strdup(sBaseUrl); }
    iLen = strlen(sBaseUrl);
    while ( iLen && sBaseUrl[iLen - 1u] == '/' ) { --iLen; }
    sUrl = (char*)malloc(iLen + iSuffixLen + 1u);
    if ( !sUrl ) { return NULL; }
    memcpy(sUrl, sBaseUrl, iLen);
    memcpy(sUrl + iLen, sSuffix, iSuffixLen + 1u);
    return sUrl;
}

static uint32_t xllm__parse_retry_after_ms(const char* sValue, uint32_t uMultiplier)
{
    unsigned long long uValue;
    char* sEnd = NULL;
    if ( !sValue || !sValue[0] ) { return 0u; }
    uValue = strtoull(sValue, &sEnd, 10);
    if ( sEnd == sValue ) { return 0u; }
    while ( *sEnd && isspace((unsigned char)*sEnd) ) { ++sEnd; }
    if ( *sEnd || uValue > (unsigned long long)UINT32_MAX / uMultiplier ) { return 0u; }
    return (uint32_t)(uValue * uMultiplier);
}

static void xllm__capture_diagnostics(xllm_call* pCall, xllm_diagnostics* pOut)
{
    const xhttpdiagnostics* pHttp;
    if ( !pOut ) { return; }
    memset(pOut, 0, sizeof(*pOut));
    if ( !pCall ) { return; }
    pHttp = &pCall->tHttpDiagnostics;
    pOut->uAttemptCount = pCall->uAttempt ? pCall->uAttempt : 1u;
    pOut->uMaxAttempts = pCall->pClient ? pCall->pClient->uMaxAttempts : 1u;
    pOut->uRetryAfterMs = pCall->uRetryAfterMs;
    pOut->bResponseStarted = pCall->uHttpStatus != 0u;
    pOut->bModelDataDelivered = pCall->bSawEvent || pCall->pResponse != NULL || pCall->bResponseTaken;
    pOut->bReusedConnection = pHttp->bReusedConnection;
    pOut->bContextAttached = pHttp->bContextAttached;
    pOut->iTransportStatus = (int32_t)pHttp->eTransportStatus;
    pOut->iSystemError = (int32_t)pHttp->iSystemError;
    pOut->uStartedMs = pHttp->iStartedMs;
    pOut->uConnectedMs = pHttp->iConnectedMs;
    pOut->uRequestSentMs = pHttp->iRequestSentMs;
    pOut->uFirstByteMs = pHttp->iFirstByteMs;
    pOut->uHeadersMs = pHttp->iHeadersMs;
    pOut->uCompletedMs = pHttp->iCompletedMs;
    pOut->uConnectDurationMs = pHttp->iConnectDurationMs;
    pOut->uTimeToFirstByteMs = pHttp->iTimeToFirstByteMs;
    pOut->uTransferDurationMs = pHttp->iTransferDurationMs;
    pOut->uTotalDurationMs = pHttp->iTotalDurationMs;
    pOut->uRequestBytes = pHttp->iRequestBytes;
    pOut->uResponseBodyBytes = pHttp->iResponseBodyBytes;
    pOut->uContextDeadlineMs = pHttp->iContextDeadlineMs;
    pOut->uEffectiveTimeoutMs = pHttp->iEffectiveTimeoutMs;
    xllm__copy_text(pOut->sTransportError, sizeof(pOut->sTransportError), xrtHttpErrorCodeName(pHttp->eError));
    xllm__copy_text(pOut->sTransportPhase, sizeof(pOut->sTransportPhase), xrtHttpPhaseName(pHttp->ePhase));
    xllm__copy_text(pOut->sContextStatus, sizeof(pOut->sContextStatus), xrtContextStatusName(pHttp->eContextStatus));
}

static xllm_result xllm__context_result(xctx* pContext, xllm_error* pError)
{
    xctx_status eStatus = xrtContextStatus(pContext);
    if ( pError && pContext ) {
        pError->tDiagnostics.bContextAttached = true;
        pError->tDiagnostics.uContextDeadlineMs = xrtContextDeadlineMs(pContext);
        xllm__copy_text(pError->tDiagnostics.sContextStatus,
            sizeof(pError->tDiagnostics.sContextStatus), xrtContextStatusName(eStatus));
        xllm__copy_text(pError->tDiagnostics.sTransportPhase,
            sizeof(pError->tDiagnostics.sTransportPhase), "prepare");
    }
    if ( eStatus == XCTX_CANCELLED ) {
        xllm__error_set(pError, XLLM_ERROR_CANCELLED, "model operation context was cancelled");
        if ( pError ) {
            xllm__copy_text(pError->tDiagnostics.sTransportError,
                sizeof(pError->tDiagnostics.sTransportError), "cancelled");
        }
        return XLLM_RESULT_CANCELLED;
    }
    if ( eStatus == XCTX_DEADLINE_EXCEEDED ) {
        xllm__error_set(pError, XLLM_ERROR_TIMEOUT, "model operation deadline was exceeded");
        if ( pError ) {
            xllm__copy_text(pError->tDiagnostics.sTransportError,
                sizeof(pError->tDiagnostics.sTransportError), "deadline_exceeded");
        }
        return XLLM_RESULT_TIMEOUT;
    }
    return XLLM_RESULT_OK;
}

static bool xllm__context_sleep(xctx* pContext, uint32_t uDelayMs)
{
    uint64_t uEnd = xrtMonotonicMs() + (uint64_t)uDelayMs;
    for ( ;; ) {
        uint64_t uNow;
        uint64_t uRemaining;
        uint32_t uSlice;
        if ( pContext && xrtContextDone(pContext) ) { return false; }
        uNow = xrtMonotonicMs();
        if ( uNow >= uEnd ) { return true; }
        uRemaining = uEnd - uNow;
        uSlice = uRemaining > 20u ? 20u : (uint32_t)uRemaining;
        if ( !uSlice ) { uSlice = 1u; }
        xrtSleep(uSlice);
    }
}

static uint32_t xllm__retry_delay_ms(const xllm_client* pClient, uint32_t uAttempt, uint32_t uRetryAfterMs)
{
    uint64_t uDelay;
    uint32_t i;
    if ( !pClient ) { return 0u; }
    uDelay = pClient->uRetryBaseDelayMs;
    for ( i = 1u; i < uAttempt && uDelay < pClient->uRetryMaxDelayMs; ++i ) {
        uDelay *= 2u;
    }
    if ( uDelay < uRetryAfterMs ) { uDelay = uRetryAfterMs; }
    if ( pClient->uRetryMaxDelayMs > 0u && uDelay > pClient->uRetryMaxDelayMs ) {
        uDelay = pClient->uRetryMaxDelayMs;
    }
    return uDelay > UINT32_MAX ? UINT32_MAX : (uint32_t)uDelay;
}

void xllmClientConfigInit(xllm_client_config* pConfig)
{
    if ( !pConfig ) { return; }
    memset(pConfig, 0, sizeof(*pConfig));
    pConfig->sReasoningEffort = "max";
    pConfig->sUserAgent = "xllm/2.0";
    pConfig->uMaxOutputTokens = 65536u;
    pConfig->uTimeoutMs = 30u * 60u * 1000u;
    pConfig->uIdleTimeoutMs = 5u * 60u * 1000u;
    pConfig->uMaxAttempts = 3u;
    pConfig->uRetryBaseDelayMs = 250u;
    pConfig->uRetryMaxDelayMs = 30000u;
    pConfig->bVerifyPeer = true;
    pConfig->eProvider = XLLM_PROVIDER_OPENAI_COMPAT;
}

xllm_client* xllmClientCreate(const xllm_client_config* pConfig, xllm_error* pError)
{
    xllm_client* pClient = NULL;
    const xllm_model_profile* pProfile;
    const char* sModel;
    if ( pError ) { xllmErrorInit(pError); }
    pProfile = pConfig ? pConfig->pModelProfile : NULL;
    sModel = pConfig && pConfig->sModel && pConfig->sModel[0]
        ? pConfig->sModel : (pProfile ? pProfile->sModel : NULL);
    if ( !pConfig || !pConfig->sBaseUrl || !pConfig->sBaseUrl[0] || !sModel || !sModel[0] ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "base URL and model are required");
        return NULL;
    }
    if ( pProfile ) {
        if ( !xllmModelProfileValidate(pProfile, pError) ) return NULL;
        if ( pConfig->sModel && pConfig->sModel[0] &&
             strcmp(pConfig->sModel, pProfile->sModel) != 0 ) {
            xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "client model does not match the model profile");
            return NULL;
        }
        if ( pConfig->uMaxOutputTokens > pProfile->uMaxOutputTokens ) {
            xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "client output limit exceeds the model profile");
            return NULL;
        }
    }
    if ( !xrtInit() ) {
        xllm__error_set(pError, XLLM_ERROR_NETWORK, "failed to initialize xrt runtime");
        return NULL;
    }
    pClient = (xllm_client*)calloc(1u, sizeof(*pClient));
    if ( !pClient ) goto oom;
    pClient->sBaseUrl = xllm__normalize_url(pConfig->sBaseUrl);
    pClient->sApiKey = xllm__strdup(pConfig->sApiKey ? pConfig->sApiKey : "");
    pClient->sModel = xllm__strdup(sModel);
    pClient->sReasoningEffort = xllm__strdup(pConfig->sReasoningEffort ? pConfig->sReasoningEffort : "");
    pClient->sUserAgent = xllm__strdup(pConfig->sUserAgent ? pConfig->sUserAgent : "xllm/2.0");
    pClient->uMaxOutputTokens = pConfig->uMaxOutputTokens
        ? pConfig->uMaxOutputTokens : (pProfile ? pProfile->uMaxOutputTokens : 65536u);
    pClient->uTimeoutMs = pConfig->uTimeoutMs;
    pClient->uIdleTimeoutMs = pConfig->uIdleTimeoutMs;
    pClient->uMaxAttempts = pConfig->uMaxAttempts ? pConfig->uMaxAttempts : 1u;
    if ( pClient->uMaxAttempts > XLLM_MAX_ATTEMPTS ) { pClient->uMaxAttempts = XLLM_MAX_ATTEMPTS; }
    pClient->uRetryBaseDelayMs = pConfig->uRetryBaseDelayMs;
    pClient->uRetryMaxDelayMs = pConfig->uRetryMaxDelayMs;
    pClient->bVerifyPeer = pConfig->bVerifyPeer;
    pClient->eProvider = pProfile ? pProfile->eProvider : pConfig->eProvider;
    if ( pProfile ) {
        pClient->sProfileId = xllm__strdup(pProfile->sId);
        pClient->tModelProfile = *pProfile;
        pClient->tModelProfile.sId = pClient->sProfileId;
        pClient->tModelProfile.sModel = pClient->sModel;
        pClient->bHasModelProfile = true;
    }
    if ( !pClient->sBaseUrl || !pClient->sApiKey || !pClient->sModel ||
         !pClient->sReasoningEffort || !pClient->sUserAgent || (pProfile && !pClient->sProfileId) ) goto oom;
    pClient->pHttpClient = xrtHttpClientCreate(NULL);
    if ( !pClient->pHttpClient ) {
        xllm__error_set(pError, XLLM_ERROR_NETWORK, "failed to create HTTP client");
        xllmClientDestroy(pClient);
        return NULL;
    }
    return pClient;
oom:
    xllm__error_set(pError, XLLM_ERROR_OUT_OF_MEMORY, "failed to allocate model client");
    xllmClientDestroy(pClient);
    return NULL;
}

void xllmClientDestroy(xllm_client* pClient)
{
    size_t i;
    if ( !pClient ) { return; }
    if ( pClient->pHttpClient ) { xrtHttpClientDestroy(pClient->pHttpClient); }
    free(pClient->sBaseUrl);
    if ( pClient->sApiKey ) {
        volatile char* pSecret = (volatile char*)pClient->sApiKey;
        i = strlen(pClient->sApiKey);
        while ( i-- ) { pSecret[i] = 0; }
    }
    free(pClient->sApiKey);
    free(pClient->sModel);
    free(pClient->sReasoningEffort);
    free(pClient->sUserAgent);
    free(pClient->sProfileId);
    free(pClient);
}

bool xllmClientGetModelProfile(const xllm_client* pClient, xllm_model_profile* pProfile)
{
    if ( !pClient || !pProfile || !pClient->bHasModelProfile ) return false;
    *pProfile = pClient->tModelProfile;
    return true;
}

static bool xllm__call_enter(xllm_call* pCall)
{
    if ( !pCall ) { return false; }
    (void)xllm__atomic_add(&pCall->iCallbackActive, 1);
    if ( xllm__atomic_load(&pCall->iClosing) != 0 ) {
        (void)xllm__atomic_add(&pCall->iCallbackActive, -1);
        return false;
    }
    return true;
}

static void xllm__call_leave(xllm_call* pCall)
{
    (void)xllm__atomic_add(&pCall->iCallbackActive, -1);
}

static bool xllm__on_headers(ptr pUserData, const xhttpresponse* pHttpResponse)
{
    xllm_call* pCall = (xllm_call*)pUserData;
    const char* sHeader;
    xllm_event tEvent;
    bool bOk = true;
    if ( !xllm__call_enter(pCall) ) { return false; }
    pCall->uHttpStatus = pHttpResponse ? pHttpResponse->iStatusCode : 0u;
    sHeader = pHttpResponse ? xrtHttpResponseHeader(pHttpResponse, "x-request-id") : NULL;
    if ( !sHeader && pHttpResponse ) { sHeader = xrtHttpResponseHeader(pHttpResponse, "request-id"); }
    xllm__copy_text(pCall->sRequestId, sizeof(pCall->sRequestId), sHeader);
    sHeader = pHttpResponse ? xrtHttpResponseHeader(pHttpResponse, "content-type") : NULL;
    xllm__copy_text(pCall->sContentType, sizeof(pCall->sContentType), sHeader);
    sHeader = pHttpResponse ? xrtHttpResponseHeader(pHttpResponse, "retry-after-ms") : NULL;
    pCall->uRetryAfterMs = xllm__parse_retry_after_ms(sHeader, 1u);
    if ( pCall->uRetryAfterMs == 0u ) {
        sHeader = pHttpResponse ? xrtHttpResponseHeader(pHttpResponse, "retry-after") : NULL;
        pCall->uRetryAfterMs = xllm__parse_retry_after_ms(sHeader, 1000u);
    }
    pCall->bSse = pCall->uHttpStatus >= 200u && pCall->uHttpStatus < 300u &&
        xllm__contains_ci(pCall->sContentType, "text/event-stream");
    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eKind = XLLM_EVENT_RESPONSE_START;
    tEvent.as.tResponse.uHttpStatus = pCall->uHttpStatus;
    tEvent.as.tResponse.sRequestId = pCall->sRequestId;
    bOk = xllm__emit(pCall, &tEvent);
    xllm__call_leave(pCall);
    return bOk;
}

static bool xllm__on_body(ptr pUserData, const void* pData, size_t iLen)
{
    xllm_call* pCall = (xllm_call*)pUserData;
    bool bOk = true;
    if ( !xllm__call_enter(pCall) ) { return false; }
    if ( pCall->bSse ) {
        bOk = xllm__sse_feed(pCall, pData, iLen);
    } else {
        if ( pCall->tRawBody.iLen > XLLM_MAX_FALLBACK_BODY || iLen > XLLM_MAX_FALLBACK_BODY - pCall->tRawBody.iLen ) {
            xllm__error_set(&pCall->tError, XLLM_ERROR_PROTOCOL, "provider response exceeds the fallback body limit");
            bOk = false;
        } else {
            bOk = xllm__buf_append(&pCall->tRawBody, pData, iLen);
            if ( !bOk ) {
                xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to buffer provider response");
            } else if ( pCall->uHttpStatus >= 200u && pCall->uHttpStatus < 300u &&
                        pCall->tRawBody.iLen >= 5u && memcmp(pCall->tRawBody.pData, "data:", 5u) == 0 ) {
                pCall->bSse = true;
                bOk = xllm__sse_feed(pCall, pCall->tRawBody.pData, pCall->tRawBody.iLen);
                xllm__buf_reset(&pCall->tRawBody);
            }
        }
    }
    xllm__call_leave(pCall);
    return bOk;
}

static void xllm__map_http_error(xllm_call* pCall)
{
    xllm_error_code eCode = XLLM_ERROR_UPSTREAM;
    const char* sMessage = "provider returned an HTTP error";
    if ( pCall->uHttpStatus == 401u || pCall->uHttpStatus == 403u ) {
        eCode = XLLM_ERROR_AUTH;
        sMessage = "provider authentication failed";
    } else if ( pCall->uHttpStatus == 404u ) {
        eCode = XLLM_ERROR_MODEL_NOT_FOUND;
        sMessage = "provider endpoint or model was not found";
    } else if ( pCall->uHttpStatus == 429u ) {
        eCode = XLLM_ERROR_RATE_LIMIT;
        sMessage = "provider rate limit exceeded";
    }
    xllm__error_set(&pCall->tError, eCode, sMessage);
    pCall->tError.iHttpStatus = (int32_t)pCall->uHttpStatus;
    xllm__copy_text(pCall->tError.sRequestId, sizeof(pCall->tError.sRequestId), pCall->sRequestId);
    xllm__parse_error_body(pCall, pCall->tRawBody.pData, pCall->tRawBody.iLen);
    pCall->tError.eCode = eCode;
    if ( !pCall->tError.sMessage[0] ) { xllm__copy_text(pCall->tError.sMessage, sizeof(pCall->tError.sMessage), sMessage); }
}

static bool xllm__finalize_response(xllm_call* pCall)
{
    xllm_response* pResponse = xllm__ensure_response(pCall);
    xllm_event tEvent;
    size_t i;
    char sGeneratedId[64];
    if ( !pResponse ) { return false; }
    pResponse->uHttpStatus = pCall->uHttpStatus;
    if ( !pResponse->sRequestId && pCall->sRequestId[0] ) {
        pResponse->sRequestId = xllm__strdup(pCall->sRequestId);
        if ( !pResponse->sRequestId ) goto oom;
    }
    if ( !pResponse->sModel && pCall->sSelectedModel ) {
        pResponse->sModel = xllm__strdup(pCall->sSelectedModel);
        if ( !pResponse->sModel ) goto oom;
    }
    if ( !pResponse->sContent ) {
        pResponse->sContent = xllm__strdup("");
        if ( !pResponse->sContent ) goto oom;
    }
    if ( !pResponse->sFinishReason ) {
        pResponse->sFinishReason = xllm__strdup(pResponse->iToolCallCount ? "tool_calls" : "stop");
        if ( !pResponse->sFinishReason ) goto oom;
    }
    for ( i = 0u; i < pResponse->iToolCallCount; ++i ) {
        xllm_tool_call* pTool = &pResponse->pToolCalls[i];
        if ( !pTool->sId || !pTool->sId[0] ) {
            (void)snprintf(sGeneratedId, sizeof(sGeneratedId), "call_%u", (unsigned)i);
            if ( !xllm__replace(&pTool->sId, sGeneratedId) ) goto oom;
        }
        if ( !pTool->sName || !pTool->sName[0] ) {
            xllm__error_set(&pCall->tError, XLLM_ERROR_PROTOCOL, "provider returned a tool call without a function name");
            return false;
        }
        if ( !pTool->sArgumentsJson || !pTool->sArgumentsJson[0] ) {
            if ( !xllm__replace(&pTool->sArgumentsJson, "{}") ) goto oom;
        }
        if ( !xrtJsonValid((str)pTool->sArgumentsJson, strlen(pTool->sArgumentsJson)) ) {
            xllm__error_set(&pCall->tError, XLLM_ERROR_PARSE, "provider returned invalid tool-call arguments JSON");
            return false;
        }
    }
    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eKind = XLLM_EVENT_RESPONSE_DONE;
    tEvent.as.tResponse.uHttpStatus = pCall->uHttpStatus;
    tEvent.as.tResponse.sRequestId = pCall->sRequestId;
    return xllm__emit(pCall, &tEvent);
oom:
    xllm__error_set(&pCall->tError, XLLM_ERROR_OUT_OF_MEMORY, "failed to finalize model response");
    return false;
}

xllm_call* xllmClientStart(
    xllm_client* pClient,
    const xllm_request* pRequest,
    const xllm_stream_callbacks* pCallbacks,
    xllm_error* pError
)
{
    xllm_call* pCall = NULL;
    xhttprequest tHttpRequest;
    xhttpstreamcallbacks tHttpCallbacks;
    char* sBody = NULL;
    char* sAuth = NULL;
    const char* sModel;
    bool bRequestInit = false;
    if ( pError ) { xllmErrorInit(pError); }
    if ( !pClient || !pRequest ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "client and request are required");
        return NULL;
    }
    if ( pClient->bHasModelProfile &&
         !xllmModelProfileValidateRequest(&pClient->tModelProfile, pRequest, pError) ) return NULL;
    sBody = xllm__build_request_json(pClient, pRequest, pError);
    if ( !sBody ) { return NULL; }
    pCall = (xllm_call*)calloc(1u, sizeof(*pCall));
    if ( !pCall ) goto oom;
    pCall->pClient = pClient;
    pCall->uAttempt = 1u;
    if ( pCallbacks ) { pCall->tCallbacks = *pCallbacks; }
    xllmErrorInit(&pCall->tError);
    sModel = (pRequest->sModel && pRequest->sModel[0]) ? pRequest->sModel : pClient->sModel;
    pCall->sSelectedModel = xllm__strdup(sModel);
    if ( !pCall->sSelectedModel ) goto oom;

    xrtHttpRequestInit(&tHttpRequest);
    bRequestInit = true;
    if ( !xrtHttpRequestSetMethod(&tHttpRequest, "POST") ||
         !xrtHttpRequestSetURL(&tHttpRequest, pClient->sBaseUrl) ||
         !xrtHttpRequestSetHeader(&tHttpRequest, "Accept", "text/event-stream") ||
         !xrtHttpRequestSetHeader(&tHttpRequest, "User-Agent", pClient->sUserAgent) ||
         !xrtHttpRequestSetBodyCopy(&tHttpRequest, sBody, strlen(sBody), "application/json") ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "failed to construct HTTP request");
        goto fail;
    }
    if ( pClient->sApiKey && pClient->sApiKey[0] ) {
        size_t iKeyLen = strlen(pClient->sApiKey);
        sAuth = (char*)malloc(iKeyLen + 8u);
        if ( !sAuth ) goto oom;
        memcpy(sAuth, "Bearer ", 7u);
        memcpy(sAuth + 7u, pClient->sApiKey, iKeyLen + 1u);
        if ( !xrtHttpRequestSetHeader(&tHttpRequest, "Authorization", sAuth) ) {
            xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "authorization header exceeds the HTTP field limit");
            goto fail;
        }
    }
    xrtHttpRequestSetTimeout(&tHttpRequest, pClient->uTimeoutMs);
    xrtHttpRequestSetIdleTimeout(&tHttpRequest, pClient->uIdleTimeoutMs);
    xrtHttpRequestSetContext(&tHttpRequest, pRequest->pContext);
    xrtHttpRequestSetVerifyPeer(&tHttpRequest, pClient->bVerifyPeer);
    xrtHttpRequestSetDiagnostics(&tHttpRequest, &pCall->tHttpDiagnostics);
    xrtHttpStreamCallbacksInit(&tHttpCallbacks);
    tHttpCallbacks.pUserData = pCall;
    tHttpCallbacks.OnHeaders = xllm__on_headers;
    tHttpCallbacks.OnBody = xllm__on_body;
    pCall->pFuture = xrtHttpClientExecuteStreamAsync(pClient->pHttpClient, &tHttpRequest, &tHttpCallbacks);
    if ( !pCall->pFuture ) {
        xllm__error_set(pError, XLLM_ERROR_NETWORK, "failed to start HTTP request");
        if ( pError ) {
            xllm__capture_diagnostics(pCall, &pError->tDiagnostics);
            pError->iTransportStatus = pError->tDiagnostics.iTransportStatus;
        }
        goto fail;
    }
    free(sAuth);
    free(sBody);
    xrtHttpRequestUnit(&tHttpRequest);
    return pCall;
oom:
    xllm__error_set(pError, XLLM_ERROR_OUT_OF_MEMORY, "failed to allocate model call");
fail:
    free(sAuth);
    free(sBody);
    if ( bRequestInit ) { xrtHttpRequestUnit(&tHttpRequest); }
    xllmCallDestroy(pCall);
    return NULL;
}

xllm_result xllmCallWait(xllm_call* pCall, xllm_response** ppResponse, xllm_error* pError)
{
    xnet_result iStatus;
    xhttpresponse* pHttpResponse = NULL;
    xllm_result eResult = XLLM_RESULT_ERROR;
    bool bParsed = false;
    if ( pError ) { xllmErrorInit(pError); }
    if ( ppResponse ) { *ppResponse = NULL; }
    if ( !pCall || !ppResponse || !pCall->pFuture || pCall->bWaited ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "call can only be waited once");
        return XLLM_RESULT_ERROR;
    }
    iStatus = xrtNetFutureWait(pCall->pFuture, XNET_WAIT_INFINITE);
    if ( iStatus == XRT_NET_OK ) { pHttpResponse = (xhttpresponse*)xrtNetFutureValue(pCall->pFuture); }
    pCall->bWaited = true;
    if ( pHttpResponse ) {
        if ( pCall->uHttpStatus == 0u ) { pCall->uHttpStatus = pHttpResponse->iStatusCode; }
        xrtHttpResponseDestroy(pHttpResponse);
    }
    xrtNetFutureDestroy(pCall->pFuture);
    pCall->pFuture = NULL;

    if ( pCall->bCallbackCancelled ) {
        eResult = XLLM_RESULT_CANCELLED;
        goto done;
    }
    if ( pCall->tError.eCode != XLLM_ERROR_NONE ) {
        eResult = pCall->tError.eCode == XLLM_ERROR_CANCELLED ? XLLM_RESULT_CANCELLED : XLLM_RESULT_ERROR;
        goto done;
    }
    if ( iStatus != XRT_NET_OK ) {
        pCall->tError.iTransportStatus = (int32_t)iStatus;
        if ( iStatus == XRT_NET_TIMEOUT ) {
            xllm__error_set(&pCall->tError, XLLM_ERROR_TIMEOUT,
                pCall->tHttpDiagnostics.eError == XHTTP_ERROR_DEADLINE_EXCEEDED
                    ? "model operation deadline was exceeded" : "model request timed out");
            eResult = XLLM_RESULT_TIMEOUT;
        } else if ( iStatus == XRT_NET_CANCELLED ) {
            xllm__error_set(&pCall->tError, XLLM_ERROR_CANCELLED, "model request was cancelled");
            eResult = XLLM_RESULT_CANCELLED;
        } else {
            xllm__error_set(&pCall->tError, XLLM_ERROR_NETWORK, "model request failed");
        }
        goto done;
    }
    if ( pCall->uHttpStatus < 200u || pCall->uHttpStatus >= 300u ) {
        xllm__map_http_error(pCall);
        goto done;
    }
    if ( pCall->bSse ) {
        bParsed = xllm__sse_finish(pCall) && (pCall->bSawEvent || pCall->bDone || pCall->pResponse != NULL);
    } else if ( pCall->tRawBody.iLen ) {
        bParsed = xllm__parse_json_response(pCall, pCall->tRawBody.pData, pCall->tRawBody.iLen);
    }
    if ( !bParsed ) {
        if ( pCall->tError.eCode == XLLM_ERROR_NONE ) {
            xllm__error_set(&pCall->tError, XLLM_ERROR_PROTOCOL, "provider returned no usable response payload");
        }
        goto done;
    }
    if ( !xllm__finalize_response(pCall) ) {
        eResult = pCall->bCallbackCancelled ? XLLM_RESULT_CANCELLED : XLLM_RESULT_ERROR;
        goto done;
    }
    *ppResponse = pCall->pResponse;
    pCall->pResponse = NULL;
    pCall->bResponseTaken = true;
    eResult = XLLM_RESULT_OK;

done:
    xllm__capture_diagnostics(pCall, &pCall->tError.tDiagnostics);
    pCall->tError.iTransportStatus = pCall->tError.tDiagnostics.iTransportStatus;
    pCall->tError.tDiagnostics.bRetryable = xllmErrorRetryable(&pCall->tError);
    if ( ppResponse && *ppResponse ) {
        memcpy(&(*ppResponse)->tDiagnostics, &pCall->tError.tDiagnostics, sizeof(xllm_diagnostics));
    }
    xllm__error_copy(pError, &pCall->tError);
    return eResult;
}

bool xllmCallCancel(xllm_call* pCall)
{
    if ( !pCall || !pCall->pFuture ) { return false; }
    return xrtHttpCancel(pCall->pFuture);
}

void xllmCallDestroy(xllm_call* pCall)
{
    xhttpresponse* pHttpResponse = NULL;
    if ( !pCall ) { return; }
    xllm__atomic_store(&pCall->iClosing, 1);
    if ( pCall->pFuture ) {
        (void)xrtHttpCancel(pCall->pFuture);
        if ( xrtNetFutureWait(pCall->pFuture, XNET_WAIT_INFINITE) == XRT_NET_OK ) {
            pHttpResponse = (xhttpresponse*)xrtNetFutureValue(pCall->pFuture);
        }
        if ( pHttpResponse ) { xrtHttpResponseDestroy(pHttpResponse); }
        xrtNetFutureDestroy(pCall->pFuture);
        pCall->pFuture = NULL;
    }
    while ( xllm__atomic_load(&pCall->iCallbackActive) != 0 ) { xrtSleep(1u); }
    xllmResponseDestroy(pCall->pResponse);
    xllm__buf_reset(&pCall->tLine);
    xllm__buf_reset(&pCall->tEventData);
    xllm__buf_reset(&pCall->tRawBody);
    free(pCall->sSelectedModel);
    free(pCall);
}

xllm_result xllmClientComplete(
    xllm_client* pClient,
    const xllm_request* pRequest,
    const xllm_stream_callbacks* pCallbacks,
    xllm_response** ppResponse,
    xllm_error* pError
)
{
    xllm_call* pCall;
    xllm_error tAttemptError;
    xllm_result eResult = XLLM_RESULT_ERROR;
    uint32_t uAttempt;
    uint32_t uMaxAttempts;
    if ( ppResponse ) { *ppResponse = NULL; }
    if ( pError ) { xllmErrorInit(pError); }
    if ( !pClient || !pRequest || !ppResponse ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_ARGUMENT, "client, request, and response output are required");
        return XLLM_RESULT_ERROR;
    }
    uMaxAttempts = pClient->uMaxAttempts ? pClient->uMaxAttempts : 1u;
    for ( uAttempt = 1u; uAttempt <= uMaxAttempts; ++uAttempt ) {
        uint32_t uDelayMs;
        bool bCanRetry;
        bool bWillRetry;
        xllmErrorInit(&tAttemptError);
        if ( pRequest->pContext && xllm__context_result(pRequest->pContext, &tAttemptError) != XLLM_RESULT_OK ) {
            xllm__error_copy(pError, &tAttemptError);
            return tAttemptError.eCode == XLLM_ERROR_CANCELLED ? XLLM_RESULT_CANCELLED : XLLM_RESULT_TIMEOUT;
        }
        pCall = xllmClientStart(pClient, pRequest, pCallbacks, &tAttemptError);
        if ( !pCall ) {
            xllm__error_copy(pError, &tAttemptError);
            return XLLM_RESULT_ERROR;
        }
        pCall->uAttempt = uAttempt;
        eResult = xllmCallWait(pCall, ppResponse, &tAttemptError);
        xllmCallDestroy(pCall);
        if ( eResult == XLLM_RESULT_OK ) {
            xllm__error_copy(pError, &tAttemptError);
            return eResult;
        }
        bCanRetry = xllmErrorRetryable(&tAttemptError);
        bWillRetry = bCanRetry && uAttempt < uMaxAttempts;
        tAttemptError.tDiagnostics.bRetryable = bWillRetry;
        tAttemptError.tDiagnostics.bRetryExhausted = bCanRetry && !bWillRetry && uAttempt >= uMaxAttempts;
        if ( !bWillRetry ) {
            xllm__error_copy(pError, &tAttemptError);
            return eResult;
        }
        uDelayMs = xllm__retry_delay_ms(pClient, uAttempt, tAttemptError.tDiagnostics.uRetryAfterMs);
        if ( uDelayMs > 0u && !xllm__context_sleep(pRequest->pContext, uDelayMs) ) {
            eResult = xllm__context_result(pRequest->pContext, &tAttemptError);
            xllm__error_copy(pError, &tAttemptError);
            return eResult;
        }
    }
    xllm__error_copy(pError, &tAttemptError);
    return eResult;
}
