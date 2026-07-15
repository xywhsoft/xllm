#include "../xllm.c"

typedef struct test_events {
    int iStarts;
    int iText;
    int iReasoning;
    int iTool;
    int iUsage;
    int iDone;
} test_events;

typedef struct test_server_ctx {
    int iRequests;
    int iTransientRequests;
    int iSlowRequests;
    bool bSawAuth;
    bool bSawModel;
    bool bSawTools;
} test_server_ctx;

static int g_iFailures = 0;

#define CHECK(expr, name) do { \
    bool xllm_test_ok__ = !!(expr); \
    printf("  %-54s %s\n", (name), xllm_test_ok__ ? "PASS" : "FAIL"); \
    if ( !xllm_test_ok__ ) { ++g_iFailures; } \
} while (0)

static void test_model_profiles(void)
{
    const xllm_model_profile* pProfile = xllmModelProfileBuiltin("glm-5.2");
    xllm_model_profile tSnapshot;
    xllm_model_profile tInvalid;
    xllm_client_config tClientConfig;
    xllm_client* pClient;
    xllm_request tRequest;
    xllm_error tError;
    CHECK(pProfile && pProfile == xllmModelProfileBuiltin("glm-5.2-coding") &&
        pProfile->uContextWindowTokens == 1000000ull &&
        pProfile->uMaxOutputTokens == 131072u,
        "built-in GLM-5.2 capability profile resolves");
    CHECK(pProfile && xllmModelProfileValidate(pProfile, &tError) &&
        xllmModelProfileSupports(pProfile, XLLM_CAP_TOOL_CALL_OUT | XLLM_CAP_REASONING_CONTROL),
        "built-in model profile validates agent capabilities");
    xllmRequestInit(&tRequest);
    tRequest.bParallelToolCalls = true;
    tRequest.uMaxOutputTokens = 131072u;
    CHECK(xllmRequestSetReasoningEffort(&tRequest, "max") &&
        xllmRequestAddTextMessage(&tRequest, XLLM_ROLE_USER, "Inspect this project.") &&
        xllmRequestAddTool(&tRequest, "read_file", "Read a file", "{\"type\":\"object\"}", true) &&
        xllmModelProfileValidateRequest(pProfile, &tRequest, &tError),
        "profile accepts a declared coding-agent request");
    tRequest.uMaxOutputTokens = 131073u;
    CHECK(!xllmModelProfileValidateRequest(pProfile, &tRequest, &tError) &&
        tError.eCode == XLLM_ERROR_INVALID_ARGUMENT,
        "profile rejects output beyond the declared model limit");
    xllmRequestUnit(&tRequest);

    xllmModelProfileInit(&tInvalid);
    tInvalid.sId = "invalid";
    tInvalid.sModel = "invalid";
    tInvalid.uContextWindowTokens = 1000u;
    tInvalid.uMaxInputTokens = 1001u;
    tInvalid.uMaxOutputTokens = 200u;
    CHECK(!xllmModelProfileValidate(&tInvalid, &tError),
        "invalid shared-window profile is rejected");

    xllmClientConfigInit(&tClientConfig);
    tClientConfig.sBaseUrl = "http://127.0.0.1:1/v1/chat/completions";
    tClientConfig.sModel = NULL;
    tClientConfig.pModelProfile = pProfile;
    tClientConfig.uMaxOutputTokens = 131072u;
    tClientConfig.bVerifyPeer = false;
    pClient = xllmClientCreate(&tClientConfig, &tError);
    CHECK(pClient && xllmClientGetModelProfile(pClient, &tSnapshot) &&
        strcmp(tSnapshot.sId, "glm-5.2-coding") == 0 &&
        strcmp(tSnapshot.sModel, "glm-5.2") == 0,
        "client retains an owned model-profile snapshot");
    xllmClientDestroy(pClient);
}

