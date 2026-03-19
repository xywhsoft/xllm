#include "xllm_request.h"

#include <stdio.h>

static bool xllm__part_requires_multimodal_kind(xllm_part_kind eKind)
{
    return eKind == XLLM_PART_IMAGE ||
           eKind == XLLM_PART_FILE ||
           eKind == XLLM_PART_AUDIO ||
           eKind == XLLM_PART_VIDEO;
}

static bool xllm__message_requires_multimodal(const xllm_message *pMessage)
{
    size_t i;

    if ( !pMessage ) {
        return false;
    }

    for ( i = 0; i < pMessage->iPartCount; ++i ) {
        if ( xllm__part_requires_multimodal_kind(pMessage->pParts[i].eKind) ) {
            return true;
        }
    }
    return false;
}

static bool xllm__request_requires_multimodal(const xllm_request *pRequest)
{
    size_t i;

    if ( !pRequest ) {
        return false;
    }

    for ( i = 0; i < pRequest->iMessageCount; ++i ) {
        if ( xllm__message_requires_multimodal(&pRequest->pMessages[i]) ) {
            return true;
        }
    }

    for ( i = 0; i < pRequest->iContextBlockCount; ++i ) {
        size_t j;
        for ( j = 0; j < pRequest->pContextBlocks[i].iMessageCount; ++j ) {
            if ( xllm__message_requires_multimodal(&pRequest->pContextBlocks[i].pMessages[j]) ) {
                return true;
            }
        }
    }

    return false;
}

static uint32 xllm__estimate_text_tokens(const char *sText)
{
    size_t iLen;

    if ( !sText || !sText[0] ) {
        return 0;
    }

    iLen = strlen(sText);
    return (uint32)((iLen + 3u) / 4u);
}

static uint32 xllm__estimate_part_tokens(const xllm_content_part *pPart)
{
    if ( !pPart ) {
        return 0;
    }

    if ( pPart->eKind == XLLM_PART_JSON ) {
        return 32;
    }

    switch ( pPart->as.tSource.eKind ) {
        case XLLM_SOURCE_INLINE_TEXT:
            return xllm__estimate_text_tokens(pPart->as.tSource.as.sText);
        case XLLM_SOURCE_INLINE_BYTES:
            return (uint32)((pPart->as.tSource.as.tBytes.iSize + 255u) / 256u);
        case XLLM_SOURCE_URL:
            return 32 + xllm__estimate_text_tokens(pPart->as.tSource.as.sUrl);
        case XLLM_SOURCE_PROVIDER_FILE_ID:
            return 16 + xllm__estimate_text_tokens(pPart->as.tSource.as.sFileId);
        default:
            return 0;
    }
}

static uint32 xllm__estimate_message_tokens(const xllm_message *pMessage)
{
    uint32 uTokens = 4;
    size_t i;

    if ( !pMessage ) {
        return 0;
    }

    for ( i = 0; i < pMessage->iPartCount; ++i ) {
        uTokens += xllm__estimate_part_tokens(&pMessage->pParts[i]);
    }

    for ( i = 0; i < pMessage->iToolCallCount; ++i ) {
        uTokens += 16;
        uTokens += xllm__estimate_text_tokens(pMessage->pToolCalls[i].sToolId);
        uTokens += xllm__estimate_text_tokens(pMessage->pToolCalls[i].sToolName);
        uTokens += xllm__estimate_text_tokens(pMessage->pToolCalls[i].sArgumentsJson);
    }

    return uTokens;
}

