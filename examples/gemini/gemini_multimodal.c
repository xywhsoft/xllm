#include "xllm.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#endif

static const char *demo_env(const char *sName, const char *sDefault)
{
    const char *sValue = getenv(sName);
    return (sValue && sValue[0]) ? sValue : sDefault;
}

int main(void)
{
    const char *sApiKey = getenv("GEMINI_API_KEY");
    const char *sBaseUrl = demo_env("GEMINI_BASE_URL", "https://generativelanguage.googleapis.com/v1beta/models");
    const char *sModel = demo_env("GEMINI_MODEL", "gemini-2.5-flash");
    const char *sImageUrl = getenv("GEMINI_IMAGE_URL");
    const char *sImagePath = getenv("GEMINI_IMAGE_PATH");
    const char *sImageFileId = getenv("GEMINI_IMAGE_FILE_ID");
    const char *sImageMime = demo_env("GEMINI_IMAGE_MIME", "image/png");
    const char *sFileUrl = getenv("GEMINI_FILE_URL");
    const char *sFilePath = getenv("GEMINI_FILE_PATH");
    const char *sFileFileId = getenv("GEMINI_FILE_FILE_ID");
    const char *sFileMime = demo_env("GEMINI_FILE_MIME", "application/pdf");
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

    printf("=== Gemini Native Multimodal Example ===\n");
    printf("base url : %s\n", sBaseUrl);
    printf("model    : %s\n\n", sModel);
    printf("Optional envs:\n");
    printf("  GEMINI_IMAGE_URL / GEMINI_IMAGE_PATH / GEMINI_IMAGE_FILE_ID\n");
    printf("  GEMINI_FILE_URL / GEMINI_FILE_PATH / GEMINI_FILE_FILE_ID\n\n");

    if ( !sApiKey || !sApiKey[0] ) {
        fprintf(stderr, "set GEMINI_API_KEY first\n");
        return 2;
    }

    xllm_profile_init(&tProfile);
    xllm_turn_init(&tTurn);
    xllm_call_options_init(&tCallOpts);
    xllm_error_init(&tError);

    if ( xllm_runtime_create(NULL, &pRuntime) != XRT_NET_OK || !pRuntime ) {
        fprintf(stderr, "failed to create runtime\n");
        return 3;
    }
    if ( xllm_register_gemini_native_adapter(pRuntime) != XRT_NET_OK ) {
        fprintf(stderr, "failed to register gemini native adapter\n");
        xllm_runtime_destroy(pRuntime);
        return 4;
    }

    tProfile.sId = "gemini-native";
    tProfile.sProvider = "google";
    tProfile.sAdapter = XLLM_ADAPTER_GEMINI_NATIVE;
    tProfile.sBaseUrl = sBaseUrl;
    tProfile.tAuth.eKind = XLLM_AUTH_API_KEY_HEADER;
    tProfile.tAuth.sHeaderName = "x-goog-api-key";
    tProfile.tAuth.sSecret = sApiKey;
    tProfile.tModels.tText.sModelId = sModel;
    tProfile.tModels.tText.tCaps.uFlags =
        XLLM_CAP_TEXT_IN |
        XLLM_CAP_IMAGE_IN |
        XLLM_CAP_FILE_IN |
        XLLM_CAP_TEXT_OUT |
        XLLM_CAP_JSON_OUT;

    if ( xllm_register_profile(pRuntime, &tProfile) != XRT_NET_OK ) {
        fprintf(stderr, "failed to register profile\n");
        xllm_runtime_destroy(pRuntime);
        return 5;
    }

    pLlm = xllm_create(pRuntime, NULL);
    if ( !pLlm || xllm_bind_profile(pLlm, "gemini-native") != XRT_NET_OK ) {
        fprintf(stderr, "failed to create llm or bind profile\n");
        xllm_destroy(pLlm);
        xllm_runtime_destroy(pRuntime);
        return 6;
    }

    xllm_set_system_prompt(pLlm, "You are a concise multimodal assistant.");
    xllm_turn_add_user_text(&tTurn, "Please describe every provided image or file briefly and mention missing context if needed.");

    if ( sImageUrl && sImageUrl[0] ) {
        if ( xllm_turn_add_image_url(&tTurn, sImageUrl, sImageMime) != XRT_NET_OK ) {
            fprintf(stderr, "failed to add image url\n");
            return 7;
        }
        bHasInput = true;
    }
    if ( sImagePath && sImagePath[0] ) {
        if ( xllm_turn_add_image_file(&tTurn, sImagePath, sImageMime) != XRT_NET_OK ) {
            fprintf(stderr, "failed to add image path\n");
            return 8;
        }
        bHasInput = true;
    }
    if ( sImageFileId && sImageFileId[0] ) {
        if ( xllm_turn_add_image_file_id(&tTurn, sImageFileId, sImageMime) != XRT_NET_OK ) {
            fprintf(stderr, "failed to add image file id\n");
            return 9;
        }
        bHasInput = true;
    }
    if ( sFileUrl && sFileUrl[0] ) {
        if ( xllm_turn_add_file_url(&tTurn, sFileUrl, sFileMime) != XRT_NET_OK ) {
            fprintf(stderr, "failed to add file url\n");
            return 10;
        }
        bHasInput = true;
    }
    if ( sFilePath && sFilePath[0] ) {
        if ( xllm_turn_add_file(&tTurn, sFilePath, sFileMime) != XRT_NET_OK ) {
            fprintf(stderr, "failed to add file path\n");
            return 11;
        }
        bHasInput = true;
    }
    if ( sFileFileId && sFileFileId[0] ) {
        if ( xllm_turn_add_file_file_id(&tTurn, sFileFileId, sFileMime) != XRT_NET_OK ) {
            fprintf(stderr, "failed to add file file id\n");
            return 12;
        }
        bHasInput = true;
    }

    if ( !bHasInput ) {
        printf("[assistant] No image/file input configured; set one of the optional GEMINI_* input env vars.\n");
        xllm_destroy(pLlm);
        xllm_error_free(&tError);
        xllm_turn_reset(&tTurn);
        xllm_runtime_destroy(pRuntime);
        return 0;
    }

    tCallOpts.uTimeoutMs = 120000u;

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
        return 13;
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