static bool test_on_event(void* pUserData, const xllm_event* pEvent)
{
    test_events* pEvents = (test_events*)pUserData;
    if ( !pEvents || !pEvent ) { return false; }
    switch ( pEvent->eKind ) {
        case XLLM_EVENT_RESPONSE_START: ++pEvents->iStarts; break;
        case XLLM_EVENT_TEXT_DELTA: ++pEvents->iText; break;
        case XLLM_EVENT_REASONING_DELTA: ++pEvents->iReasoning; break;
        case XLLM_EVENT_TOOL_CALL_DELTA: ++pEvents->iTool; break;
        case XLLM_EVENT_USAGE: ++pEvents->iUsage; break;
        case XLLM_EVENT_RESPONSE_DONE: ++pEvents->iDone; break;
        default: return false;
    }
    return true;
}

static bool test_server_request(
    ptr pOwner,
    xhttpdserver* pServer,
    xhttpdconn* pConn,
    const xhttpdrequest* pRequest,
    xhttpdresponse* pResponse
)
{
    static const char sStream[] =
        "data: {\"id\":\"resp_live\",\"model\":\"glm-test\",\"choices\":[{\"index\":0,\"delta\":{\"reasoning_content\":\"inspect \"},\"finish_reason\":null}]}\n\n"
        "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"working\",\"tool_calls\":[{\"index\":0,\"id\":\"call_a\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"pa\"}},{\"index\":1,\"id\":\"call_b\",\"function\":{\"name\":\"search\",\"arguments\":\"{\\\"q\\\":\"}}]},\"finish_reason\":null}]}\n\n"
        "data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"th\\\":\\\"main.c\\\"}\"}},{\"index\":1,\"function\":{\"arguments\":\"\\\"agent\\\"}\"}}]},\"finish_reason\":\"tool_calls\"}]}\n\n"
        "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":120,\"completion_tokens\":30,\"total_tokens\":150,\"completion_tokens_details\":{\"reasoning_tokens\":9}}}\n\n"
        "data: [DONE]\n\n";
    static const char sJson[] =
        "{\"id\":\"resp_json\",\"model\":\"glm-test\",\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"fallback\"},\"finish_reason\":\"stop\"}],\"usage\":{\"prompt_tokens\":10,\"completion_tokens\":2,\"total_tokens\":12}}";
    static const char sError[] = "{\"error\":{\"code\":\"rate_limit\",\"message\":\"slow down\"}}";
    static const char sPolicyError[] = "{\"error\":{\"code\":1313,\"message\":\"account policy restricted\"}}";
    test_server_ctx* pCtx = (test_server_ctx*)pOwner;
    const char* sAuth;
    (void)pServer;
    (void)pConn;
    if ( !pCtx || !pRequest || !pResponse ) { return false; }
    ++pCtx->iRequests;
    sAuth = xrtHttpdRequestHeader(pRequest, "Authorization");
    if ( sAuth && strcmp(sAuth, "Bearer test-key") == 0 ) { pCtx->bSawAuth = true; }
    if ( pRequest->pBody && strstr(pRequest->pBody, "\"model\":\"glm-test\"") ) { pCtx->bSawModel = true; }
    if ( pRequest->pBody && strstr(pRequest->pBody, "\"tools\":[") ) { pCtx->bSawTools = true; }
    (void)xrtHttpdResponseSetHeader(pResponse, "X-Request-Id", "request-local-1");
    if ( strstr(pRequest->sPath, "/transient/") ) {
        ++pCtx->iTransientRequests;
        if ( pCtx->iTransientRequests == 1 ) {
            (void)xrtHttpdResponseSetHeader(pResponse, "Retry-After-Ms", "1");
            xrtHttpdResponseSetStatus(pResponse, 503u, "Service Unavailable");
            return xrtHttpdResponseSetBodyCopy(pResponse, sError, sizeof(sError) - 1u, "application/json");
        }
        xrtHttpdResponseSetStatus(pResponse, 200u, "OK");
        return xrtHttpdResponseSetBodyCopy(pResponse, sJson, sizeof(sJson) - 1u, "application/json");
    }
    if ( strstr(pRequest->sPath, "/slow/") ) {
        ++pCtx->iSlowRequests;
        xrtSleep(250u);
        xrtHttpdResponseSetStatus(pResponse, 200u, "OK");
        return xrtHttpdResponseSetBodyCopy(pResponse, sJson, sizeof(sJson) - 1u, "application/json");
    }
    if ( strstr(pRequest->sPath, "/error/") ) {
        (void)xrtHttpdResponseSetHeader(pResponse, "Retry-After-Ms", "1");
        xrtHttpdResponseSetStatus(pResponse, 429u, "Too Many Requests");
        return xrtHttpdResponseSetBodyCopy(pResponse, sError, sizeof(sError) - 1u, "application/json");
    }
    if ( strstr(pRequest->sPath, "/policy/") ) {
        xrtHttpdResponseSetStatus(pResponse, 429u, "Too Many Requests");
        return xrtHttpdResponseSetBodyCopy(pResponse, sPolicyError, sizeof(sPolicyError) - 1u, "application/json");
    }
    if ( strstr(pRequest->sPath, "/json/") ) {
        xrtHttpdResponseSetStatus(pResponse, 200u, "OK");
        return xrtHttpdResponseSetBodyCopy(pResponse, sJson, sizeof(sJson) - 1u, "application/json");
    }
    xrtHttpdResponseSetStatus(pResponse, 200u, "OK");
    return xrtHttpdResponseSetBodyCopy(pResponse, sStream, sizeof(sStream) - 1u, "text/event-stream");
}