static int xllm__read_file_bytes(const char *sPath, void **ppData, size_t *piSize)
{
    FILE *pFile;
    long iFileSize;
    void *pData;

    if ( !sPath || !ppData || !piSize ) {
        return XRT_NET_ERROR;
    }

    *ppData = NULL;
    *piSize = 0;

    pFile = fopen(sPath, "rb");
    if ( !pFile ) {
        return XRT_NET_ERROR;
    }

    if ( fseek(pFile, 0, SEEK_END) != 0 ) {
        fclose(pFile);
        return XRT_NET_ERROR;
    }

    iFileSize = ftell(pFile);
    if ( iFileSize < 0 ) {
        fclose(pFile);
        return XRT_NET_ERROR;
    }

    if ( fseek(pFile, 0, SEEK_SET) != 0 ) {
        fclose(pFile);
        return XRT_NET_ERROR;
    }

    pData = xrtCalloc(1, (size_t)iFileSize);
    if ( iFileSize > 0 && !pData ) {
        fclose(pFile);
        return XRT_NET_ERROR;
    }

    if ( iFileSize > 0 && fread(pData, 1, (size_t)iFileSize, pFile) != (size_t)iFileSize ) {
        xrtFree(pData);
        fclose(pFile);
        return XRT_NET_ERROR;
    }

    fclose(pFile);
    *ppData = pData;
    *piSize = (size_t)iFileSize;
    return XRT_NET_OK;
}

static const char *xllm__path_basename(const char *sPath)
{
    const char *sSlash;
    const char *sBackslash;
    const char *sBase;

    if ( !sPath ) {
        return NULL;
    }

    sSlash = strrchr(sPath, '/');
    sBackslash = strrchr(sPath, '\\');
    sBase = sSlash;
    if ( !sBase || (sBackslash && sBackslash > sBase) ) {
        sBase = sBackslash;
    }

    return sBase ? (sBase + 1) : sPath;
}

static int xllm__turn_add_part_as_user_message(xllm_turn *pTurn, xllm_content_part *pPart)
{
    xllm_message tMessage;
    xllm_message *pMessages;

    if ( !pTurn || !pPart ) {
        return XRT_NET_ERROR;
    }

    memset(&tMessage, 0, sizeof(tMessage));
    tMessage.eRole = XLLM_ROLE_USER;
    tMessage.pParts = (xllm_content_part *)xrtCalloc(1, sizeof(xllm_content_part));
    if ( !tMessage.pParts ) {
        return XRT_NET_ERROR;
    }

    tMessage.iPartCount = 1;
    tMessage.pParts[0] = *pPart;
    memset(pPart, 0, sizeof(*pPart));

    pMessages = (xllm_message *)xrtRealloc(pTurn->pMessages, (pTurn->iMessageCount + 1) * sizeof(xllm_message));
    if ( !pMessages ) {
        xllm__message_free(&tMessage);
        return XRT_NET_ERROR;
    }

    pTurn->pMessages = pMessages;
    pTurn->pMessages[pTurn->iMessageCount] = tMessage;
    ++pTurn->iMessageCount;

    return XRT_NET_OK;
}

