#define KIMI_BASE_URL "https://api.moonshot.cn/v1"
#define KIMI_MODEL    "kimi-k2.5"

#include "xllm.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

static const char *demo_env(const char *sName, const char *sDefault)
{
    const char *sValue = getenv(sName);
    return (sValue && sValue[0]) ? sValue : sDefault;
}

static int demo_add_optional_multimodal_inputs(xllm_turn *pTurn)
{
    const char *sImageUrl = getenv("KIMI_IMAGE_URL");
    const char *sImagePath = getenv("KIMI_IMAGE_PATH");
    const char *sImageMime = demo_env("KIMI_IMAGE_MIME", "image/png");
    int iStatus;

    if ( sImageUrl && sImageUrl[0] ) {
        iStatus = xllm_turn_add_image_url(pTurn, sImageUrl, sImageMime);
        if ( iStatus != XRT_NET_OK ) return iStatus;
    }
    if ( sImagePath && sImagePath[0] ) {
        iStatus = xllm_turn_add_image_file(pTurn, sImagePath, sImageMime);
        if ( iStatus != XRT_NET_OK ) return iStatus;
    }

    return XRT_NET_OK;
}

int main(void)
{
    const char *sApiKey = getenv("KIMI_API_KEY");
    const char *sModel = demo_env("KIMI_MODEL", KIMI_MODEL);
    xllm_runtime *pRuntime = NULL;
    xllm *pLlm = NULL;
    xllm_response *pResponse = NULL;
    xllm_profile tProfile;
    xllm_turn tTurn;
    xllm_call_options tCallOpts;
    xllm_error tError;
    bool bHasInput = false;
    int iStatus;

    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    xrtInit();

    printf("=== Kimi Native Multimodal Example ===\n");
    printf("Optional envs:\n");
    printf("  KIMI_API_KEY\n");
    printf("  KIMI_MODEL\n");
    printf("  KIMI_IMAGE_URL / KIMI_IMAGE_PATH\n\n");

    if ( !sApiKey || !sApiKey[0] ) {
        fprintf(stderr, "set KIMI_API_KEY first\n");
        return 1;
    }

    xllm_error_init(&tError);
    xllm_profile_init(&tProfile);
    xllm_turn_init(&tTurn);
    xllm_call_options_init(&tCallOpts);

    if ( xllm_runtime_create(NULL, &pRuntime) != XRT_NET_OK || !pRuntime ) {
        fprintf(stderr, "failed to create runtime\n");
        return 2;
    }
    if ( xllm_register_kimi_native_adapter(pRuntime) != XRT_NET_OK ) {
        fprintf(stderr, "failed to register kimi native adapter\n");
        xllm_runtime_destroy(pRuntime);
        return 3;
    }

    tProfile.sId = "kimi-native";
    tProfile.sProvider = "moonshot";
    tProfile.sAdapter = XLLM_ADAPTER_KIMI_NATIVE;
    tProfile.sBaseUrl = KIMI_BASE_URL;
    tProfile.tAuth.eKind = XLLM_AUTH_BEARER;
    tProfile.tAuth.sSecret = sApiKey;
    tProfile.tModels.tText.sModelId = sModel;
    tProfile.tModels.tText.tCaps.uFlags =
        XLLM_CAP_TEXT_IN |
        XLLM_CAP_TEXT_OUT;
    tProfile.tModels.tMultimodal.sModelId = sModel;
    tProfile.tModels.tMultimodal.tCaps.uFlags =
        XLLM_CAP_TEXT_IN |
        XLLM_CAP_IMAGE_IN |
        XLLM_CAP_TEXT_OUT;

    if ( xllm_register_profile(pRuntime, &tProfile) != XRT_NET_OK ) {
        fprintf(stderr, "failed to register profile\n");
        xllm_runtime_destroy(pRuntime);
        return 4;
    }

    pLlm = xllm_create(pRuntime, NULL);
    if ( !pLlm || xllm_bind_profile(pLlm, "kimi-native") != XRT_NET_OK ) {
        fprintf(stderr, "failed to create llm or bind profile\n");
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 5;
    }
    xllm_set_system_prompt(pLlm, "You are a concise multimodal assistant.");
    xllm_turn_add_user_text(&tTurn, "Please analyze any provided image and briefly say what you can infer.");

    if ( getenv("KIMI_IMAGE_URL") && getenv("KIMI_IMAGE_URL")[0] ) bHasInput = true;
    if ( getenv("KIMI_IMAGE_PATH") && getenv("KIMI_IMAGE_PATH")[0] ) bHasInput = true;

    if ( demo_add_optional_multimodal_inputs(&tTurn) != XRT_NET_OK ) {
        fprintf(stderr, "failed to add multimodal inputs\n");
        xllm_destroy(pLlm);
        xllm_error_free(&tError);
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 6;
    }

    if ( !bHasInput ) {
        printf("[assistant] No image input configured; set KIMI_IMAGE_URL or KIMI_IMAGE_PATH.\n");
        xllm_destroy(pLlm);
        xllm_error_free(&tError);
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 0;
    }

    tCallOpts.eStreamMode = XLLM_STREAM_OFF;
    tCallOpts.uTimeoutMs = 180000u;

    iStatus = xllm_send_ex(pLlm, &tTurn, &tCallOpts, &pResponse, &tError);
    if ( iStatus != XRT_NET_OK || !pResponse ) {
        fprintf(stderr, "request failed (status=%d, code=%d, msg=%s, http=%d)\n",
                iStatus,
                (int)tError.eCode,
                tError.sMessage ? tError.sMessage : "(null)",
                (int)tError.iHttpStatus);
        xllm_destroy(pLlm);
        xllm_error_free(&tError);
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 7;
    }

    printf("[assistant] %s\n\n", xllm_response_get_text(pResponse));
    if ( pResponse->sModel ) {
        printf("response model: %s\n", pResponse->sModel);
    }

    xllm_response_free(pResponse);
    xllm_destroy(pLlm);
    xllm_error_free(&tError);
    xllm_turn_reset(&tTurn);
    xllm_runtime_destroy(pRuntime);
    return 0;
}