static xllm_client* test_make_client(const char* sBaseUrl, xllm_provider eProvider)
{
    xllm_client_config tConfig;
    xllm_error tError;
    xllmClientConfigInit(&tConfig);
    tConfig.sBaseUrl = sBaseUrl;
    tConfig.sApiKey = "test-key";
    tConfig.sModel = "glm-test";
    tConfig.eProvider = eProvider;
    tConfig.uMaxOutputTokens = 131072u;
    tConfig.uTimeoutMs = 5000u;
    tConfig.uIdleTimeoutMs = 2000u;
    tConfig.uMaxAttempts = 3u;
    tConfig.uRetryBaseDelayMs = 1u;
    tConfig.uRetryMaxDelayMs = 5u;
    tConfig.bVerifyPeer = false;
    return xllmClientCreate(&tConfig, &tError);
}

static void test_build_json(void)
{
    xllm_client* pClient = test_make_client("http://127.0.0.1:1/v1", XLLM_PROVIDER_GLM);
    xllm_client* pOpenAIClient = test_make_client("http://127.0.0.1:1/v1", XLLM_PROVIDER_OPENAI_COMPAT);
    xllm_request tRequest;
    xllm_message tAssistant;
    xllm_error tError;
    char* sJson;
    xllmRequestInit(&tRequest);
    xllmMessageInit(&tAssistant, XLLM_ROLE_ASSISTANT);
    CHECK(pClient != NULL && pOpenAIClient != NULL, "provider client configurations");
    CHECK(xllmRequestAddTextMessage(&tRequest, XLLM_ROLE_SYSTEM, "You are an agent."), "add system message");
    CHECK(xllmRequestAddTextMessage(&tRequest, XLLM_ROLE_USER, "Inspect the project."), "add user message");
    CHECK(xllmMessageSetReasoning(&tAssistant, "continue prior thought"), "set assistant reasoning continuity");
    CHECK(xllmMessageAddToolCall(&tAssistant, "call_old", "read_file", "{\"path\":\"old.c\"}"), "add assistant tool call");
    CHECK(xllmRequestAddMessage(&tRequest, &tAssistant), "add assistant tool-call message");
    CHECK(xllmRequestAddToolResult(&tRequest, "call_old", "file contents"), "add tool result");
    CHECK(xllmRequestAddTool(&tRequest, "read_file", "Read one file", "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}", true), "add strict tool schema");
    sJson = xllmClientBuildRequestJson(pClient, &tRequest, &tError);
    CHECK(sJson != NULL && xrtJsonValid((str)sJson, strlen(sJson)), "request JSON is valid");
    CHECK(sJson && strstr(sJson, "\"max_tokens\":131072"), "configured output token budget serialized");
    CHECK(sJson && strstr(sJson, "\"thinking\":{\"type\":\"enabled\",\"clear_thinking\":false}"), "GLM preserved thinking control serialized");
    CHECK(sJson && strstr(sJson, "\"tool_stream\":true"), "GLM streaming function calls enabled");
    CHECK(sJson && strstr(sJson, "\"strict\":true") == NULL && strstr(sJson, "parallel_tool_calls") == NULL, "GLM request omits undocumented OpenAI-only tool fields");
    CHECK(sJson && strstr(sJson, "\"tool_call_id\":\"call_old\""), "tool result correlation serialized");
    xllmFree(sJson);
    sJson = xllmClientBuildRequestJson(pOpenAIClient, &tRequest, &tError);
    CHECK(sJson && strstr(sJson, "\"strict\":true") && strstr(sJson, "\"parallel_tool_calls\":true"), "OpenAI-compatible strict and parallel tool fields retained");
    CHECK(sJson && strstr(sJson, "tool_stream") == NULL, "OpenAI-compatible request omits GLM tool_stream field");
    xllmFree(sJson);
    xllmErrorInit(&tError);
    tError.eCode = XLLM_ERROR_NETWORK;
    CHECK(xllmErrorRetryable(&tError), "network failure without model data is retryable");
    tError.tDiagnostics.bModelDataDelivered = true;
    CHECK(!xllmErrorRetryable(&tError), "delivered model data suppresses automatic retry");
    xllmMessageUnit(&tAssistant);
    xllmRequestUnit(&tRequest);
    xllmClientDestroy(pClient);
    xllmClientDestroy(pOpenAIClient);
}

