#include "xllm_session.h"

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

static const xllm_call_options *xllm__resolve_call_options(
    const xllm_call_options *pDefaultOptions,
    const xllm_call_options *pCallOptions
)
{
    return pCallOptions ? pCallOptions : pDefaultOptions;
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

    iStatus = xllm_chat(
        pLlm->pRuntime,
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
    xllm_request tRequest;
    xfuture *pFuture;

    if ( !pLlm || !pTurn || !pLlm->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm send arguments are invalid");
    }

    xllm_request_init(&tRequest);
    if ( xllm__build_request_from_turn(&tRequest, pLlm->sProfileId, pLlm->sSystemPrompt, pTurn) != XRT_NET_OK ) {
        xllm_request_reset(&tRequest);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build request");
    }

    pFuture = xllm_chat_async_thread(
        pLlm->pRuntime,
        &tRequest,
        xllm__resolve_call_options(&pLlm->tDefaultCallOptions, pOptions)
    );
    xllm_request_reset(&tRequest);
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
    xllm_request tRequest;
    xfuture *pFuture;

    if ( !pLlm || !pTurn || !pLlm->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm send arguments are invalid");
    }

    xllm_request_init(&tRequest);
    if ( xllm__build_request_from_turn(&tRequest, pLlm->sProfileId, pLlm->sSystemPrompt, pTurn) != XRT_NET_OK ) {
        xllm_request_reset(&tRequest);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build request");
    }

    pFuture = xllm_chat_async_engine(
        pLlm->pRuntime,
        pEngine,
        uAffinityKey,
        &tRequest,
        xllm__resolve_call_options(&pLlm->tDefaultCallOptions, pOptions)
    );
    xllm_request_reset(&tRequest);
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
    xllm_request tRequest;
    xfuture *pFuture;

    if ( !pLlm || !pTurn || !pLlm->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm send arguments are invalid");
    }

    xllm_request_init(&tRequest);
    if ( xllm__build_request_from_turn(&tRequest, pLlm->sProfileId, pLlm->sSystemPrompt, pTurn) != XRT_NET_OK ) {
        xllm_request_reset(&tRequest);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build request");
    }

    pFuture = xllm_chat_async_co(
        pLlm->pRuntime,
        pSched,
        &tRequest,
        xllm__resolve_call_options(&pLlm->tDefaultCallOptions, pOptions),
        iStackSize
    );
    xllm_request_reset(&tRequest);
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
    xllm_session_options_init(&pSession->tOptions);
    if ( pOptions ) {
        if ( xllm__session_options_clone(&pSession->tOptions, pOptions) != XRT_NET_OK ) {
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

    xllm__free_cstr(&pSession->sProfileId);
    xllm__free_cstr(&pSession->sSystemPrompt);
    xllm__session_options_reset(&pSession->tOptions);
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
    return pSession ? XRT_NET_OK : XRT_NET_ERROR;
}

XLLM_API int xllm_session_compact(
    xllm_session *pSession,
    const xllm_compact_options *pOptions,
    xllm_compact_result *pResult
)
{
    (void)pOptions;

    if ( !pSession || !pResult ) {
        return XRT_NET_ERROR;
    }

    memset(pResult, 0, sizeof(*pResult));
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
    int32 iStatus;

    if ( !pSession || !pTurn || !ppResponse || !pSession->sProfileId ) {
        return XRT_NET_ERROR;
    }

    xllm_request_init(&tRequest);
    iStatus = xllm__build_request_from_turn(&tRequest, pSession->sProfileId, pSession->sSystemPrompt, pTurn);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    iStatus = xllm_chat(pSession->pRuntime, &tRequest, pOptions, ppResponse);
    xllm_request_reset(&tRequest);
    return iStatus;
}

XLLM_API xfuture *xllm_session_chat_async_thread(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions
)
{
    xllm_request tRequest;
    xfuture *pFuture;

    if ( !pSession || !pTurn || !pSession->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm session arguments are invalid");
    }

    xllm_request_init(&tRequest);
    if ( xllm__build_request_from_turn(&tRequest, pSession->sProfileId, pSession->sSystemPrompt, pTurn) != XRT_NET_OK ) {
        xllm_request_reset(&tRequest);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build session request");
    }

    pFuture = xllm_chat_async_thread(pSession->pRuntime, &tRequest, pOptions);
    xllm_request_reset(&tRequest);
    return pFuture;
}

XLLM_API xfuture *xllm_session_chat_async_engine(
    xllm_session *pSession,
    xnetengine *pEngine,
    uint32 uAffinityKey,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions
)
{
    xllm_request tRequest;
    xfuture *pFuture;

    if ( !pSession || !pTurn || !pSession->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm session arguments are invalid");
    }

    xllm_request_init(&tRequest);
    if ( xllm__build_request_from_turn(&tRequest, pSession->sProfileId, pSession->sSystemPrompt, pTurn) != XRT_NET_OK ) {
        xllm_request_reset(&tRequest);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build session request");
    }

    pFuture = xllm_chat_async_engine(pSession->pRuntime, pEngine, uAffinityKey, &tRequest, pOptions);
    xllm_request_reset(&tRequest);
    return pFuture;
}

XLLM_API xfuture *xllm_session_chat_async_co(
    xllm_session *pSession,
    xcosched *pSched,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions,
    size_t iStackSize
)
{
    xllm_request tRequest;
    xfuture *pFuture;

    if ( !pSession || !pTurn || !pSession->sProfileId ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm session arguments are invalid");
    }

    xllm_request_init(&tRequest);
    if ( xllm__build_request_from_turn(&tRequest, pSession->sProfileId, pSession->sSystemPrompt, pTurn) != XRT_NET_OK ) {
        xllm_request_reset(&tRequest);
        return xllm__make_error_future(XRT_NET_ERROR, "xllm failed to build session request");
    }

    pFuture = xllm_chat_async_co(pSession->pRuntime, pSched, &tRequest, pOptions, iStackSize);
    xllm_request_reset(&tRequest);
    return pFuture;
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

    pState->sProfileId = xllm__dup_cstr(pSession->sProfileId);
    pState->sSystemPrompt = xllm__dup_cstr(pSession->sSystemPrompt);
    pState->tVendorExtra = pSession->tOptions.tVendorExtra;
    xllm__xvalue_addref(pState->tVendorExtra);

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
    return iStatus;
}

XLLM_API void xllm_session_state_free(xllm_session_state *pState)
{
    if ( !pState ) {
        return;
    }

    xllm__free_cstr(&pState->sProfileId);
    xllm__free_cstr(&pState->sSystemPrompt);
    xllm__xvalue_release(&pState->tVendorExtra);
    xrtFree(pState);
}
