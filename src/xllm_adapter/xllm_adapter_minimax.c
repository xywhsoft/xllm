#include "xllm_adapter.h"

static int32 xllm__minimax_native_chat(
    void *pCtx,
    const xllm_profile *pProfile,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse,
    xllm_error *pError
)
{
    return xllm__openai_compat_chat(pCtx, pProfile, pRequest, pOptions, ppResponse, pError);
}

XLLM_API int xllm_register_minimax_native_adapter(xllm_runtime *pRuntime)
{
    xllm_adapter tAdapter;

    if ( !pRuntime ) {
        return XRT_NET_ERROR;
    }

    memset(&tAdapter, 0, sizeof(tAdapter));
    tAdapter.sName = XLLM_ADAPTER_MINIMAX_NATIVE;
    tAdapter.pCtx = pRuntime;
    tAdapter.pfnChat = xllm__minimax_native_chat;
    return xllm_register_adapter(pRuntime, &tAdapter);
}