static void test_fragmented_parser(void)
{
    static const char sSse[] =
        "data: {\"id\":\"resp_frag\",\"model\":\"glm-test\",\"choices\":[{\"index\":0,\"delta\":{\"reasoning_content\":\"think\"},\"finish_reason\":null}]}\r\n\r\n"
        "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"done\",\"tool_calls\":[{\"index\":0,\"id\":\"a\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"p\"}},{\"index\":1,\"id\":\"b\",\"function\":{\"name\":\"search\",\"arguments\":\"{\\\"q\\\":\"}}]},\"finish_reason\":null}]}\n\n"
        "data: {\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"ath\\\":\\\"x.c\\\"}\"}},{\"index\":1,\"function\":{\"arguments\":\"\\\"needle\\\"}\"}}]},\"finish_reason\":\"tool_calls\"}],\"usage\":{\"prompt_tokens\":5,\"completion_tokens\":7,\"total_tokens\":12}}\n\n"
        "data: [DONE]\n\n";
    xllm_call* pCall = (xllm_call*)calloc(1u, sizeof(*pCall));
    test_events tEvents = {0};
    size_t i = 0u;
    size_t iStep = 1u;
    bool bFeedOk = true;
    CHECK(pCall != NULL, "fragmented parser call allocation");
    if ( !pCall ) { return; }
    pCall->uHttpStatus = 200u;
    pCall->bSse = true;
    pCall->sSelectedModel = xllm__strdup("glm-test");
    pCall->tCallbacks.pUserData = &tEvents;
    pCall->tCallbacks.OnEvent = test_on_event;
    while ( i < sizeof(sSse) - 1u ) {
        size_t iChunk = iStep;
        if ( iChunk > sizeof(sSse) - 1u - i ) { iChunk = sizeof(sSse) - 1u - i; }
        if ( !xllm__sse_feed(pCall, sSse + i, iChunk) ) { bFeedOk = false; break; }
        i += iChunk;
        iStep = iStep == 13u ? 1u : iStep + 1u;
    }
    CHECK(bFeedOk, "arbitrarily fragmented stream accepted");
    if ( !bFeedOk ) {
        printf("    parser error: %s\n", pCall->tError.sMessage);
    }
    CHECK(xllm__sse_finish(pCall), "fragmented SSE finalization");
    {
        bool bFinal = xllm__finalize_response(pCall);
        CHECK(bFinal, "fragmented response finalization");
        if ( !bFinal ) {
            printf("    finalize error: %s\n", pCall->tError.sMessage);
            if ( pCall->pResponse && pCall->pResponse->iToolCallCount > 1u ) {
                printf("    tool[1] arguments: %s\n", pCall->pResponse->pToolCalls[1].sArgumentsJson);
            }
        }
    }
    CHECK(pCall->pResponse && strcmp(pCall->pResponse->sContent, "done") == 0, "text deltas assembled");
    CHECK(pCall->pResponse && pCall->pResponse->sReasoningContent && strcmp(pCall->pResponse->sReasoningContent, "think") == 0, "reasoning deltas assembled");
    CHECK(pCall->pResponse && pCall->pResponse->iToolCallCount == 2u, "interleaved multi-tool calls assembled");
    CHECK(pCall->pResponse && pCall->pResponse->iToolCallCount > 0u && strcmp(pCall->pResponse->pToolCalls[0].sArgumentsJson, "{\"path\":\"x.c\"}") == 0, "tool arguments fragments assembled");
    CHECK(pCall->pResponse && pCall->pResponse->iToolCallCount > 1u && strcmp(pCall->pResponse->pToolCalls[1].sArgumentsJson, "{\"q\":\"needle\"}") == 0, "second tool arguments assembled");
    CHECK(pCall->pResponse && pCall->pResponse->tUsage.uTotalTokens == 12u, "stream usage parsed");
    CHECK(tEvents.iReasoning == 1 && tEvents.iText == 1 && tEvents.iTool == 4 && tEvents.iUsage == 1 && tEvents.iDone == 1, "normalized stream events emitted");
    xllmCallDestroy(pCall);
}