XLLM_API int xllm_validate_request(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_error *pError
)
{
    const xllm_profile *pProfile;
    const xllm_adapter *pAdapter;
    bool bNeedsMultimodal;

    (void)pOptions;

    if ( pError ) {
        xllm_error_reset(pError);
    }

    if ( !pRuntime || !pRequest || !pRequest->sProfileId ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "request or profile_id is missing");
        return XRT_NET_ERROR;
    }

    pProfile = xllm__runtime_find_profile(pRuntime, pRequest->sProfileId);
    if ( !pProfile ) {
        xllm__error_set(pError, XLLM_ERROR_MODEL_NOT_FOUND, "profile not found");
        return XRT_NET_ERROR;
    }

    pAdapter = xllm__runtime_find_adapter(pRuntime, pProfile->sAdapter);
    if ( !pAdapter ) {
        xllm__error_set(pError, XLLM_ERROR_INTERNAL, "adapter not found");
        return XRT_NET_ERROR;
    }

    if ( pRequest->iMessageCount == 0 && pRequest->iContextBlockCount == 0 ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "request has no messages or context blocks");
        return XRT_NET_ERROR;
    }

    bNeedsMultimodal = xllm__request_requires_multimodal(pRequest);
    if ( pRequest->eSlot == XLLM_SLOT_TEXT && bNeedsMultimodal ) {
        xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_CAPABILITY, "text slot cannot accept multimodal input");
        return XRT_NET_ERROR;
    }

    if ( bNeedsMultimodal ) {
        if ( !pProfile->tModels.tMultimodal.sModelId || !pProfile->tModels.tMultimodal.sModelId[0] ) {
            xllm__error_set(pError, XLLM_ERROR_MISSING_MULTIMODAL_MODEL, "multimodal input requires a multimodal model binding");
            return XRT_NET_ERROR;
        }
    } else if ( !pProfile->tModels.tText.sModelId && !pProfile->tModels.tMultimodal.sModelId ) {
        xllm__error_set(pError, XLLM_ERROR_MODEL_NOT_FOUND, "profile has no available model binding");
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_count_tokens(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    xllm_token_count_result *pResult,
    xllm_error *pError
)
{
    const xllm_profile *pProfile;
    const xllm_adapter *pAdapter;
    uint32 uTotalTokens = 0;
    size_t i;

    if ( pError ) {
        xllm_error_reset(pError);
    }

    if ( !pRuntime || !pRequest || !pResult ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "token count arguments are invalid");
        return XRT_NET_ERROR;
    }

    memset(pResult, 0, sizeof(*pResult));
    pProfile = xllm__runtime_find_profile(pRuntime, pRequest->sProfileId);
    pAdapter = pProfile ? xllm__runtime_find_adapter(pRuntime, pProfile->sAdapter) : NULL;
    if ( pAdapter && pAdapter->pfnCountTokens ) {
        return pAdapter->pfnCountTokens(pAdapter->pCtx, pProfile, pRequest, pResult, pError);
    }

    for ( i = 0; i < pRequest->iMessageCount; ++i ) {
        uTotalTokens += xllm__estimate_message_tokens(&pRequest->pMessages[i]);
    }

    for ( i = 0; i < pRequest->iContextBlockCount; ++i ) {
        size_t j;
        for ( j = 0; j < pRequest->pContextBlocks[i].iMessageCount; ++j ) {
            uTotalTokens += xllm__estimate_message_tokens(&pRequest->pContextBlocks[i].pMessages[j]);
        }
    }

    for ( i = 0; i < pRequest->iToolCount; ++i ) {
        uTotalTokens += 16;
        uTotalTokens += xllm__estimate_text_tokens(pRequest->pTools[i].sToolId);
        uTotalTokens += xllm__estimate_text_tokens(pRequest->pTools[i].sWireName);
        uTotalTokens += xllm__estimate_text_tokens(pRequest->pTools[i].sDescription);
    }

    pResult->uInputTokens = uTotalTokens;
    pResult->bEstimated = true;
    if ( pProfile ) {
        const xllm_model_binding *pBinding;
        bool bNeedsMultimodal = xllm__request_requires_multimodal(pRequest);
        pBinding = bNeedsMultimodal ? &pProfile->tModels.tMultimodal : &pProfile->tModels.tText;
        pResult->uEstimatedOutputReserve = pBinding->tCaps.uRecommendedOutputReserve;
    }
    if ( pResult->uEstimatedOutputReserve == 0 ) {
        pResult->uEstimatedOutputReserve = 1024;
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_turn_set_system_prompt(xllm_turn *pTurn, const char *sText)
{
    char *sCopy = NULL;

    if ( !pTurn ) {
        return XRT_NET_ERROR;
    }

    if ( sText ) {
        sCopy = xllm__dup_cstr(sText);
        if ( !sCopy ) {
            return XRT_NET_ERROR;
        }
    }

    xllm__free_cstr((char **)&pTurn->sSystemPrompt);
    pTurn->sSystemPrompt = sCopy;
    return XRT_NET_OK;
}

XLLM_API int xllm_turn_set_system_mode(xllm_turn *pTurn, xllm_system_mode eMode)
{
    if ( !pTurn ) {
        return XRT_NET_ERROR;
    }

    pTurn->eSystemMode = eMode;
    return XRT_NET_OK;
}

XLLM_API int xllm_turn_add_user_text(xllm_turn *pTurn, const char *sText)
{
    xllm_content_part tPart;

    if ( !pTurn || !sText ) {
        return XRT_NET_ERROR;
    }

    memset(&tPart, 0, sizeof(tPart));
    tPart.eKind = XLLM_PART_TEXT;
    tPart.as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
    tPart.as.tSource.sMimeType = xllm__dup_cstr("text/plain");
    tPart.as.tSource.as.sText = xllm__dup_cstr(sText);
    if ( !tPart.as.tSource.as.sText ) {
        xllm__content_part_free(&tPart);
        return XRT_NET_ERROR;
    }

    return xllm__turn_add_part_as_user_message(pTurn, &tPart);
}

XLLM_API int xllm_turn_add_image_file(xllm_turn *pTurn, const char *sPath, const char *sMimeType)
{
    xllm_content_part tPart;
    void *pData;
    size_t iSize;
    int32 iStatus;

    if ( !pTurn || !sPath ) {
        return XRT_NET_ERROR;
    }

    memset(&tPart, 0, sizeof(tPart));
    pData = NULL;
    iSize = 0;
    iStatus = xllm__read_file_bytes(sPath, &pData, &iSize);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    tPart.eKind = XLLM_PART_IMAGE;
    tPart.as.tSource.eKind = XLLM_SOURCE_INLINE_BYTES;
    tPart.as.tSource.sMimeType = xllm__dup_cstr(sMimeType ? sMimeType : "application/octet-stream");
    tPart.as.tSource.sName = xllm__dup_cstr(xllm__path_basename(sPath));
    tPart.as.tSource.as.tBytes.pData = pData;
    tPart.as.tSource.as.tBytes.iSize = iSize;
    return xllm__turn_add_part_as_user_message(pTurn, &tPart);
}

XLLM_API int xllm_turn_add_file(xllm_turn *pTurn, const char *sPath, const char *sMimeType)
{
    xllm_content_part tPart;
    void *pData;
    size_t iSize;
    int32 iStatus;

    if ( !pTurn || !sPath ) {
        return XRT_NET_ERROR;
    }

    memset(&tPart, 0, sizeof(tPart));
    pData = NULL;
    iSize = 0;
    iStatus = xllm__read_file_bytes(sPath, &pData, &iSize);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    tPart.eKind = XLLM_PART_FILE;
    tPart.as.tSource.eKind = XLLM_SOURCE_INLINE_BYTES;
    tPart.as.tSource.sMimeType = xllm__dup_cstr(sMimeType ? sMimeType : "application/octet-stream");
    tPart.as.tSource.sName = xllm__dup_cstr(xllm__path_basename(sPath));
    tPart.as.tSource.as.tBytes.pData = pData;
    tPart.as.tSource.as.tBytes.iSize = iSize;
    return xllm__turn_add_part_as_user_message(pTurn, &tPart);
}

XLLM_API int xllm_turn_add_tool(xllm_turn *pTurn, const xllm_tool_def *pTool)
{
    xllm_tool_def tCopy;
    xllm_tool_def *pTools;

    if ( !pTurn || !pTool ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__tool_def_clone(&tCopy, pTool) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    pTools = (xllm_tool_def *)xrtRealloc(pTurn->pTools, (pTurn->iToolCount + 1) * sizeof(xllm_tool_def));
    if ( !pTools ) {
        xllm__tool_def_free(&tCopy);
        return XRT_NET_ERROR;
    }

    pTurn->pTools = pTools;
    pTurn->pTools[pTurn->iToolCount] = tCopy;
    ++pTurn->iToolCount;

    return XRT_NET_OK;
}
