#include "xllm.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#endif

static const char *demo_env2(const char *sNameA, const char *sNameB, const char *sDefault)
{
    const char *sValue = getenv(sNameA);
    if ( sValue && sValue[0] ) {
        return sValue;
    }
    sValue = getenv(sNameB);
    return (sValue && sValue[0]) ? sValue : sDefault;
}

static int demo_add_optional_multimodal_inputs(xllm_turn *pTurn)
{
    const char *sImageUrl = demo_env2("DOUBAO_IMAGE_URL", "ARK_IMAGE_URL", NULL);
    const char *sImagePath = demo_env2("DOUBAO_IMAGE_PATH", "ARK_IMAGE_PATH", NULL);
    const char *sImageMime = demo_env2("DOUBAO_IMAGE_MIME", "ARK_IMAGE_MIME", "image/png");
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
    const char *sApiKey = demo_env2("DOUBAO_API_KEY", "ARK_API_KEY", NULL);
    const char *sBaseUrl = demo_env2("DOUBAO_BASE_URL", "ARK_BASE_URL", "https://ark.cn-beijing.volces.com/api/v3");
    const char *sModel = demo_env2("DOUBAO_MODEL", "ARK_MODEL", NULL);
    xllm_runtime *pRuntime = NULL;
    xllm *pLlm = NULL;
    xllm_response *pResponse = NULL;
    xllm_profile tProfile;
    xllm_turn tTurn;
    xllm_call_options tCallOpts;
    xllm_error tError;
    bool bHasInput = false;
    int iStatus;

#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    xrtInit();

    printf("=== Doubao Native Multimodal Example ===\n");
    printf("base url : %s\n", sBaseUrl);
    printf("model    : %s\n\n", sModel ? sModel : "(set DOUBAO_MODEL or ARK_MODEL)");
    printf("Optional envs:\n");
    printf("  DOUBAO_API_KEY / ARK_API_KEY\n");
    printf("  DOUBAO_IMAGE_URL / DOUBAO_IMAGE_PATH\n\n");

    if ( !sApiKey || !sApiKey[0] ) {
        fprintf(stderr, "set DOUBAO_API_KEY or ARK_API_KEY first\n");
        return 2;
    }
    if ( !sModel || !sModel[0] ) {
        fprintf(stderr, "set DOUBAO_MODEL or ARK_MODEL first\n");
        return 3;
    }

    xllm_profile_init(&tProfile);
    xllm_turn_init(&tTurn);
    xllm_call_options_init(&tCallOpts);
    xllm_error_init(&tError);

    if ( xllm_runtime_create(NULL, &pRuntime) != XRT_NET_OK || !pRuntime ) {
        fprintf(stderr, "failed to create runtime\n");
        return 4;
    }
    if ( xllm_register_doubao_native_adapter(pRuntime) != XRT_NET_OK ) {
        fprintf(stderr, "failed to register doubao native adapter\n");
        xllm_runtime_destroy(pRuntime);
        return 5;
    }

    tProfile.sId = "doubao-native";
    tProfile.sProvider = "volcengine";
    tProfile.sAdapter = XLLM_ADAPTER_DOUBAO_NATIVE;
    tProfile.sBaseUrl = sBaseUrl;
    tProfile.tAuth.eKind = XLLM_AUTH_BEARER;
    tProfile.tAuth.sSecret = sApiKey;
    tProfile.tModels.tText.sModelId = sModel;
    tProfile.tModels.tText.tCaps.uFlags = XLLM_CAP_TEXT_IN | XLLM_CAP_TEXT_OUT;
    tProfile.tModels.tMultimodal.sModelId = sModel;
    tProfile.tModels.tMultimodal.tCaps.uFlags =
        XLLM_CAP_TEXT_IN |
        XLLM_CAP_IMAGE_IN |
        XLLM_CAP_TEXT_OUT;

    if ( xllm_register_profile(pRuntime, &tProfile) != XRT_NET_OK ) {
        fprintf(stderr, "failed to register profile\n");
        xllm_runtime_destroy(pRuntime);
        return 6;
    }

    pLlm = xllm_create(pRuntime, NULL);
    if ( !pLlm || xllm_bind_profile(pLlm, "doubao-native") != XRT_NET_OK ) {
        fprintf(stderr, "failed to create llm or bind profile\n");
        xllm_destroy(pLlm);
        xllm_runtime_destroy(pRuntime);
        return 7;
    }

    xllm_set_system_prompt(pLlm, "You are a concise multimodal assistant.");
    xllm_turn_add_user_text(&tTurn, "Please analyze any provided image or file and briefly say what you can infer.");

    if ( demo_env2("DOUBAO_IMAGE_URL", "ARK_IMAGE_URL", NULL) ) bHasInput = true;
    if ( demo_env2("DOUBAO_IMAGE_PATH", "ARK_IMAGE_PATH", NULL) ) bHasInput = true;

    if ( demo_add_optional_multimodal_inputs(&tTurn) != XRT_NET_OK ) {
        fprintf(stderr, "failed to add multimodal inputs\n");
        xllm_destroy(pLlm);
        xllm_error_free(&tError);
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 8;
    }

    if ( !bHasInput ) {
        printf("[assistant] No image/file input configured; set one of the optional DOUBAO_* or ARK_* multimodal env vars.\n");
        xllm_destroy(pLlm);
        xllm_error_free(&tError);
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 0;
    }

    tCallOpts.uTimeoutMs = 180000u;

    iStatus = xllm_send_ex(pLlm, &tTurn, &tCallOpts, &pResponse, &tError);
    if ( iStatus != XRT_NET_OK || !pResponse ) {
        fprintf(
            stderr,
            "request failed (status=%d, code=%d, http=%d, msg=%s)\n",
            iStatus,
            (int)tError.eCode,
            (int)tError.iHttpStatus,
            tError.sMessage ? tError.sMessage : "(null)"
        );
        xllm_destroy(pLlm);
        xllm_error_free(&tError);
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 9;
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