static void test_malformed_parser(void)
{
    static const char sMalformed[] =
        "data: {\"choices\":[{\"unterminated\":\"value}\n\n";
    xllm_call* pCall = (xllm_call*)calloc(1u, sizeof(*pCall));
    bool bAccepted;
    CHECK(pCall != NULL, "malformed parser call allocation");
    if ( !pCall ) return;
    pCall->uHttpStatus = 200u;
    pCall->bSse = true;
    bAccepted = xllm__sse_feed(pCall, sMalformed, sizeof(sMalformed) - 1u);
    CHECK(!bAccepted && pCall->tError.eCode == XLLM_ERROR_PARSE &&
        strcmp(pCall->tError.sMessage,
            "invalid JSON in provider event stream") == 0,
        "malformed SSE reports the precise parse failure");
    CHECK(!pCall->bSawEvent && !pCall->bDone && pCall->pResponse == NULL,
        "malformed SSE delivers no partial model response");
    xllmCallDestroy(pCall);
}

static void test_transport(void)
{
    xnetengineconfig tEngineConfig;
    xhttpdconfig tServerConfig;
    xhttpdevents tHttpEvents;
    xnetengine* pEngine = NULL;
    xhttpdserver* pServer = NULL;
    test_server_ctx tServerCtx = {0};
    char sBaseUrl[256];
    char sJsonUrl[256];
    char sErrorUrl[256];
    char sPolicyUrl[256];
    char sTransientUrl[256];
    char sSlowUrl[256];
    xllm_client* pClient = NULL;
    xllm_client* pJsonClient = NULL;
    xllm_client* pErrorClient = NULL;
    xllm_client* pPolicyClient = NULL;
    xllm_client* pTransientClient = NULL;
    xllm_client* pSlowClient = NULL;
    xctx* pContext = NULL;
    xllm_request tRequest;
    xllm_response* pResponse = NULL;
    xllm_error tError;
    xllm_stream_callbacks tCallbacks;
    test_events tEvents = {0};
    xllm_result eResult;

    xrtNetEngineConfigInit(&tEngineConfig);
    tEngineConfig.iWorkerCount = 1u;
    pEngine = xrtNetEngineCreate(&tEngineConfig);
    CHECK(pEngine != NULL && xrtNetEngineStart(pEngine) == XRT_NET_OK, "local provider engine starts");
    memset(&tHttpEvents, 0, sizeof(tHttpEvents));
    tHttpEvents.OnRequest = test_server_request;
    xrtHttpdConfigInit(&tServerConfig);
    tServerConfig.iBodyLimit = 1024u * 1024u;
    (void)xrtNetAddrParse(&tServerConfig.tBindAddr, "127.0.0.1", 0u);
    pServer = pEngine ? xrtHttpdCreate(pEngine, &tServerConfig, &tHttpEvents, &tServerCtx) : NULL;
    CHECK(pServer != NULL && xrtHttpdStart(pServer) == XRT_NET_OK, "local provider HTTP server starts");
    if ( !pServer ) { goto cleanup; }
    (void)snprintf(sBaseUrl, sizeof(sBaseUrl), "http://127.0.0.1:%u/v1", (unsigned)xrtHttpdBoundPort(pServer));
    (void)snprintf(sJsonUrl, sizeof(sJsonUrl), "http://127.0.0.1:%u/json/v1", (unsigned)xrtHttpdBoundPort(pServer));
    (void)snprintf(sErrorUrl, sizeof(sErrorUrl), "http://127.0.0.1:%u/error/v1", (unsigned)xrtHttpdBoundPort(pServer));
    (void)snprintf(sPolicyUrl, sizeof(sPolicyUrl), "http://127.0.0.1:%u/policy/v1", (unsigned)xrtHttpdBoundPort(pServer));
    (void)snprintf(sTransientUrl, sizeof(sTransientUrl), "http://127.0.0.1:%u/transient/v1", (unsigned)xrtHttpdBoundPort(pServer));
    (void)snprintf(sSlowUrl, sizeof(sSlowUrl), "http://127.0.0.1:%u/slow/v1", (unsigned)xrtHttpdBoundPort(pServer));
    pClient = test_make_client(sBaseUrl, XLLM_PROVIDER_GLM);
    pJsonClient = test_make_client(sJsonUrl, XLLM_PROVIDER_OPENAI_COMPAT);
    pErrorClient = test_make_client(sErrorUrl, XLLM_PROVIDER_OPENAI_COMPAT);
    pPolicyClient = test_make_client(sPolicyUrl, XLLM_PROVIDER_OPENAI_COMPAT);
    pTransientClient = test_make_client(sTransientUrl, XLLM_PROVIDER_OPENAI_COMPAT);
    pSlowClient = test_make_client(sSlowUrl, XLLM_PROVIDER_OPENAI_COMPAT);
    CHECK(pClient && pJsonClient && pErrorClient && pPolicyClient && pTransientClient && pSlowClient, "transport clients created");

    xllmRequestInit(&tRequest);
    (void)xllmRequestAddTextMessage(&tRequest, XLLM_ROLE_USER, "Use both tools.");
    (void)xllmRequestAddTool(&tRequest, "read_file", "Read a file", "{\"type\":\"object\",\"properties\":{}}", false);
    (void)xllmRequestAddTool(&tRequest, "search", "Search text", "{\"type\":\"object\",\"properties\":{}}", false);
    memset(&tCallbacks, 0, sizeof(tCallbacks));
    tCallbacks.pUserData = &tEvents;
    tCallbacks.OnEvent = test_on_event;
    eResult = xllmClientComplete(pClient, &tRequest, &tCallbacks, &pResponse, &tError);
    CHECK(eResult == XLLM_RESULT_OK, "streaming transport completes");
    if ( eResult != XLLM_RESULT_OK ) {
        printf("    transport error: %s (%s), provider=%s, http=%d\n", tError.sMessage, xllmErrorCodeName(tError.eCode), tError.sProviderMessage, (int)tError.iHttpStatus);
    }
    CHECK(pResponse && pResponse->iToolCallCount == 2u, "transport preserves multiple tool calls");
    CHECK(pResponse && strcmp(pResponse->pToolCalls[0].sArgumentsJson, "{\"path\":\"main.c\"}") == 0, "transport assembles split tool arguments");
    CHECK(pResponse && pResponse->tUsage.uReasoningTokens == 9u, "transport parses reasoning usage");
    CHECK(pResponse && pResponse->sRequestId && strcmp(pResponse->sRequestId, "request-local-1") == 0, "transport captures request id");
    CHECK(pResponse && pResponse->tDiagnostics.uAttemptCount == 1u &&
        strcmp(pResponse->tDiagnostics.sTransportError, "none") == 0 &&
        strcmp(pResponse->tDiagnostics.sTransportPhase, "complete") == 0,
        "transport success diagnostics captured");
    CHECK(tEvents.iStarts == 1 && tEvents.iDone == 1, "transport emits lifecycle events");
    xllmResponseDestroy(pResponse);
    pResponse = NULL;

    eResult = xllmClientComplete(pJsonClient, &tRequest, NULL, &pResponse, &tError);
    CHECK(eResult == XLLM_RESULT_OK && pResponse && strcmp(pResponse->sContent, "fallback") == 0, "non-SSE JSON fallback completes");
    xllmResponseDestroy(pResponse);
    pResponse = NULL;

    eResult = xllmClientComplete(pTransientClient, &tRequest, NULL, &pResponse, &tError);
    CHECK(eResult == XLLM_RESULT_OK && pResponse && strcmp(pResponse->sContent, "fallback") == 0,
        "transient provider failure retries to success");
    CHECK(pResponse && pResponse->tDiagnostics.uAttemptCount == 2u &&
        pResponse->tDiagnostics.uMaxAttempts == 3u && tServerCtx.iTransientRequests == 2,
        "successful retry reports final attempt metadata");
    xllmResponseDestroy(pResponse);
    pResponse = NULL;

    eResult = xllmClientComplete(pErrorClient, &tRequest, NULL, &pResponse, &tError);
    CHECK(eResult == XLLM_RESULT_ERROR && tError.eCode == XLLM_ERROR_RATE_LIMIT, "HTTP rate-limit error normalized");
    CHECK(strcmp(tError.sProviderMessage, "slow down") == 0, "provider error message preserved");
    CHECK(tError.tDiagnostics.uAttemptCount == 3u && tError.tDiagnostics.bRetryExhausted &&
        !tError.tDiagnostics.bRetryable && xllmErrorRetryable(&tError),
        "retry exhaustion remains observable and classifiable");
    CHECK(tError.tDiagnostics.iTransportStatus == XRT_NET_OK &&
        strcmp(tError.tDiagnostics.sTransportPhase, "complete") == 0 &&
        tError.tDiagnostics.uRetryAfterMs == 1u,
        "HTTP failure carries transport and retry-after diagnostics");

    eResult = xllmClientComplete(pPolicyClient, &tRequest, NULL, &pResponse, &tError);
    if ( eResult != XLLM_RESULT_ERROR || strcmp(tError.sProviderCode, "1313") != 0 ||
         strcmp(tError.sProviderMessage, "account policy restricted") != 0 ) {
        printf("    policy result=%d error=%s http=%d code='%s' provider='%s' attempts=%u\n",
            (int)eResult, xllmErrorCodeName(tError.eCode), (int)tError.iHttpStatus,
            tError.sProviderCode, tError.sProviderMessage,
            (unsigned)tError.tDiagnostics.uAttemptCount);
    }
    CHECK(eResult == XLLM_RESULT_ERROR && tError.eCode == XLLM_ERROR_RATE_LIMIT &&
        strcmp(tError.sProviderCode, "1313") == 0 &&
        strcmp(tError.sProviderMessage, "account policy restricted") == 0,
        "numeric provider policy code and message preserved");
    CHECK(tError.tDiagnostics.uAttemptCount == 1u &&
        !tError.tDiagnostics.bRetryable && !tError.tDiagnostics.bRetryExhausted &&
        !xllmErrorRetryable(&tError),
        "account policy restriction is not retried as a transient 429");

    pContext = xrtContextCreate(NULL);
    CHECK(pContext && xrtContextCancel(pContext), "pre-cancelled model context created");
    xllmRequestSetContext(&tRequest, pContext);
    eResult = xllmClientComplete(pClient, &tRequest, NULL, &pResponse, &tError);
    CHECK(eResult == XLLM_RESULT_CANCELLED && tError.eCode == XLLM_ERROR_CANCELLED &&
        tError.tDiagnostics.bContextAttached &&
        strcmp(tError.tDiagnostics.sContextStatus, "cancelled") == 0 &&
        strcmp(tError.tDiagnostics.sTransportError, "cancelled") == 0,
        "pre-cancelled context stops before transport");
    xrtContextRelease(pContext);
    pContext = xrtContextCreateTimeout(NULL, 50u);
    xllmRequestSetContext(&tRequest, pContext);
    eResult = xllmClientComplete(pSlowClient, &tRequest, NULL, &pResponse, &tError);
    CHECK(eResult == XLLM_RESULT_TIMEOUT && tError.eCode == XLLM_ERROR_TIMEOUT &&
        tError.tDiagnostics.bContextAttached &&
        strcmp(tError.tDiagnostics.sContextStatus, "deadline_exceeded") == 0 &&
        strcmp(tError.tDiagnostics.sTransportError, "deadline_exceeded") == 0 &&
        tError.tDiagnostics.uEffectiveTimeoutMs > 0u,
        "live model deadline propagates structured diagnostics");
    xrtContextRelease(pContext);
    pContext = NULL;
    xllmRequestSetContext(&tRequest, NULL);
    CHECK(tServerCtx.iRequests == 9 && tServerCtx.iSlowRequests == 1 &&
        tServerCtx.bSawAuth && tServerCtx.bSawModel && tServerCtx.bSawTools,
        "server observed auth, model, tools, retries, and one deadline request");
    xllmRequestUnit(&tRequest);

cleanup:
    xrtContextRelease(pContext);
    xllmResponseDestroy(pResponse);
    xllmClientDestroy(pSlowClient);
    xllmClientDestroy(pTransientClient);
    xllmClientDestroy(pPolicyClient);
    xllmClientDestroy(pErrorClient);
    xllmClientDestroy(pJsonClient);
    xllmClientDestroy(pClient);
    xrtSleep(300u);
    if ( pServer ) { xrtHttpdStop(pServer); xrtHttpdDestroy(pServer); }
    if ( pEngine ) { xrtNetEngineStop(pEngine); xrtNetEngineDestroy(pEngine); }
    xrtNetSyncShutdownHiddenEngine();
}

int main(void)
{
    printf("xllm v2 tests\n");
    if ( !xrtInit() ) {
        fprintf(stderr, "xrtInit failed\n");
        return 1;
    }
    test_model_profiles();
    test_build_json();
    test_fragmented_parser();
    test_malformed_parser();
    test_transport();
    xrtUnit();
    printf("xllm v2: %s (%d failures)\n", g_iFailures ? "FAIL" : "PASS", g_iFailures);
    return g_iFailures ? 1 : 0;
}
