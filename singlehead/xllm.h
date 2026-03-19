/*
 * xllm single-header distribution
 *
 * Note:
 * - This file intentionally does not embed xrt.
 * - Distribute xllm together with xrt.h / xrt runtime sources.
 */


/* ===== begin: D:/Git/xllm/xllm.h ===== */

#ifndef XLLM_H
#define XLLM_H

#if defined(__has_include)
#  if __has_include("xrt.h")
#    include "xrt.h"
#  elif __has_include("lib/xrt.h")
#    include "lib/xrt.h"
#  else
#    error "xllm requires xrt.h to be available in the include path"
#  endif
#else
#  include "lib/xrt.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifndef XLLM_API
#ifdef XXAPI
#define XLLM_API XXAPI
#else
#define XLLM_API
#endif
#endif

#define XLLM_VERSION_MAJOR 0
#define XLLM_VERSION_MINOR 1
#define XLLM_VERSION_PATCH 0

#define XLLM_ADAPTER_OPENAI_COMPAT "openai_compat"

typedef struct xllm_runtime xllm_runtime;
typedef struct xllm xllm;
typedef struct xllm_session xllm_session;
typedef struct xllm_cancel_token xllm_cancel_token;
typedef struct xllm_session_state xllm_session_state;

typedef struct {
    bool bSet;
    bool bValue;
} xllm_opt_bool;

typedef struct {
    bool bSet;
    int32 iValue;
} xllm_opt_i32;

typedef struct {
    bool bSet;
    uint32 iValue;
} xllm_opt_u32;

typedef struct {
    bool bSet;
    uint64 uValue;
} xllm_opt_u64;

typedef struct {
    bool bSet;
    double fValue;
} xllm_opt_f64;

typedef enum {
    XLLM_LOG_ERROR = 1,
    XLLM_LOG_WARN,
    XLLM_LOG_INFO,
    XLLM_LOG_DEBUG,
    XLLM_LOG_TRACE
} xllm_log_level;

typedef enum {
    XLLM_TRACE_EVENT = 1,
    XLLM_TRACE_REQUEST,
    XLLM_TRACE_RESPONSE,
    XLLM_TRACE_STREAM,
    XLLM_TRACE_COMPACT,
    XLLM_TRACE_TOOL_LOOP
} xllm_trace_kind;

typedef enum {
    XLLM_DEBUG_NONE = 0,
    XLLM_DEBUG_HEADERS = 1,
    XLLM_DEBUG_BODY = 2,
    XLLM_DEBUG_WIRE = 3
} xllm_debug_mode;

typedef enum {
    XLLM_REDACT_DEFAULT = 0,
    XLLM_REDACT_OFF,
    XLLM_REDACT_STRICT
} xllm_redact_mode;

typedef void *(*xllm_malloc_fn)(void *pCtx, size_t iSize);
typedef void *(*xllm_realloc_fn)(void *pCtx, void *pPtr, size_t iSize);
typedef void (*xllm_free_fn)(void *pCtx, void *pPtr);

typedef struct {
    xllm_malloc_fn pfnMalloc;
    xllm_realloc_fn pfnRealloc;
    xllm_free_fn pfnFree;
    void *pCtx;
} xllm_allocator;

typedef void (*xllm_log_callback)(
    void *pCtx,
    xllm_log_level eLevel,
    const char *sComponent,
    const char *sMessage
);

typedef void (*xllm_trace_callback)(
    void *pCtx,
    xllm_trace_kind eKind,
    const xvalue *pPayload
);

typedef struct {
    const char *sName;
    const char *sValue;
} xllm_header;

typedef enum {
    XLLM_AUTH_NONE = 0,
    XLLM_AUTH_BEARER,
    XLLM_AUTH_API_KEY_HEADER
} xllm_auth_kind;

typedef struct {
    xllm_auth_kind eKind;
    const char *sSecret;
    const char *sHeaderName;
    const char *sScheme;
} xllm_auth;

typedef struct {
    xllm_opt_u32 tConnectTimeoutMs;
    xllm_opt_u32 tReadTimeoutMs;
    xllm_opt_bool tVerifyPeer;
    const char *sCaBundlePath;
    const char *sClientCertPath;
    const char *sClientKeyPath;
    xvalue tVendorExtra;
} xllm_transport_options;

typedef struct {
    const char *sOpenAIOrganizationId;
    const char *sOpenAIProjectId;
    const char *sAnthropicApiVersion;
    const char **psAnthropicBetaHeaders;
    size_t iAnthropicBetaHeaderCount;
    xvalue tVendorExtra;
} xllm_provider_options;

typedef enum {
    XLLM_CAP_MODE_AUTO = 0,
    XLLM_CAP_MODE_MERGE,
    XLLM_CAP_MODE_EXACT
} xllm_cap_mode;

typedef enum {
    XLLM_PARAM_RULE_UNSPECIFIED = 0,
    XLLM_PARAM_RULE_UNSUPPORTED,
    XLLM_PARAM_RULE_FIXED,
    XLLM_PARAM_RULE_RANGE,
    XLLM_PARAM_RULE_PASSTHROUGH
} xllm_param_rule_kind;

typedef struct {
    xllm_param_rule_kind eKind;
    double fFixed;
    double fMin;
    double fMax;
} xllm_float_rule;

typedef struct {
    xllm_param_rule_kind eKind;
    uint32 uFixed;
    uint32 uMin;
    uint32 uMax;
} xllm_u32_rule;

typedef enum {
    XLLM_WINDOW_UNSPECIFIED = 0,
    XLLM_WINDOW_SHARED_CONTEXT,
    XLLM_WINDOW_SPLIT_INPUT_OUTPUT
} xllm_window_mode;

typedef uint64 xllm_capability_flags;

#define XLLM_CAP_TEXT_IN              (1ull << 0)
#define XLLM_CAP_IMAGE_IN             (1ull << 1)
#define XLLM_CAP_FILE_IN              (1ull << 2)
#define XLLM_CAP_AUDIO_IN             (1ull << 3)
#define XLLM_CAP_VIDEO_IN             (1ull << 4)
#define XLLM_CAP_TOOL_RESULT_IN       (1ull << 5)
#define XLLM_CAP_TEXT_OUT             (1ull << 6)
#define XLLM_CAP_IMAGE_OUT            (1ull << 7)
#define XLLM_CAP_FILE_OUT             (1ull << 8)
#define XLLM_CAP_AUDIO_OUT            (1ull << 9)
#define XLLM_CAP_VIDEO_OUT            (1ull << 10)
#define XLLM_CAP_JSON_OUT             (1ull << 11)
#define XLLM_CAP_TOOL_CALL_OUT        (1ull << 12)
#define XLLM_CAP_THINKING_SUMMARY_OUT (1ull << 13)
#define XLLM_CAP_THINKING_FULL_OUT    (1ull << 14)
#define XLLM_CAP_STREAM               (1ull << 15)
#define XLLM_CAP_REASONING_CONTROL    (1ull << 16)
#define XLLM_CAP_PARALLEL_TOOL_CALL   (1ull << 17)
#define XLLM_CAP_CITATION_OUT         (1ull << 18)

typedef struct {
    xllm_capability_flags uFlags;
    const char **psSupportedMimeTypes;
    size_t iSupportedMimeTypeCount;
    xllm_window_mode eWindowMode;
    uint32 uMaxContextTokens;
    uint32 uMaxInputTokens;
    uint32 uMaxOutputTokens;
    uint32 uRecommendedOutputReserve;
    uint32 uMaxPartsPerMessage;
    uint32 uMaxImages;
    uint32 uMaxFiles;
    uint64 uMaxPartBytes;
    const char *sTokenizerId;
    xllm_float_rule tTemperatureRule;
    xllm_float_rule tTopPRule;
    xllm_u32_rule tMaxOutputTokensRule;
    xvalue tVendorExtra;
} xllm_model_caps;

typedef struct {
    const char *sModelId;
    const char *sAliasOf;
    xllm_cap_mode eCapMode;
    xllm_model_caps tCaps;
    xvalue tVendorExtra;
} xllm_model_binding;

typedef struct {
    xllm_model_binding tText;
    xllm_model_binding tMultimodal;
} xllm_profile_models;

typedef enum {
    XLLM_REASONING_DEFAULT = 0,
    XLLM_REASONING_OFF,
    XLLM_REASONING_LOW,
    XLLM_REASONING_MEDIUM,
    XLLM_REASONING_HIGH
} xllm_reasoning_level;

typedef struct {
    xllm_opt_bool tEnabled;
    xllm_reasoning_level eLevel;
    xllm_opt_u32 tBudgetTokens;
    xllm_opt_bool tExposeThinking;
    xvalue tVendorExtra;
} xllm_reasoning_options;

typedef enum {
    XLLM_RESPONSE_TEXT = 0,
    XLLM_RESPONSE_JSON,
    XLLM_RESPONSE_JSON_SCHEMA
} xllm_response_format_kind;

typedef struct {
    xllm_response_format_kind eKind;
    const char *sSchemaName;
    xvalue tJsonSchema;
    xvalue tVendorExtra;
} xllm_response_format;

typedef struct {
    xllm_opt_f64 tTemperature;
    xllm_opt_f64 tTopP;
    xllm_opt_u32 tMaxOutputTokens;
    xllm_opt_u32 tSeed;
    const char **psStop;
    size_t iStopCount;
} xllm_generation_params;

typedef struct {
    xllm_generation_params tGeneration;
    xllm_reasoning_options tReasoning;
    xllm_response_format tResponseFormat;
    xvalue tVendorExtra;
} xllm_profile_defaults;

typedef struct {
    const char *sId;
    const char *sName;
    const char *sProvider;
    const char *sAdapter;
    const char *sBaseUrl;
    xllm_auth tAuth;
    xllm_header *pDefaultHeaders;
    size_t iDefaultHeaderCount;
    xllm_provider_options tProviderOptions;
    xllm_transport_options tTransport;
    xllm_profile_models tModels;
    xllm_profile_defaults tDefaults;
    xvalue tVendorExtra;
} xllm_profile;

typedef enum {
    XLLM_SLOT_AUTO = 0,
    XLLM_SLOT_TEXT,
    XLLM_SLOT_MULTIMODAL
} xllm_slot;

typedef enum {
    XLLM_ROLE_SYSTEM = 1,
    XLLM_ROLE_USER,
    XLLM_ROLE_ASSISTANT,
    XLLM_ROLE_TOOL
} xllm_role;

typedef enum {
    XLLM_PART_TEXT = 1,
    XLLM_PART_IMAGE,
    XLLM_PART_FILE,
    XLLM_PART_AUDIO,
    XLLM_PART_VIDEO,
    XLLM_PART_JSON
} xllm_part_kind;

typedef enum {
    XLLM_SOURCE_INLINE_TEXT = 1,
    XLLM_SOURCE_INLINE_BYTES,
    XLLM_SOURCE_URL,
    XLLM_SOURCE_PROVIDER_FILE_ID
} xllm_source_kind;

typedef struct {
    xllm_source_kind eKind;
    const char *sMimeType;
    const char *sName;
    union {
        const char *sText;
        struct {
            const void *pData;
            size_t iSize;
        } tBytes;
        const char *sUrl;
        const char *sFileId;
    } as;
} xllm_data_source;

typedef struct {
    xllm_part_kind eKind;
    union {
        xllm_data_source tSource;
        xvalue tJsonValue;
    } as;
    xvalue tVendorExtra;
} xllm_content_part;

typedef struct {
    const char *sCallId;
    const char *sToolId;
    const char *sToolName;
    const char *sArgumentsJson;
    xvalue tContinuation;
    xvalue tVendorExtra;
} xllm_tool_call;

typedef struct {
    xllm_role eRole;
    const char *sToolCallId;
    const char *sToolName;
    xllm_content_part *pParts;
    size_t iPartCount;
    xllm_tool_call *pToolCalls;
    size_t iToolCallCount;
    xvalue tVendorExtra;
} xllm_message;

typedef enum {
    XLLM_CONTEXT_SYSTEM = 1,
    XLLM_CONTEXT_SESSION_SUMMARY,
    XLLM_CONTEXT_HISTORY,
    XLLM_CONTEXT_MEMORY,
    XLLM_CONTEXT_KNOWLEDGE,
    XLLM_CONTEXT_USER,
    XLLM_CONTEXT_TOOL_RESULT
} xllm_context_block_kind;

typedef struct {
    xllm_context_block_kind eKind;
    int32 iPriority;
    bool bPinned;
    xllm_message *pMessages;
    size_t iMessageCount;
    xvalue tVendorExtra;
} xllm_context_block;

typedef enum {
    XLLM_TOOL_CLIENT = 0,
    XLLM_TOOL_PROVIDER
} xllm_tool_kind;

typedef struct {
    const char *sToolId;
    const char *sWireName;
    const char *sDescription;
    xllm_tool_kind eKind;
    xvalue tInputSchema;
    xvalue tVendorExtra;
} xllm_tool_def;

typedef enum {
    XLLM_TOOL_CHOICE_AUTO = 0,
    XLLM_TOOL_CHOICE_NONE,
    XLLM_TOOL_CHOICE_REQUIRED,
    XLLM_TOOL_CHOICE_NAMED
} xllm_tool_choice_mode;

typedef struct {
    xllm_tool_choice_mode eMode;
    const char *sToolName;
    bool bAllowParallel;
} xllm_tool_policy;

typedef enum {
    XLLM_SYSTEM_INHERIT = 0,
    XLLM_SYSTEM_REPLACE,
    XLLM_SYSTEM_APPEND
} xllm_system_mode;

typedef struct {
    const char *sProfileId;
    xllm_slot eSlot;
    xllm_message *pMessages;
    size_t iMessageCount;
    xllm_context_block *pContextBlocks;
    size_t iContextBlockCount;
    xllm_tool_def *pTools;
    size_t iToolCount;
    xllm_tool_policy tToolPolicy;
    xllm_generation_params tGeneration;
    xllm_response_format tResponseFormat;
    xllm_reasoning_options tReasoning;
    xvalue tVendorExtra;
} xllm_request;

typedef struct {
    xllm_slot eSlot;
    const char *sSystemPrompt;
    xllm_system_mode eSystemMode;
    xllm_message *pMessages;
    size_t iMessageCount;
    xllm_context_block *pContextBlocks;
    size_t iContextBlockCount;
    xllm_tool_def *pTools;
    size_t iToolCount;
    xllm_tool_policy tToolPolicy;
    xllm_generation_params tGeneration;
    xllm_response_format tResponseFormat;
    xllm_reasoning_options tReasoning;
    xvalue tVendorExtra;
} xllm_turn;

typedef xllm_turn xllm_turn_request;

typedef enum {
    XLLM_STREAM_AUTO = 0,
    XLLM_STREAM_OFF,
    XLLM_STREAM_PREFER,
    XLLM_STREAM_REQUIRE
} xllm_stream_mode;

typedef enum {
    XLLM_ARTIFACT_REFERENCE_ONLY = 0,
    XLLM_ARTIFACT_INLINE_SMALL,
    XLLM_ARTIFACT_STREAM_TO_SINK
} xllm_artifact_policy;

typedef enum {
    XLLM_LOCAL_FILE_AUTO = 0,
    XLLM_LOCAL_FILE_INLINE_FIRST,
    XLLM_LOCAL_FILE_UPLOAD_REUSE_FIRST
} xllm_local_file_policy;

typedef struct {
    const char *sArtifactId;
    const char *sMimeType;
    const char *sName;
    uint64 uExpectedSize;
    uint32 uOutputIndex;
    xvalue tVendorExtra;
} xllm_artifact_info;

typedef bool (*xllm_artifact_begin_fn)(void *pCtx, const xllm_artifact_info *pInfo);
typedef bool (*xllm_artifact_write_fn)(void *pCtx, const char *sArtifactId, const void *pData, size_t iSize);
typedef bool (*xllm_artifact_end_fn)(void *pCtx, const char *sArtifactId, bool bCompleted);

typedef struct {
    void *pCtx;
    xllm_artifact_begin_fn pfnBegin;
    xllm_artifact_write_fn pfnWrite;
    xllm_artifact_end_fn pfnEnd;
} xllm_artifact_sink;

typedef enum {
    XLLM_ERROR_NONE = 0,
    XLLM_ERROR_AUTH,
    XLLM_ERROR_QUOTA,
    XLLM_ERROR_RATE_LIMIT,
    XLLM_ERROR_TIMEOUT,
    XLLM_ERROR_NETWORK,
    XLLM_ERROR_CANCELLED,
    XLLM_ERROR_INVALID_REQUEST,
    XLLM_ERROR_UNSUPPORTED_CAPABILITY,
    XLLM_ERROR_UNSUPPORTED_INPUT_TYPE,
    XLLM_ERROR_UNSUPPORTED_MIME_TYPE,
    XLLM_ERROR_INPUT_TOO_LARGE,
    XLLM_ERROR_TOO_MANY_INPUT_PARTS,
    XLLM_ERROR_MISSING_MULTIMODAL_MODEL,
    XLLM_ERROR_MODEL_NOT_FOUND,
    XLLM_ERROR_UPSTREAM_4XX,
    XLLM_ERROR_UPSTREAM_5XX,
    XLLM_ERROR_PARSE,
    XLLM_ERROR_INTERNAL,
    XLLM_ERROR_SESSION_CONTEXT_OVERFLOW,
    XLLM_ERROR_SESSION_COMPACT_FAILED,
    XLLM_ERROR_SESSION_SUMMARY_FAILED,
    XLLM_ERROR_SESSION_REQUIRES_MODEL_LIMITS
} xllm_error_code;

typedef struct {
    xllm_error_code eCode;
    int32 iStatus;
    int32 iHttpStatus;
    const char *sMessage;
    const char *sProviderCode;
    const char *sProviderMessage;
    const char *sRequestId;
    int32 iMessageIndex;
    int32 iPartIndex;
    xllm_capability_flags uRequiredCapability;
    const char *sSelectedModel;
    const char *sMimeType;
    xvalue tVendorExtra;
} xllm_error;

typedef enum {
    XLLM_OUTPUT_MESSAGE = 1,
    XLLM_OUTPUT_THINKING,
    XLLM_OUTPUT_TOOL_CALL,
    XLLM_OUTPUT_REFUSAL
} xllm_output_kind;

typedef struct {
    xllm_content_part *pParts;
    size_t iPartCount;
} xllm_output_message;

typedef struct {
    bool bVisible;
    const char *sFormat;
    const char *sText;
    xvalue tVendorExtra;
} xllm_output_thinking;

typedef struct {
    const char *sCallId;
    const char *sToolId;
    const char *sToolName;
    const char *sArgumentsJson;
    xvalue tContinuation;
    xvalue tVendorExtra;
} xllm_output_tool_call;

typedef struct {
    const char *sText;
    const char *sCategory;
    xvalue tVendorExtra;
} xllm_output_refusal;

typedef struct {
    xllm_output_kind eKind;
    union {
        xllm_output_message tMessage;
        xllm_output_thinking tThinking;
        xllm_output_tool_call tToolCall;
        xllm_output_refusal tRefusal;
    } as;
} xllm_output_item;

typedef struct {
    uint32 uInputTokens;
    uint32 uOutputTokens;
    uint32 uReasoningTokens;
    uint32 uCachedInputTokens;
    xvalue tVendorExtra;
} xllm_usage;

typedef enum {
    XLLM_STATUS_COMPLETED = 0,
    XLLM_STATUS_INCOMPLETE,
    XLLM_STATUS_TOOL_CALL_REQUIRED,
    XLLM_STATUS_REFUSED,
    XLLM_STATUS_CONTENT_FILTERED,
    XLLM_STATUS_CANCELLED,
    XLLM_STATUS_ERRORED
} xllm_response_status;

typedef struct {
    const char *sText;
    const char *sCategory;
    xvalue tVendorExtra;
} xllm_refusal_info;

typedef struct {
    const char *sBlockReason;
    xvalue tRatings;
    xvalue tVendorExtra;
} xllm_safety_info;

typedef struct {
    xllm_generation_params tGeneration;
    xllm_reasoning_options tReasoning;
    xllm_response_format tResponseFormat;
    xllm_stream_mode eStreamMode;
    xvalue tVendorExtra;
} xllm_effective_params;

typedef struct {
    const char *sId;
    const char *sProvider;
    const char *sProfileId;
    const char *sModel;
    xllm_response_status eStatus;
    const char *sFinishReason;
    xllm_output_item *pOutputs;
    size_t iOutputCount;
    const char *sVisibleText;
    xllm_usage tUsage;
    xllm_refusal_info tRefusal;
    xllm_safety_info tSafety;
    xllm_effective_params tEffectiveParams;
    bool bHasError;
    xllm_error tError;
    xvalue tRaw;
    xvalue tVendorExtra;
} xllm_response;

typedef enum {
    XLLM_EVENT_START = 1,
    XLLM_EVENT_OUTPUT_BEGIN,
    XLLM_EVENT_TEXT_DELTA,
    XLLM_EVENT_THINKING_DELTA,
    XLLM_EVENT_TOOL_CALL_DELTA,
    XLLM_EVENT_TOOL_CALL_READY,
    XLLM_EVENT_ARTIFACT_BEGIN,
    XLLM_EVENT_ARTIFACT_CHUNK,
    XLLM_EVENT_ARTIFACT_READY,
    XLLM_EVENT_REFUSAL,
    XLLM_EVENT_USAGE,
    XLLM_EVENT_OUTPUT_END,
    XLLM_EVENT_ERROR,
    XLLM_EVENT_END
} xllm_event_type;

typedef struct {
    xllm_event_type eType;
    bool bSynthetic;
    uint32 uOutputIndex;
    union {
        struct {
            const char *sResponseId;
            const char *sModel;
        } tStart;
        struct {
            xllm_output_kind eKind;
        } tOutputBegin;
        struct {
            const char *sText;
        } tTextDelta;
        struct {
            const char *sText;
            const char *sFormat;
        } tThinkingDelta;
        struct {
            const char *sCallId;
            const char *sToolId;
            const char *sToolName;
            const char *sArgumentsDelta;
        } tToolCallDelta;
        struct {
            xllm_output_tool_call tToolCall;
        } tToolCallReady;
        struct {
            xllm_artifact_info tInfo;
        } tArtifactBegin;
        struct {
            const char *sArtifactId;
            const void *pData;
            size_t iSize;
        } tArtifactChunk;
        struct {
            xllm_artifact_info tInfo;
        } tArtifactReady;
        struct {
            xllm_output_refusal tRefusal;
        } tRefusal;
        struct {
            xllm_usage tUsage;
        } tUsage;
        struct {
            xllm_error tError;
        } tError;
    } as;
} xllm_event;

typedef bool (*xllm_event_callback)(const xllm_event *pEvent, void *pUserData);

typedef struct {
    xllm_stream_mode eStreamMode;
    uint32 uTimeoutMs;
    xllm_cancel_token *pCancelToken;
    xllm_event_callback pfnOnEvent;
    void *pUserData;
    xllm_artifact_policy eArtifactPolicy;
    xllm_artifact_sink *pArtifactSink;
    uint32 uMaxRetries;
    uint32 uRetryBackoffBaseMs;
    uint32 uRetryBackoffMaxMs;
    double fRetryJitter;
    bool bBestEffortStructuredOutput;
    xllm_local_file_policy eLocalFilePolicy;
    xvalue tVendorExtra;
} xllm_call_options;

typedef struct {
    const char *sToolId;
    const char *sWireName;
    const char *sCallId;
    const char *sArgumentsJson;
    xvalue tContinuation;
    xvalue tVendorExtra;
} xllm_tool_exec_request;

typedef struct {
    xllm_content_part *pParts;
    size_t iPartCount;
    xvalue tVendorExtra;
} xllm_tool_exec_result;

typedef int32 (*xllm_tool_execute_fn)(
    void *pCtx,
    const xllm_tool_exec_request *pRequest,
    xllm_tool_exec_result *pResult,
    xllm_error *pError
);

typedef xfuture *(*xllm_tool_execute_async_fn)(
    void *pCtx,
    const xllm_tool_exec_request *pRequest
);

typedef struct {
    void *pCtx;
    xllm_tool_execute_fn pfnExecute;
} xllm_tool_executor;

typedef struct {
    void *pCtx;
    xllm_tool_execute_async_fn pfnExecute;
} xllm_tool_executor_async;

typedef struct {
    const char *sInitialProfileId;
    const char *sSystemPrompt;
    xllm_call_options tDefaultCallOptions;
    xvalue tVendorExtra;
} xllm_create_options;

typedef enum {
    XLLM_COMPACT_TRUNCATE = 0,
    XLLM_COMPACT_SUMMARIZE,
    XLLM_COMPACT_CUSTOM
} xllm_compact_strategy;

typedef enum {
    XLLM_COMPACT_TO_FIT_CURRENT_MODEL = 0,
    XLLM_COMPACT_TO_TARGET_INPUT_TOKENS,
    XLLM_COMPACT_SUMMARIZE_OLDER_THAN_TURN,
    XLLM_COMPACT_TRUNCATE_ONLY
} xllm_compact_mode;

typedef struct {
    const char *sProfileId;
    const char *sSystemPrompt;
    bool bEnableAutoCompact;
    double fCompactTriggerRatio;
    uint32 uCompactTriggerTurns;
    uint32 uReserveOutputTokens;
    uint32 uKeepRecentTurns;
    bool bKeepActiveToolChain;
    xllm_compact_strategy eCompactStrategy;
    const char *sSummarizerProfileId;
    xvalue tVendorExtra;
} xllm_session_options;

typedef struct {
    xllm_compact_mode eMode;
    xllm_compact_strategy eStrategy;
    uint32 uTargetInputTokens;
    uint32 uOlderThanTurn;
    xvalue tVendorExtra;
} xllm_compact_options;

typedef struct {
    bool bCompacted;
    bool bSummarized;
    uint32 uInputTokensBefore;
    uint32 uInputTokensAfter;
    xvalue tVendorExtra;
} xllm_compact_result;

typedef struct {
    uint32 uInputTokens;
    uint32 uEstimatedOutputReserve;
    bool bEstimated;
    xvalue tVendorExtra;
} xllm_token_count_result;

typedef struct {
    xllm_allocator tAllocator;
    xllm_log_callback pfnLog;
    void *pLogCtx;
    xllm_trace_callback pfnTrace;
    void *pTraceCtx;
    xllm_debug_mode eDebugMode;
    xllm_redact_mode eRedactMode;
    xllm_transport_options tTransportDefaults;
    xvalue tVendorExtra;
} xllm_runtime_options;

typedef int32 (*xllm_adapter_count_tokens_fn)(
    void *pCtx,
    const xllm_profile *pProfile,
    const xllm_request *pRequest,
    xllm_token_count_result *pResult,
    xllm_error *pError
);

typedef int32 (*xllm_adapter_chat_fn)(
    void *pCtx,
    const xllm_profile *pProfile,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse,
    xllm_error *pError
);

typedef struct {
    const char *sName;
    void *pCtx;
    xllm_adapter_count_tokens_fn pfnCountTokens;
    xllm_adapter_chat_fn pfnChat;
    xvalue tVendorExtra;
} xllm_adapter;

XLLM_API const char *xllm_version(void);

XLLM_API void xllm_runtime_options_init(xllm_runtime_options *pOptions);
XLLM_API void xllm_profile_init(xllm_profile *pProfile);
XLLM_API void xllm_request_init(xllm_request *pRequest);
XLLM_API void xllm_request_reset(xllm_request *pRequest);
XLLM_API void xllm_turn_init(xllm_turn *pTurn);
XLLM_API void xllm_turn_reset(xllm_turn *pTurn);
XLLM_API void xllm_call_options_init(xllm_call_options *pOptions);
XLLM_API void xllm_session_options_init(xllm_session_options *pOptions);
XLLM_API void xllm_compact_options_init(xllm_compact_options *pOptions);
XLLM_API void xllm_error_init(xllm_error *pError);

XLLM_API int xllm_runtime_create(const xllm_runtime_options *pOptions, xllm_runtime **ppRuntime);
XLLM_API void xllm_runtime_destroy(xllm_runtime *pRuntime);

XLLM_API int xllm_runtime_set_log_callback(
    xllm_runtime *pRuntime,
    xllm_log_callback pfnLog,
    void *pLogCtx
);

XLLM_API int xllm_runtime_set_trace_callback(
    xllm_runtime *pRuntime,
    xllm_trace_callback pfnTrace,
    void *pTraceCtx
);

XLLM_API int xllm_runtime_set_debug_mode(
    xllm_runtime *pRuntime,
    xllm_debug_mode eMode,
    xllm_redact_mode eRedactMode
);

XLLM_API int xllm_register_adapter(xllm_runtime *pRuntime, const xllm_adapter *pAdapter);
XLLM_API int xllm_register_openai_compat_adapter(xllm_runtime *pRuntime);
XLLM_API int xllm_register_profile(xllm_runtime *pRuntime, const xllm_profile *pProfile);

XLLM_API int xllm_validate_request(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_error *pError
);

XLLM_API int xllm_count_tokens(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    xllm_token_count_result *pResult,
    xllm_error *pError
);

XLLM_API int xllm_chat(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse
);

XLLM_API xfuture *xllm_chat_async_thread(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions
);

XLLM_API xfuture *xllm_chat_async_engine(
    xllm_runtime *pRuntime,
    xnetengine *pEngine,
    uint32 uAffinityKey,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions
);

XLLM_API xfuture *xllm_chat_async_co(
    xllm_runtime *pRuntime,
    xcosched *pSched,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    size_t iStackSize
);

XLLM_API xllm *xllm_create(xllm_runtime *pRuntime, const xllm_create_options *pOptions);
XLLM_API void xllm_destroy(xllm *pLlm);

XLLM_API int xllm_bind_profile(xllm *pLlm, const char *sProfileId);
XLLM_API int xllm_set_system_prompt(xllm *pLlm, const char *sText);
XLLM_API const char *xllm_get_system_prompt(const xllm *pLlm);
XLLM_API int xllm_set_tool_executor(xllm *pLlm, const xllm_tool_executor *pExecutor);
XLLM_API int xllm_set_tool_executor_async(xllm *pLlm, const xllm_tool_executor_async *pExecutor);

XLLM_API int xllm_turn_set_system_prompt(xllm_turn *pTurn, const char *sText);
XLLM_API int xllm_turn_set_system_mode(xllm_turn *pTurn, xllm_system_mode eMode);
XLLM_API int xllm_turn_add_user_text(xllm_turn *pTurn, const char *sText);
XLLM_API int xllm_turn_add_image_file(xllm_turn *pTurn, const char *sPath, const char *sMimeType);
XLLM_API int xllm_turn_add_file(xllm_turn *pTurn, const char *sPath, const char *sMimeType);
XLLM_API int xllm_turn_add_tool(xllm_turn *pTurn, const xllm_tool_def *pTool);

XLLM_API int xllm_send(
    xllm *pLlm,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse
);

XLLM_API xfuture *xllm_send_async_thread(
    xllm *pLlm,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions
);

XLLM_API xfuture *xllm_send_async_engine(
    xllm *pLlm,
    xnetengine *pEngine,
    uint32 uAffinityKey,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions
);

XLLM_API xfuture *xllm_send_async_co(
    xllm *pLlm,
    xcosched *pSched,
    const xllm_turn *pTurn,
    const xllm_call_options *pOptions,
    size_t iStackSize
);

XLLM_API int xllm_session_create(
    xllm_runtime *pRuntime,
    const xllm_session_options *pOptions,
    xllm_session **ppSession
);

XLLM_API void xllm_session_destroy(xllm_session *pSession);
XLLM_API int xllm_session_set_system_prompt(xllm_session *pSession, const char *sText);
XLLM_API int xllm_session_clear_history(xllm_session *pSession);

XLLM_API int xllm_session_compact(
    xllm_session *pSession,
    const xllm_compact_options *pOptions,
    xllm_compact_result *pResult
);

XLLM_API int xllm_session_chat(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse
);

XLLM_API xfuture *xllm_session_chat_async_thread(
    xllm_session *pSession,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions
);

XLLM_API xfuture *xllm_session_chat_async_engine(
    xllm_session *pSession,
    xnetengine *pEngine,
    uint32 uAffinityKey,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions
);

XLLM_API xfuture *xllm_session_chat_async_co(
    xllm_session *pSession,
    xcosched *pSched,
    const xllm_turn_request *pTurn,
    const xllm_call_options *pOptions,
    size_t iStackSize
);

XLLM_API int xllm_session_export_state(
    xllm_session *pSession,
    xllm_session_state **ppState
);

XLLM_API int xllm_session_import_state(
    xllm_runtime *pRuntime,
    const xllm_session_state *pState,
    xllm_session **ppSession
);

XLLM_API void xllm_session_state_free(xllm_session_state *pState);

XLLM_API int xllm_cancel_token_create(xllm_cancel_token **ppToken);
XLLM_API void xllm_cancel_token_destroy(xllm_cancel_token *pToken);
XLLM_API void xllm_cancel_token_cancel(xllm_cancel_token *pToken, const char *sReason);
XLLM_API bool xllm_cancel_token_is_cancelled(const xllm_cancel_token *pToken);

XLLM_API const char *xllm_response_get_text(const xllm_response *pResponse);
XLLM_API size_t xllm_response_get_output_count(const xllm_response *pResponse);
XLLM_API const xllm_output_item *xllm_response_get_output(const xllm_response *pResponse, size_t iIndex);
XLLM_API size_t xllm_response_get_tool_call_count(const xllm_response *pResponse);
XLLM_API const xllm_output_tool_call *xllm_response_get_tool_call(const xllm_response *pResponse, size_t iIndex);
XLLM_API const xvalue *xllm_response_get_json(const xllm_response *pResponse, size_t iOutputIndex, size_t iPartIndex);

XLLM_API void xllm_tool_exec_result_free(xllm_tool_exec_result *pResult);
XLLM_API void xllm_response_free(xllm_response *pResponse);
XLLM_API void xllm_error_reset(xllm_error *pError);
XLLM_API void xllm_error_free(xllm_error *pError);

#ifdef __cplusplus
}
#endif

#if defined(XLLM_IMPLEMENTATION)

/* ===== begin: D:/Git/xllm/src/xllm_all.c ===== */


/* ===== begin: D:/Git/xllm/src/xllm_base/xllm_base.c ===== */


/* ===== begin: D:/Git/xllm/src/xllm_base/xllm_base.h ===== */

#ifndef XLLM_BASE_INTERNAL_H
#define XLLM_BASE_INTERNAL_H

/*
 * 基础子库：
 * - 公共版本信息
 * - 轻量生命周期工具
 * - 共享小工具与默认值
 */

#endif

/* ===== end: D:/Git/xllm/src/xllm_base/xllm_base.h ===== */

#ifndef XLLM_ARRAY_COUNT
#define XLLM_ARRAY_COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))
#endif

struct xllm_runtime {
    xllm_runtime_options tOptions;
    xllm_adapter *pAdapters;
    size_t iAdapterCount;
    size_t iAdapterCapacity;
    xllm_profile *pProfiles;
    size_t iProfileCount;
    size_t iProfileCapacity;
};

struct xllm {
    xllm_runtime *pRuntime;
    char *sProfileId;
    char *sSystemPrompt;
    xllm_call_options tDefaultCallOptions;
    bool bHasToolExecutor;
    xllm_tool_executor tToolExecutor;
    bool bHasToolExecutorAsync;
    xllm_tool_executor_async tToolExecutorAsync;
};

struct xllm_session {
    xllm_runtime *pRuntime;
    char *sProfileId;
    char *sSystemPrompt;
    xllm_session_options tOptions;
};

struct xllm_cancel_token {
    xmutex pMutex;
    bool bCancelled;
    char *sReason;
};

struct xllm_session_state {
    char *sProfileId;
    char *sSystemPrompt;
    xvalue tVendorExtra;
};

typedef struct {
    xllm_runtime *pRuntime;
    xllm_request tRequest;
    xllm_call_options tOptions;
    bool bHasOptions;
} xllm_async_chat_task;

static char *xllm__dup_cstr(const char *sText)
{
    size_t iSize;
    char *sCopy;

    if ( !sText ) {
        return NULL;
    }

    iSize = strlen(sText);
    sCopy = (char *)xrtCalloc(iSize + 1, sizeof(char));
    if ( !sCopy ) {
        return NULL;
    }

    memcpy(sCopy, sText, iSize);
    sCopy[iSize] = '\0';
    return sCopy;
}

static void xllm__free_cstr(char **psText)
{
    if ( psText && *psText ) {
        xrtFree(*psText);
        *psText = NULL;
    }
}

static void xllm__xvalue_addref(xvalue tValue)
{
    if ( tValue ) {
        xvoAddRef(tValue);
    }
}

static void xllm__xvalue_release(xvalue *ptValue)
{
    if ( ptValue && *ptValue ) {
        xvoUnref(*ptValue);
        *ptValue = NULL;
    }
}

static void xllm__error_set(xllm_error *pError, xllm_error_code eCode, const char *sMessage)
{
    if ( !pError ) {
        return;
    }

    xllm_error_reset(pError);
    pError->eCode = eCode;
    pError->iStatus = (int32)eCode;
    pError->sMessage = xllm__dup_cstr(sMessage ? sMessage : "xllm error");
}

static int xllm__append_buffer(void **ppBuffer, size_t iItemSize, size_t *piCount, size_t *piCapacity, const void *pItem)
{
    void *pNewBuffer;
    size_t iNewCapacity;
    size_t iOffset;

    if ( !ppBuffer || !piCount || !piCapacity || !pItem || iItemSize == 0 ) {
        return XRT_NET_ERROR;
    }

    if ( *piCount >= *piCapacity ) {
        iNewCapacity = (*piCapacity == 0) ? 4 : ((*piCapacity < 8) ? (*piCapacity * 2) : (*piCapacity + (*piCapacity / 2)));
        pNewBuffer = xrtRealloc(*ppBuffer, iNewCapacity * iItemSize);
        if ( !pNewBuffer ) {
            return XRT_NET_ERROR;
        }
        *ppBuffer = pNewBuffer;
        *piCapacity = iNewCapacity;
    }

    iOffset = (*piCount) * iItemSize;
    memcpy(((uint8 *)*ppBuffer) + iOffset, pItem, iItemSize);
    ++(*piCount);
    return XRT_NET_OK;
}

static void xllm__content_part_free(xllm_content_part *pPart)
{
    if ( !pPart ) {
        return;
    }

    switch ( pPart->eKind ) {
        case XLLM_PART_TEXT:
        case XLLM_PART_IMAGE:
        case XLLM_PART_FILE:
        case XLLM_PART_AUDIO:
        case XLLM_PART_VIDEO:
            xllm__free_cstr((char **)&pPart->as.tSource.sMimeType);
            xllm__free_cstr((char **)&pPart->as.tSource.sName);
            switch ( pPart->as.tSource.eKind ) {
                case XLLM_SOURCE_INLINE_TEXT:
                    xllm__free_cstr((char **)&pPart->as.tSource.as.sText);
                    break;
                case XLLM_SOURCE_INLINE_BYTES:
                    if ( pPart->as.tSource.as.tBytes.pData ) {
                        xrtFree((void *)pPart->as.tSource.as.tBytes.pData);
                    }
                    pPart->as.tSource.as.tBytes.pData = NULL;
                    pPart->as.tSource.as.tBytes.iSize = 0;
                    break;
                case XLLM_SOURCE_URL:
                    xllm__free_cstr((char **)&pPart->as.tSource.as.sUrl);
                    break;
                case XLLM_SOURCE_PROVIDER_FILE_ID:
                    xllm__free_cstr((char **)&pPart->as.tSource.as.sFileId);
                    break;
                default:
                    break;
            }
            break;
        case XLLM_PART_JSON:
            xllm__xvalue_release(&pPart->as.tJsonValue);
            break;
        default:
            break;
    }

    xllm__xvalue_release(&pPart->tVendorExtra);
    memset(pPart, 0, sizeof(*pPart));
}

static int xllm__content_part_clone(xllm_content_part *pOut, const xllm_content_part *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->eKind = pIn->eKind;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);

    if ( pIn->eKind == XLLM_PART_JSON ) {
        pOut->as.tJsonValue = pIn->as.tJsonValue;
        xllm__xvalue_addref(pOut->as.tJsonValue);
        return XRT_NET_OK;
    }

    pOut->as.tSource.eKind = pIn->as.tSource.eKind;
    pOut->as.tSource.sMimeType = xllm__dup_cstr(pIn->as.tSource.sMimeType);
    pOut->as.tSource.sName = xllm__dup_cstr(pIn->as.tSource.sName);

    switch ( pIn->as.tSource.eKind ) {
        case XLLM_SOURCE_INLINE_TEXT:
            pOut->as.tSource.as.sText = xllm__dup_cstr(pIn->as.tSource.as.sText);
            break;
        case XLLM_SOURCE_INLINE_BYTES:
            if ( pIn->as.tSource.as.tBytes.pData && pIn->as.tSource.as.tBytes.iSize > 0 ) {
                void *pData = xrtCalloc(1, pIn->as.tSource.as.tBytes.iSize);
                if ( !pData ) {
                    xllm__content_part_free(pOut);
                    return XRT_NET_ERROR;
                }
                memcpy(pData, pIn->as.tSource.as.tBytes.pData, pIn->as.tSource.as.tBytes.iSize);
                pOut->as.tSource.as.tBytes.pData = pData;
                pOut->as.tSource.as.tBytes.iSize = pIn->as.tSource.as.tBytes.iSize;
            }
            break;
        case XLLM_SOURCE_URL:
            pOut->as.tSource.as.sUrl = xllm__dup_cstr(pIn->as.tSource.as.sUrl);
            break;
        case XLLM_SOURCE_PROVIDER_FILE_ID:
            pOut->as.tSource.as.sFileId = xllm__dup_cstr(pIn->as.tSource.as.sFileId);
            break;
        default:
            break;
    }

    return XRT_NET_OK;
}

static void xllm__tool_call_free(xllm_tool_call *pCall)
{
    if ( !pCall ) {
        return;
    }

    xllm__free_cstr((char **)&pCall->sCallId);
    xllm__free_cstr((char **)&pCall->sToolId);
    xllm__free_cstr((char **)&pCall->sToolName);
    xllm__free_cstr((char **)&pCall->sArgumentsJson);
    xllm__xvalue_release(&pCall->tContinuation);
    xllm__xvalue_release(&pCall->tVendorExtra);
    memset(pCall, 0, sizeof(*pCall));
}

static int xllm__tool_call_clone(xllm_tool_call *pOut, const xllm_tool_call *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->sCallId = xllm__dup_cstr(pIn->sCallId);
    pOut->sToolId = xllm__dup_cstr(pIn->sToolId);
    pOut->sToolName = xllm__dup_cstr(pIn->sToolName);
    pOut->sArgumentsJson = xllm__dup_cstr(pIn->sArgumentsJson);
    pOut->tContinuation = pIn->tContinuation;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tContinuation);
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__message_free(xllm_message *pMessage)
{
    size_t i;

    if ( !pMessage ) {
        return;
    }

    xllm__free_cstr((char **)&pMessage->sToolCallId);
    xllm__free_cstr((char **)&pMessage->sToolName);

    for ( i = 0; i < pMessage->iPartCount; ++i ) {
        xllm__content_part_free(&pMessage->pParts[i]);
    }
    if ( pMessage->pParts ) {
        xrtFree(pMessage->pParts);
    }

    for ( i = 0; i < pMessage->iToolCallCount; ++i ) {
        xllm__tool_call_free(&pMessage->pToolCalls[i]);
    }
    if ( pMessage->pToolCalls ) {
        xrtFree(pMessage->pToolCalls);
    }

    xllm__xvalue_release(&pMessage->tVendorExtra);
    memset(pMessage, 0, sizeof(*pMessage));
}

static int xllm__message_clone(xllm_message *pOut, const xllm_message *pIn)
{
    size_t i;

    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->eRole = pIn->eRole;
    pOut->sToolCallId = xllm__dup_cstr(pIn->sToolCallId);
    pOut->sToolName = xllm__dup_cstr(pIn->sToolName);
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);

    if ( pIn->iPartCount > 0 ) {
        pOut->pParts = (xllm_content_part *)xrtCalloc(pIn->iPartCount, sizeof(xllm_content_part));
        if ( !pOut->pParts ) {
            xllm__message_free(pOut);
            return XRT_NET_ERROR;
        }
        pOut->iPartCount = pIn->iPartCount;
        for ( i = 0; i < pIn->iPartCount; ++i ) {
            if ( xllm__content_part_clone(&pOut->pParts[i], &pIn->pParts[i]) != XRT_NET_OK ) {
                xllm__message_free(pOut);
                return XRT_NET_ERROR;
            }
        }
    }

    if ( pIn->iToolCallCount > 0 ) {
        pOut->pToolCalls = (xllm_tool_call *)xrtCalloc(pIn->iToolCallCount, sizeof(xllm_tool_call));
        if ( !pOut->pToolCalls ) {
            xllm__message_free(pOut);
            return XRT_NET_ERROR;
        }
        pOut->iToolCallCount = pIn->iToolCallCount;
        for ( i = 0; i < pIn->iToolCallCount; ++i ) {
            if ( xllm__tool_call_clone(&pOut->pToolCalls[i], &pIn->pToolCalls[i]) != XRT_NET_OK ) {
                xllm__message_free(pOut);
                return XRT_NET_ERROR;
            }
        }
    }

    return XRT_NET_OK;
}

static void xllm__message_array_free(xllm_message *pMessages, size_t iMessageCount)
{
    size_t i;

    if ( !pMessages ) {
        return;
    }

    for ( i = 0; i < iMessageCount; ++i ) {
        xllm__message_free(&pMessages[i]);
    }
    xrtFree(pMessages);
}

static int xllm__message_array_clone(xllm_message **ppOut, size_t *piOutCount, const xllm_message *pIn, size_t iInCount)
{
    xllm_message *pMessages;
    size_t i;

    if ( !ppOut || !piOutCount ) {
        return XRT_NET_ERROR;
    }

    *ppOut = NULL;
    *piOutCount = 0;

    if ( !pIn || iInCount == 0 ) {
        return XRT_NET_OK;
    }

    pMessages = (xllm_message *)xrtCalloc(iInCount, sizeof(xllm_message));
    if ( !pMessages ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iInCount; ++i ) {
        if ( xllm__message_clone(&pMessages[i], &pIn[i]) != XRT_NET_OK ) {
            xllm__message_array_free(pMessages, iInCount);
            return XRT_NET_ERROR;
        }
    }

    *ppOut = pMessages;
    *piOutCount = iInCount;
    return XRT_NET_OK;
}

static void xllm__context_block_free(xllm_context_block *pBlock)
{
    if ( !pBlock ) {
        return;
    }

    xllm__message_array_free(pBlock->pMessages, pBlock->iMessageCount);
    xllm__xvalue_release(&pBlock->tVendorExtra);
    memset(pBlock, 0, sizeof(*pBlock));
}

static int xllm__context_block_clone(xllm_context_block *pOut, const xllm_context_block *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->eKind = pIn->eKind;
    pOut->iPriority = pIn->iPriority;
    pOut->bPinned = pIn->bPinned;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);

    if ( xllm__message_array_clone(&pOut->pMessages, &pOut->iMessageCount, pIn->pMessages, pIn->iMessageCount) != XRT_NET_OK ) {
        xllm__context_block_free(pOut);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static void xllm__context_block_array_free(xllm_context_block *pBlocks, size_t iBlockCount)
{
    size_t i;

    if ( !pBlocks ) {
        return;
    }

    for ( i = 0; i < iBlockCount; ++i ) {
        xllm__context_block_free(&pBlocks[i]);
    }
    xrtFree(pBlocks);
}

static int xllm__context_block_array_clone(xllm_context_block **ppOut, size_t *piOutCount, const xllm_context_block *pIn, size_t iInCount)
{
    xllm_context_block *pBlocks;
    size_t i;

    if ( !ppOut || !piOutCount ) {
        return XRT_NET_ERROR;
    }

    *ppOut = NULL;
    *piOutCount = 0;

    if ( !pIn || iInCount == 0 ) {
        return XRT_NET_OK;
    }

    pBlocks = (xllm_context_block *)xrtCalloc(iInCount, sizeof(xllm_context_block));
    if ( !pBlocks ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iInCount; ++i ) {
        if ( xllm__context_block_clone(&pBlocks[i], &pIn[i]) != XRT_NET_OK ) {
            xllm__context_block_array_free(pBlocks, iInCount);
            return XRT_NET_ERROR;
        }
    }

    *ppOut = pBlocks;
    *piOutCount = iInCount;
    return XRT_NET_OK;
}

static void xllm__tool_def_free(xllm_tool_def *pTool)
{
    if ( !pTool ) {
        return;
    }

    xllm__free_cstr((char **)&pTool->sToolId);
    xllm__free_cstr((char **)&pTool->sWireName);
    xllm__free_cstr((char **)&pTool->sDescription);
    xllm__xvalue_release(&pTool->tInputSchema);
    xllm__xvalue_release(&pTool->tVendorExtra);
    memset(pTool, 0, sizeof(*pTool));
}

static int xllm__tool_def_clone(xllm_tool_def *pOut, const xllm_tool_def *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->sToolId = xllm__dup_cstr(pIn->sToolId);
    pOut->sWireName = xllm__dup_cstr(pIn->sWireName);
    pOut->sDescription = xllm__dup_cstr(pIn->sDescription);
    pOut->eKind = pIn->eKind;
    pOut->tInputSchema = pIn->tInputSchema;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tInputSchema);
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__tool_def_array_free(xllm_tool_def *pTools, size_t iToolCount)
{
    size_t i;

    if ( !pTools ) {
        return;
    }

    for ( i = 0; i < iToolCount; ++i ) {
        xllm__tool_def_free(&pTools[i]);
    }
    xrtFree(pTools);
}

static int xllm__tool_def_array_clone(xllm_tool_def **ppOut, size_t *piOutCount, const xllm_tool_def *pIn, size_t iInCount)
{
    xllm_tool_def *pTools;
    size_t i;

    if ( !ppOut || !piOutCount ) {
        return XRT_NET_ERROR;
    }

    *ppOut = NULL;
    *piOutCount = 0;

    if ( !pIn || iInCount == 0 ) {
        return XRT_NET_OK;
    }

    pTools = (xllm_tool_def *)xrtCalloc(iInCount, sizeof(xllm_tool_def));
    if ( !pTools ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iInCount; ++i ) {
        if ( xllm__tool_def_clone(&pTools[i], &pIn[i]) != XRT_NET_OK ) {
            xllm__tool_def_array_free(pTools, iInCount);
            return XRT_NET_ERROR;
        }
    }

    *ppOut = pTools;
    *piOutCount = iInCount;
    return XRT_NET_OK;
}

static void xllm__generation_params_reset(xllm_generation_params *pParams)
{
    if ( !pParams ) {
        return;
    }
    if ( pParams->psStop ) {
        size_t i;
        for ( i = 0; i < pParams->iStopCount; ++i ) {
            xllm__free_cstr((char **)&pParams->psStop[i]);
        }
        xrtFree((void *)pParams->psStop);
    }
    memset(pParams, 0, sizeof(*pParams));
}

static int xllm__generation_params_clone(xllm_generation_params *pOut, const xllm_generation_params *pIn)
{
    size_t i;

    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    *pOut = *pIn;

    if ( pIn->iStopCount > 0 ) {
        char **psStop = (char **)xrtCalloc(pIn->iStopCount, sizeof(char *));
        if ( !psStop ) {
            memset(pOut, 0, sizeof(*pOut));
            return XRT_NET_ERROR;
        }
        for ( i = 0; i < pIn->iStopCount; ++i ) {
            psStop[i] = xllm__dup_cstr(pIn->psStop[i]);
        }
        pOut->psStop = (const char **)psStop;
    }

    return XRT_NET_OK;
}

static void xllm__reasoning_options_reset(xllm_reasoning_options *pReasoning)
{
    if ( !pReasoning ) {
        return;
    }
    xllm__xvalue_release(&pReasoning->tVendorExtra);
    memset(pReasoning, 0, sizeof(*pReasoning));
}

static int xllm__reasoning_options_clone(xllm_reasoning_options *pOut, const xllm_reasoning_options *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }
    *pOut = *pIn;
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__response_format_reset(xllm_response_format *pFormat)
{
    if ( !pFormat ) {
        return;
    }
    xllm__free_cstr((char **)&pFormat->sSchemaName);
    xllm__xvalue_release(&pFormat->tJsonSchema);
    xllm__xvalue_release(&pFormat->tVendorExtra);
    memset(pFormat, 0, sizeof(*pFormat));
}

static int xllm__response_format_clone(xllm_response_format *pOut, const xllm_response_format *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }
    memset(pOut, 0, sizeof(*pOut));
    pOut->eKind = pIn->eKind;
    pOut->sSchemaName = xllm__dup_cstr(pIn->sSchemaName);
    pOut->tJsonSchema = pIn->tJsonSchema;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tJsonSchema);
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__request_release(xllm_request *pRequest)
{
    if ( !pRequest ) {
        return;
    }

    xllm__free_cstr((char **)&pRequest->sProfileId);
    xllm__message_array_free(pRequest->pMessages, pRequest->iMessageCount);
    xllm__context_block_array_free(pRequest->pContextBlocks, pRequest->iContextBlockCount);
    xllm__tool_def_array_free(pRequest->pTools, pRequest->iToolCount);
    xllm__generation_params_reset(&pRequest->tGeneration);
    xllm__response_format_reset(&pRequest->tResponseFormat);
    xllm__reasoning_options_reset(&pRequest->tReasoning);
    xllm__xvalue_release(&pRequest->tVendorExtra);
    memset(pRequest, 0, sizeof(*pRequest));
}

static int xllm__request_clone(xllm_request *pOut, const xllm_request *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->sProfileId = xllm__dup_cstr(pIn->sProfileId);
    pOut->eSlot = pIn->eSlot;
    pOut->tToolPolicy = pIn->tToolPolicy;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);

    if ( xllm__message_array_clone(&pOut->pMessages, &pOut->iMessageCount, pIn->pMessages, pIn->iMessageCount) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__context_block_array_clone(&pOut->pContextBlocks, &pOut->iContextBlockCount, pIn->pContextBlocks, pIn->iContextBlockCount) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__tool_def_array_clone(&pOut->pTools, &pOut->iToolCount, pIn->pTools, pIn->iToolCount) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__generation_params_clone(&pOut->tGeneration, &pIn->tGeneration) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__response_format_clone(&pOut->tResponseFormat, &pIn->tResponseFormat) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__reasoning_options_clone(&pOut->tReasoning, &pIn->tReasoning) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static void xllm__turn_release(xllm_turn *pTurn)
{
    if ( !pTurn ) {
        return;
    }

    xllm__free_cstr((char **)&pTurn->sSystemPrompt);
    xllm__message_array_free(pTurn->pMessages, pTurn->iMessageCount);
    xllm__context_block_array_free(pTurn->pContextBlocks, pTurn->iContextBlockCount);
    xllm__tool_def_array_free(pTurn->pTools, pTurn->iToolCount);
    xllm__generation_params_reset(&pTurn->tGeneration);
    xllm__response_format_reset(&pTurn->tResponseFormat);
    xllm__reasoning_options_reset(&pTurn->tReasoning);
    xllm__xvalue_release(&pTurn->tVendorExtra);
    memset(pTurn, 0, sizeof(*pTurn));
}

static void xllm__tool_exec_result_release(xllm_tool_exec_result *pResult)
{
    if ( !pResult ) {
        return;
    }

    if ( pResult->pParts ) {
        size_t i;
        for ( i = 0; i < pResult->iPartCount; ++i ) {
            xllm__content_part_free(&pResult->pParts[i]);
        }
        xrtFree(pResult->pParts);
    }
    xllm__xvalue_release(&pResult->tVendorExtra);
    memset(pResult, 0, sizeof(*pResult));
}

static const xllm_profile *xllm__runtime_find_profile(const xllm_runtime *pRuntime, const char *sProfileId)
{
    size_t i;

    if ( !pRuntime || !sProfileId ) {
        return NULL;
    }

    for ( i = 0; i < pRuntime->iProfileCount; ++i ) {
        if ( pRuntime->pProfiles[i].sId && strcmp(pRuntime->pProfiles[i].sId, sProfileId) == 0 ) {
            return &pRuntime->pProfiles[i];
        }
    }

    return NULL;
}

static const xllm_adapter *xllm__runtime_find_adapter(const xllm_runtime *pRuntime, const char *sAdapterName)
{
    size_t i;

    if ( !pRuntime || !sAdapterName ) {
        return NULL;
    }

    for ( i = 0; i < pRuntime->iAdapterCount; ++i ) {
        if ( pRuntime->pAdapters[i].sName && strcmp(pRuntime->pAdapters[i].sName, sAdapterName) == 0 ) {
            return &pRuntime->pAdapters[i];
        }
    }

    return NULL;
}

static int xllm__build_request_from_turn(
    xllm_request *pOut,
    const char *sProfileId,
    const char *sDefaultSystemPrompt,
    const xllm_turn *pTurn
)
{
    xllm_message *pMessages;
    size_t iPrefixCount;
    size_t iTotalCount;
    size_t iWrite;

    if ( !pOut || !sProfileId || !pTurn ) {
        return XRT_NET_ERROR;
    }

    xllm_request_init(pOut);
    pOut->sProfileId = xllm__dup_cstr(sProfileId);
    pOut->eSlot = pTurn->eSlot;
    pOut->tToolPolicy = pTurn->tToolPolicy;
    pOut->tVendorExtra = pTurn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);

    if ( xllm__context_block_array_clone(&pOut->pContextBlocks, &pOut->iContextBlockCount, pTurn->pContextBlocks, pTurn->iContextBlockCount) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__tool_def_array_clone(&pOut->pTools, &pOut->iToolCount, pTurn->pTools, pTurn->iToolCount) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__generation_params_clone(&pOut->tGeneration, &pTurn->tGeneration) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__response_format_clone(&pOut->tResponseFormat, &pTurn->tResponseFormat) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }
    if ( xllm__reasoning_options_clone(&pOut->tReasoning, &pTurn->tReasoning) != XRT_NET_OK ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }

    iPrefixCount = 0;
    if ( sDefaultSystemPrompt && sDefaultSystemPrompt[0] &&
         (pTurn->eSystemMode == XLLM_SYSTEM_INHERIT || pTurn->eSystemMode == XLLM_SYSTEM_APPEND) ) {
        ++iPrefixCount;
    }
    if ( pTurn->sSystemPrompt && pTurn->sSystemPrompt[0] &&
         pTurn->eSystemMode != XLLM_SYSTEM_INHERIT ) {
        ++iPrefixCount;
    }

    iTotalCount = iPrefixCount + pTurn->iMessageCount;
    if ( iTotalCount == 0 ) {
        return XRT_NET_OK;
    }

    pMessages = (xllm_message *)xrtCalloc(iTotalCount, sizeof(xllm_message));
    if ( !pMessages ) {
        xllm__request_release(pOut);
        return XRT_NET_ERROR;
    }

    pOut->pMessages = pMessages;
    pOut->iMessageCount = iTotalCount;
    iWrite = 0;

    if ( sDefaultSystemPrompt && sDefaultSystemPrompt[0] &&
         (pTurn->eSystemMode == XLLM_SYSTEM_INHERIT || pTurn->eSystemMode == XLLM_SYSTEM_APPEND) ) {
        pMessages[iWrite].eRole = XLLM_ROLE_SYSTEM;
        pMessages[iWrite].pParts = (xllm_content_part *)xrtCalloc(1, sizeof(xllm_content_part));
        if ( !pMessages[iWrite].pParts ) {
            xllm__request_release(pOut);
            return XRT_NET_ERROR;
        }
        pMessages[iWrite].iPartCount = 1;
        pMessages[iWrite].pParts[0].eKind = XLLM_PART_TEXT;
        pMessages[iWrite].pParts[0].as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
        pMessages[iWrite].pParts[0].as.tSource.as.sText = xllm__dup_cstr(sDefaultSystemPrompt);
        ++iWrite;
    }

    if ( pTurn->sSystemPrompt && pTurn->sSystemPrompt[0] &&
         pTurn->eSystemMode != XLLM_SYSTEM_INHERIT ) {
        pMessages[iWrite].eRole = XLLM_ROLE_SYSTEM;
        pMessages[iWrite].pParts = (xllm_content_part *)xrtCalloc(1, sizeof(xllm_content_part));
        if ( !pMessages[iWrite].pParts ) {
            xllm__request_release(pOut);
            return XRT_NET_ERROR;
        }
        pMessages[iWrite].iPartCount = 1;
        pMessages[iWrite].pParts[0].eKind = XLLM_PART_TEXT;
        pMessages[iWrite].pParts[0].as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
        pMessages[iWrite].pParts[0].as.tSource.as.sText = xllm__dup_cstr(pTurn->sSystemPrompt);
        ++iWrite;
    }

    while ( iWrite < iTotalCount ) {
        size_t iSourceIndex = iWrite - iPrefixCount;
        if ( xllm__message_clone(&pMessages[iWrite], &pTurn->pMessages[iSourceIndex]) != XRT_NET_OK ) {
            xllm__request_release(pOut);
            return XRT_NET_ERROR;
        }
        ++iWrite;
    }

    return XRT_NET_OK;
}

static int xllm__async_future_result_error(xfuture_result *pOut, int32 iStatus, const char *sError)
{
    if ( !pOut ) {
        return iStatus;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->iStatus = iStatus;
    pOut->sError = (str)xllm__dup_cstr(sError ? sError : "xllm async error");
    pOut->iFlags = XFUTURE_RESULT_F_OWN_ERROR;
    return iStatus;
}

XLLM_API const char *xllm_version(void)
{
    return "0.1.0";
}

XLLM_API void xllm_runtime_options_init(xllm_runtime_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }
    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eDebugMode = XLLM_DEBUG_NONE;
    pOptions->eRedactMode = XLLM_REDACT_DEFAULT;
}

XLLM_API void xllm_profile_init(xllm_profile *pProfile)
{
    if ( !pProfile ) {
        return;
    }
    memset(pProfile, 0, sizeof(*pProfile));
    pProfile->tAuth.eKind = XLLM_AUTH_NONE;
    pProfile->tModels.tText.eCapMode = XLLM_CAP_MODE_AUTO;
    pProfile->tModels.tMultimodal.eCapMode = XLLM_CAP_MODE_AUTO;
}

XLLM_API void xllm_request_init(xllm_request *pRequest)
{
    if ( !pRequest ) {
        return;
    }
    memset(pRequest, 0, sizeof(*pRequest));
    pRequest->eSlot = XLLM_SLOT_AUTO;
    pRequest->tToolPolicy.eMode = XLLM_TOOL_CHOICE_AUTO;
    pRequest->tResponseFormat.eKind = XLLM_RESPONSE_TEXT;
    pRequest->tReasoning.eLevel = XLLM_REASONING_DEFAULT;
}

XLLM_API void xllm_request_reset(xllm_request *pRequest)
{
    xllm__request_release(pRequest);
    xllm_request_init(pRequest);
}

XLLM_API void xllm_turn_init(xllm_turn *pTurn)
{
    if ( !pTurn ) {
        return;
    }
    memset(pTurn, 0, sizeof(*pTurn));
    pTurn->eSlot = XLLM_SLOT_AUTO;
    pTurn->eSystemMode = XLLM_SYSTEM_INHERIT;
    pTurn->tToolPolicy.eMode = XLLM_TOOL_CHOICE_AUTO;
    pTurn->tResponseFormat.eKind = XLLM_RESPONSE_TEXT;
    pTurn->tReasoning.eLevel = XLLM_REASONING_DEFAULT;
}

XLLM_API void xllm_turn_reset(xllm_turn *pTurn)
{
    xllm__turn_release(pTurn);
    xllm_turn_init(pTurn);
}

XLLM_API void xllm_call_options_init(xllm_call_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }
    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eStreamMode = XLLM_STREAM_AUTO;
    pOptions->eArtifactPolicy = XLLM_ARTIFACT_INLINE_SMALL;
    pOptions->eLocalFilePolicy = XLLM_LOCAL_FILE_AUTO;
}

XLLM_API void xllm_session_options_init(xllm_session_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }
    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->bEnableAutoCompact = true;
    pOptions->fCompactTriggerRatio = 0.85;
    pOptions->uCompactTriggerTurns = 16;
    pOptions->uKeepRecentTurns = 8;
    pOptions->bKeepActiveToolChain = true;
    pOptions->eCompactStrategy = XLLM_COMPACT_SUMMARIZE;
}

XLLM_API void xllm_compact_options_init(xllm_compact_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }
    memset(pOptions, 0, sizeof(*pOptions));
    pOptions->eMode = XLLM_COMPACT_TO_FIT_CURRENT_MODEL;
    pOptions->eStrategy = XLLM_COMPACT_SUMMARIZE;
}

XLLM_API void xllm_error_init(xllm_error *pError)
{
    if ( !pError ) {
        return;
    }
    memset(pError, 0, sizeof(*pError));
    pError->eCode = XLLM_ERROR_NONE;
}

XLLM_API void xllm_error_reset(xllm_error *pError)
{
    if ( !pError ) {
        return;
    }
    xllm__free_cstr((char **)&pError->sMessage);
    xllm__free_cstr((char **)&pError->sProviderCode);
    xllm__free_cstr((char **)&pError->sProviderMessage);
    xllm__free_cstr((char **)&pError->sRequestId);
    xllm__free_cstr((char **)&pError->sSelectedModel);
    xllm__free_cstr((char **)&pError->sMimeType);
    xllm__xvalue_release(&pError->tVendorExtra);
    memset(pError, 0, sizeof(*pError));
    pError->eCode = XLLM_ERROR_NONE;
}

XLLM_API void xllm_error_free(xllm_error *pError)
{
    xllm_error_reset(pError);
}

XLLM_API void xllm_tool_exec_result_free(xllm_tool_exec_result *pResult)
{
    xllm__tool_exec_result_release(pResult);
}

XLLM_API int xllm_cancel_token_create(xllm_cancel_token **ppToken)
{
    xllm_cancel_token *pToken;

    if ( !ppToken ) {
        return XRT_NET_ERROR;
    }

    *ppToken = NULL;
    pToken = (xllm_cancel_token *)xrtCalloc(1, sizeof(*pToken));
    if ( !pToken ) {
        return XRT_NET_ERROR;
    }

    pToken->pMutex = xrtMutexCreate();
    if ( !pToken->pMutex ) {
        xrtFree(pToken);
        return XRT_NET_ERROR;
    }

    *ppToken = pToken;
    return XRT_NET_OK;
}

XLLM_API void xllm_cancel_token_destroy(xllm_cancel_token *pToken)
{
    if ( !pToken ) {
        return;
    }

    xllm__free_cstr(&pToken->sReason);
    if ( pToken->pMutex ) {
        xrtMutexDestroy(pToken->pMutex);
    }
    xrtFree(pToken);
}

XLLM_API void xllm_cancel_token_cancel(xllm_cancel_token *pToken, const char *sReason)
{
    char *sCopy = NULL;

    if ( !pToken ) {
        return;
    }

    if ( sReason ) {
        sCopy = xllm__dup_cstr(sReason);
    }

    if ( pToken->pMutex ) {
        xrtMutexLock(pToken->pMutex);
    }
    pToken->bCancelled = true;
    xllm__free_cstr(&pToken->sReason);
    pToken->sReason = sCopy;
    if ( pToken->pMutex ) {
        xrtMutexUnlock(pToken->pMutex);
    }
}

XLLM_API bool xllm_cancel_token_is_cancelled(const xllm_cancel_token *pToken)
{
    bool bCancelled;

    if ( !pToken ) {
        return false;
    }

    if ( pToken->pMutex ) {
        xrtMutexLock(pToken->pMutex);
    }
    bCancelled = pToken->bCancelled;
    if ( pToken->pMutex ) {
        xrtMutexUnlock(pToken->pMutex);
    }

    return bCancelled;
}

/* ===== end: D:/Git/xllm/src/xllm_base/xllm_base.c ===== */

/* ===== begin: D:/Git/xllm/src/xllm_runtime/xllm_runtime.c ===== */


/* ===== begin: D:/Git/xllm/src/xllm_runtime/xllm_runtime.h ===== */

#ifndef XLLM_RUNTIME_INTERNAL_H
#define XLLM_RUNTIME_INTERNAL_H

/*
 * runtime 子库：
 * - runtime 对象
 * - profile 注册
 * - adapter 注册
 * - hooks 管理
 */

#endif

/* ===== end: D:/Git/xllm/src/xllm_runtime/xllm_runtime.h ===== */

static void *xllm__default_malloc(void *pCtx, size_t iSize)
{
    (void)pCtx;
    return xrtCalloc(1, iSize);
}

static void *xllm__default_realloc(void *pCtx, void *pPtr, size_t iSize)
{
    (void)pCtx;
    return xrtRealloc(pPtr, iSize);
}

static void xllm__default_free(void *pCtx, void *pPtr)
{
    (void)pCtx;
    xrtFree(pPtr);
}

static int xllm__string_array_clone(const char ***ppsOut, size_t *piOutCount, const char **psIn, size_t iInCount)
{
    char **psCopy;
    size_t i;

    if ( !ppsOut || !piOutCount ) {
        return XRT_NET_ERROR;
    }

    *ppsOut = NULL;
    *piOutCount = 0;
    if ( !psIn || iInCount == 0 ) {
        return XRT_NET_OK;
    }

    psCopy = (char **)xrtCalloc(iInCount, sizeof(char *));
    if ( !psCopy ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iInCount; ++i ) {
        psCopy[i] = xllm__dup_cstr(psIn[i]);
        if ( psIn[i] && !psCopy[i] ) {
            size_t j;
            for ( j = 0; j < i; ++j ) {
                xllm__free_cstr(&psCopy[j]);
            }
            xrtFree(psCopy);
            return XRT_NET_ERROR;
        }
    }

    *ppsOut = (const char **)psCopy;
    *piOutCount = iInCount;
    return XRT_NET_OK;
}

static void xllm__string_array_free(const char ***ppsArray, size_t *piCount)
{
    size_t i;
    char **psArray;

    if ( !ppsArray || !*ppsArray ) {
        if ( piCount ) {
            *piCount = 0;
        }
        return;
    }

    psArray = (char **)*ppsArray;
    if ( piCount ) {
        for ( i = 0; i < *piCount; ++i ) {
            xllm__free_cstr(&psArray[i]);
        }
        *piCount = 0;
    }
    xrtFree(psArray);
    *ppsArray = NULL;
}

static int xllm__header_array_clone(xllm_header **ppOut, size_t *piOutCount, const xllm_header *pIn, size_t iInCount)
{
    xllm_header *pHeaders;
    size_t i;

    if ( !ppOut || !piOutCount ) {
        return XRT_NET_ERROR;
    }

    *ppOut = NULL;
    *piOutCount = 0;
    if ( !pIn || iInCount == 0 ) {
        return XRT_NET_OK;
    }

    pHeaders = (xllm_header *)xrtCalloc(iInCount, sizeof(xllm_header));
    if ( !pHeaders ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < iInCount; ++i ) {
        pHeaders[i].sName = xllm__dup_cstr(pIn[i].sName);
        pHeaders[i].sValue = xllm__dup_cstr(pIn[i].sValue);
        if ( (pIn[i].sName && !pHeaders[i].sName) || (pIn[i].sValue && !pHeaders[i].sValue) ) {
            size_t j;
            for ( j = 0; j <= i; ++j ) {
                xllm__free_cstr((char **)&pHeaders[j].sName);
                xllm__free_cstr((char **)&pHeaders[j].sValue);
            }
            xrtFree(pHeaders);
            return XRT_NET_ERROR;
        }
    }

    *ppOut = pHeaders;
    *piOutCount = iInCount;
    return XRT_NET_OK;
}

static void xllm__header_array_free(xllm_header **ppHeaders, size_t *piCount)
{
    size_t i;

    if ( !ppHeaders || !*ppHeaders ) {
        if ( piCount ) {
            *piCount = 0;
        }
        return;
    }

    if ( piCount ) {
        for ( i = 0; i < *piCount; ++i ) {
            xllm__free_cstr((char **)&(*ppHeaders)[i].sName);
            xllm__free_cstr((char **)&(*ppHeaders)[i].sValue);
        }
        *piCount = 0;
    }
    xrtFree(*ppHeaders);
    *ppHeaders = NULL;
}

static int xllm__transport_options_clone(xllm_transport_options *pOut, const xllm_transport_options *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    *pOut = *pIn;
    pOut->sCaBundlePath = xllm__dup_cstr(pIn->sCaBundlePath);
    pOut->sClientCertPath = xllm__dup_cstr(pIn->sClientCertPath);
    pOut->sClientKeyPath = xllm__dup_cstr(pIn->sClientKeyPath);
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__transport_options_reset(xllm_transport_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    xllm__free_cstr((char **)&pOptions->sCaBundlePath);
    xllm__free_cstr((char **)&pOptions->sClientCertPath);
    xllm__free_cstr((char **)&pOptions->sClientKeyPath);
    xllm__xvalue_release(&pOptions->tVendorExtra);
    memset(pOptions, 0, sizeof(*pOptions));
}

static int xllm__provider_options_clone(xllm_provider_options *pOut, const xllm_provider_options *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->sOpenAIOrganizationId = xllm__dup_cstr(pIn->sOpenAIOrganizationId);
    pOut->sOpenAIProjectId = xllm__dup_cstr(pIn->sOpenAIProjectId);
    pOut->sAnthropicApiVersion = xllm__dup_cstr(pIn->sAnthropicApiVersion);
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    if ( xllm__string_array_clone(&pOut->psAnthropicBetaHeaders, &pOut->iAnthropicBetaHeaderCount, pIn->psAnthropicBetaHeaders, pIn->iAnthropicBetaHeaderCount) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static void xllm__provider_options_reset(xllm_provider_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    xllm__free_cstr((char **)&pOptions->sOpenAIOrganizationId);
    xllm__free_cstr((char **)&pOptions->sOpenAIProjectId);
    xllm__free_cstr((char **)&pOptions->sAnthropicApiVersion);
    xllm__string_array_free(&pOptions->psAnthropicBetaHeaders, &pOptions->iAnthropicBetaHeaderCount);
    xllm__xvalue_release(&pOptions->tVendorExtra);
    memset(pOptions, 0, sizeof(*pOptions));
}

static int xllm__model_caps_clone(xllm_model_caps *pOut, const xllm_model_caps *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    *pOut = *pIn;
    pOut->sTokenizerId = xllm__dup_cstr(pIn->sTokenizerId);
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    if ( xllm__string_array_clone(&pOut->psSupportedMimeTypes, &pOut->iSupportedMimeTypeCount, pIn->psSupportedMimeTypes, pIn->iSupportedMimeTypeCount) != XRT_NET_OK ) {
        xllm__xvalue_release(&pOut->tVendorExtra);
        xllm__free_cstr((char **)&pOut->sTokenizerId);
        memset(pOut, 0, sizeof(*pOut));
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static void xllm__model_caps_reset(xllm_model_caps *pCaps)
{
    if ( !pCaps ) {
        return;
    }

    xllm__string_array_free(&pCaps->psSupportedMimeTypes, &pCaps->iSupportedMimeTypeCount);
    xllm__free_cstr((char **)&pCaps->sTokenizerId);
    xllm__xvalue_release(&pCaps->tVendorExtra);
    memset(pCaps, 0, sizeof(*pCaps));
}

static int xllm__model_binding_clone(xllm_model_binding *pOut, const xllm_model_binding *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->sModelId = xllm__dup_cstr(pIn->sModelId);
    pOut->sAliasOf = xllm__dup_cstr(pIn->sAliasOf);
    pOut->eCapMode = pIn->eCapMode;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    if ( xllm__model_caps_clone(&pOut->tCaps, &pIn->tCaps) != XRT_NET_OK ) {
        xllm__free_cstr((char **)&pOut->sModelId);
        xllm__free_cstr((char **)&pOut->sAliasOf);
        xllm__xvalue_release(&pOut->tVendorExtra);
        memset(pOut, 0, sizeof(*pOut));
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static void xllm__model_binding_reset(xllm_model_binding *pBinding)
{
    if ( !pBinding ) {
        return;
    }

    xllm__free_cstr((char **)&pBinding->sModelId);
    xllm__free_cstr((char **)&pBinding->sAliasOf);
    xllm__model_caps_reset(&pBinding->tCaps);
    xllm__xvalue_release(&pBinding->tVendorExtra);
    memset(pBinding, 0, sizeof(*pBinding));
}

static int xllm__profile_defaults_clone(xllm_profile_defaults *pOut, const xllm_profile_defaults *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    if ( xllm__generation_params_clone(&pOut->tGeneration, &pIn->tGeneration) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( xllm__reasoning_options_clone(&pOut->tReasoning, &pIn->tReasoning) != XRT_NET_OK ) {
        xllm__generation_params_reset(&pOut->tGeneration);
        return XRT_NET_ERROR;
    }
    if ( xllm__response_format_clone(&pOut->tResponseFormat, &pIn->tResponseFormat) != XRT_NET_OK ) {
        xllm__generation_params_reset(&pOut->tGeneration);
        xllm__reasoning_options_reset(&pOut->tReasoning);
        return XRT_NET_ERROR;
    }
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__profile_defaults_reset(xllm_profile_defaults *pDefaults)
{
    if ( !pDefaults ) {
        return;
    }

    xllm__generation_params_reset(&pDefaults->tGeneration);
    xllm__reasoning_options_reset(&pDefaults->tReasoning);
    xllm__response_format_reset(&pDefaults->tResponseFormat);
    xllm__xvalue_release(&pDefaults->tVendorExtra);
    memset(pDefaults, 0, sizeof(*pDefaults));
}

static int xllm__profile_clone(xllm_profile *pOut, const xllm_profile *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->sId = xllm__dup_cstr(pIn->sId);
    pOut->sName = xllm__dup_cstr(pIn->sName);
    pOut->sProvider = xllm__dup_cstr(pIn->sProvider);
    pOut->sAdapter = xllm__dup_cstr(pIn->sAdapter);
    pOut->sBaseUrl = xllm__dup_cstr(pIn->sBaseUrl);
    pOut->tAuth.eKind = pIn->tAuth.eKind;
    pOut->tAuth.sSecret = xllm__dup_cstr(pIn->tAuth.sSecret);
    pOut->tAuth.sHeaderName = xllm__dup_cstr(pIn->tAuth.sHeaderName);
    pOut->tAuth.sScheme = xllm__dup_cstr(pIn->tAuth.sScheme);
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);

    if ( xllm__header_array_clone(&pOut->pDefaultHeaders, &pOut->iDefaultHeaderCount, pIn->pDefaultHeaders, pIn->iDefaultHeaderCount) != XRT_NET_OK ||
         xllm__provider_options_clone(&pOut->tProviderOptions, &pIn->tProviderOptions) != XRT_NET_OK ||
         xllm__transport_options_clone(&pOut->tTransport, &pIn->tTransport) != XRT_NET_OK ||
         xllm__model_binding_clone(&pOut->tModels.tText, &pIn->tModels.tText) != XRT_NET_OK ||
         xllm__model_binding_clone(&pOut->tModels.tMultimodal, &pIn->tModels.tMultimodal) != XRT_NET_OK ||
         xllm__profile_defaults_clone(&pOut->tDefaults, &pIn->tDefaults) != XRT_NET_OK ) {
        xllm__header_array_free(&pOut->pDefaultHeaders, &pOut->iDefaultHeaderCount);
        xllm__provider_options_reset(&pOut->tProviderOptions);
        xllm__transport_options_reset(&pOut->tTransport);
        xllm__model_binding_reset(&pOut->tModels.tText);
        xllm__model_binding_reset(&pOut->tModels.tMultimodal);
        xllm__profile_defaults_reset(&pOut->tDefaults);
        xllm__free_cstr((char **)&pOut->sId);
        xllm__free_cstr((char **)&pOut->sName);
        xllm__free_cstr((char **)&pOut->sProvider);
        xllm__free_cstr((char **)&pOut->sAdapter);
        xllm__free_cstr((char **)&pOut->sBaseUrl);
        xllm__free_cstr((char **)&pOut->tAuth.sSecret);
        xllm__free_cstr((char **)&pOut->tAuth.sHeaderName);
        xllm__free_cstr((char **)&pOut->tAuth.sScheme);
        xllm__xvalue_release(&pOut->tVendorExtra);
        memset(pOut, 0, sizeof(*pOut));
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static void xllm__profile_release(xllm_profile *pProfile)
{
    if ( !pProfile ) {
        return;
    }

    xllm__free_cstr((char **)&pProfile->sId);
    xllm__free_cstr((char **)&pProfile->sName);
    xllm__free_cstr((char **)&pProfile->sProvider);
    xllm__free_cstr((char **)&pProfile->sAdapter);
    xllm__free_cstr((char **)&pProfile->sBaseUrl);
    xllm__free_cstr((char **)&pProfile->tAuth.sSecret);
    xllm__free_cstr((char **)&pProfile->tAuth.sHeaderName);
    xllm__free_cstr((char **)&pProfile->tAuth.sScheme);
    xllm__header_array_free(&pProfile->pDefaultHeaders, &pProfile->iDefaultHeaderCount);
    xllm__provider_options_reset(&pProfile->tProviderOptions);
    xllm__transport_options_reset(&pProfile->tTransport);
    xllm__model_binding_reset(&pProfile->tModels.tText);
    xllm__model_binding_reset(&pProfile->tModels.tMultimodal);
    xllm__profile_defaults_reset(&pProfile->tDefaults);
    xllm__xvalue_release(&pProfile->tVendorExtra);
    memset(pProfile, 0, sizeof(*pProfile));
}

static int xllm__adapter_clone(xllm_adapter *pOut, const xllm_adapter *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    pOut->sName = xllm__dup_cstr(pIn->sName);
    pOut->pCtx = pIn->pCtx;
    pOut->pfnCountTokens = pIn->pfnCountTokens;
    pOut->pfnChat = pIn->pfnChat;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    if ( pIn->sName && !pOut->sName ) {
        xllm__xvalue_release(&pOut->tVendorExtra);
        return XRT_NET_ERROR;
    }
    return XRT_NET_OK;
}

static void xllm__adapter_release(xllm_adapter *pAdapter)
{
    if ( !pAdapter ) {
        return;
    }

    xllm__free_cstr((char **)&pAdapter->sName);
    xllm__xvalue_release(&pAdapter->tVendorExtra);
    memset(pAdapter, 0, sizeof(*pAdapter));
}

static int xllm__call_options_clone(xllm_call_options *pOut, const xllm_call_options *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    *pOut = *pIn;
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    return XRT_NET_OK;
}

static void xllm__call_options_reset(xllm_call_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    xllm__xvalue_release(&pOptions->tVendorExtra);
    memset(pOptions, 0, sizeof(*pOptions));
}

static int xllm__runtime_options_clone(xllm_runtime_options *pOut, const xllm_runtime_options *pIn)
{
    if ( !pOut || !pIn ) {
        return XRT_NET_ERROR;
    }

    xllm_runtime_options_init(pOut);
    *pOut = *pIn;
    if ( xllm__transport_options_clone(&pOut->tTransportDefaults, &pIn->tTransportDefaults) != XRT_NET_OK ) {
        memset(pOut, 0, sizeof(*pOut));
        return XRT_NET_ERROR;
    }
    pOut->tVendorExtra = pIn->tVendorExtra;
    xllm__xvalue_addref(pOut->tVendorExtra);
    if ( !pOut->tAllocator.pfnMalloc ) {
        pOut->tAllocator.pfnMalloc = xllm__default_malloc;
    }
    if ( !pOut->tAllocator.pfnRealloc ) {
        pOut->tAllocator.pfnRealloc = xllm__default_realloc;
    }
    if ( !pOut->tAllocator.pfnFree ) {
        pOut->tAllocator.pfnFree = xllm__default_free;
    }
    return XRT_NET_OK;
}

static void xllm__runtime_options_reset(xllm_runtime_options *pOptions)
{
    if ( !pOptions ) {
        return;
    }

    xllm__transport_options_reset(&pOptions->tTransportDefaults);
    xllm__xvalue_release(&pOptions->tVendorExtra);
    memset(pOptions, 0, sizeof(*pOptions));
}

static xfuture *xllm__make_error_future(int32 iStatus, const char *sError)
{
    xfuture *pFuture;
    xpromise *pPromise;

    pFuture = xFutureCreate();
    if ( !pFuture ) {
        return NULL;
    }

    pPromise = xPromiseCreate(pFuture);
    if ( !pPromise ) {
        xFutureRelease(pFuture);
        return NULL;
    }

    (void)xPromiseReject(pPromise, iStatus, (str)(sError ? sError : "xllm async error"));
    xPromiseDestroy(pPromise);
    return pFuture;
}

static xllm_async_chat_task *xllm__async_chat_task_create(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions
)
{
    xllm_async_chat_task *pTask;

    if ( !pRuntime || !pRequest ) {
        return NULL;
    }

    pTask = (xllm_async_chat_task *)xrtCalloc(1, sizeof(*pTask));
    if ( !pTask ) {
        return NULL;
    }

    pTask->pRuntime = pRuntime;
    if ( xllm__request_clone(&pTask->tRequest, pRequest) != XRT_NET_OK ) {
        xrtFree(pTask);
        return NULL;
    }

    if ( pOptions ) {
        if ( xllm__call_options_clone(&pTask->tOptions, pOptions) != XRT_NET_OK ) {
            xllm__request_release(&pTask->tRequest);
            xrtFree(pTask);
            return NULL;
        }
        pTask->bHasOptions = true;
    }

    return pTask;
}

static void xllm__async_chat_task_destroy(xllm_async_chat_task *pTask)
{
    if ( !pTask ) {
        return;
    }

    xllm__request_release(&pTask->tRequest);
    if ( pTask->bHasOptions ) {
        xllm__call_options_reset(&pTask->tOptions);
    }
    xrtFree(pTask);
}

static int32 xllm__async_chat_task_run(xllm_async_chat_task *pTask, xfuture_result *pOut)
{
    xllm_response *pResponse = NULL;
    int32 iStatus;

    if ( !pTask ) {
        return xllm__async_future_result_error(pOut, XRT_NET_ERROR, "xllm async task is null");
    }

    iStatus = xllm_chat(
        pTask->pRuntime,
        &pTask->tRequest,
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
        (void)xllm__async_future_result_error(pOut, iStatus, "xllm async chat failed");
    }

    xllm__async_chat_task_destroy(pTask);
    return pOut ? pOut->iStatus : iStatus;
}

static int32 xllm__async_chat_task_thread_fn(ptr pArg, xfuture_result *pOut)
{
    return xllm__async_chat_task_run((xllm_async_chat_task *)pArg, pOut);
}

static int32 xllm__async_chat_task_engine_fn(xnetworker *pWorker, ptr pArg, xfuture_result *pOut)
{
    (void)pWorker;
    return xllm__async_chat_task_run((xllm_async_chat_task *)pArg, pOut);
}

static int32 xllm__async_chat_task_co_fn(ptr pArg, xfuture_result *pOut)
{
    return xllm__async_chat_task_run((xllm_async_chat_task *)pArg, pOut);
}

XLLM_API int xllm_runtime_create(const xllm_runtime_options *pOptions, xllm_runtime **ppRuntime)
{
    xllm_runtime *pRuntime;

    if ( !ppRuntime ) {
        return XRT_NET_ERROR;
    }

    *ppRuntime = NULL;
    pRuntime = (xllm_runtime *)xrtCalloc(1, sizeof(*pRuntime));
    if ( !pRuntime ) {
        return XRT_NET_ERROR;
    }

    if ( pOptions ) {
        if ( xllm__runtime_options_clone(&pRuntime->tOptions, pOptions) != XRT_NET_OK ) {
            xrtFree(pRuntime);
            return XRT_NET_ERROR;
        }
    } else {
        xllm_runtime_options_init(&pRuntime->tOptions);
        pRuntime->tOptions.tAllocator.pfnMalloc = xllm__default_malloc;
        pRuntime->tOptions.tAllocator.pfnRealloc = xllm__default_realloc;
        pRuntime->tOptions.tAllocator.pfnFree = xllm__default_free;
    }

    *ppRuntime = pRuntime;
    return XRT_NET_OK;
}

XLLM_API void xllm_runtime_destroy(xllm_runtime *pRuntime)
{
    size_t i;

    if ( !pRuntime ) {
        return;
    }

    for ( i = 0; i < pRuntime->iAdapterCount; ++i ) {
        xllm__adapter_release(&pRuntime->pAdapters[i]);
    }
    for ( i = 0; i < pRuntime->iProfileCount; ++i ) {
        xllm__profile_release(&pRuntime->pProfiles[i]);
    }

    if ( pRuntime->pAdapters ) {
        xrtFree(pRuntime->pAdapters);
    }
    if ( pRuntime->pProfiles ) {
        xrtFree(pRuntime->pProfiles);
    }
    xllm__runtime_options_reset(&pRuntime->tOptions);
    xrtFree(pRuntime);
}

XLLM_API int xllm_runtime_set_log_callback(
    xllm_runtime *pRuntime,
    xllm_log_callback pfnLog,
    void *pLogCtx
)
{
    if ( !pRuntime ) {
        return XRT_NET_ERROR;
    }

    pRuntime->tOptions.pfnLog = pfnLog;
    pRuntime->tOptions.pLogCtx = pLogCtx;
    return XRT_NET_OK;
}

XLLM_API int xllm_runtime_set_trace_callback(
    xllm_runtime *pRuntime,
    xllm_trace_callback pfnTrace,
    void *pTraceCtx
)
{
    if ( !pRuntime ) {
        return XRT_NET_ERROR;
    }

    pRuntime->tOptions.pfnTrace = pfnTrace;
    pRuntime->tOptions.pTraceCtx = pTraceCtx;
    return XRT_NET_OK;
}

XLLM_API int xllm_runtime_set_debug_mode(
    xllm_runtime *pRuntime,
    xllm_debug_mode eMode,
    xllm_redact_mode eRedactMode
)
{
    if ( !pRuntime ) {
        return XRT_NET_ERROR;
    }

    pRuntime->tOptions.eDebugMode = eMode;
    pRuntime->tOptions.eRedactMode = eRedactMode;
    return XRT_NET_OK;
}

XLLM_API int xllm_register_adapter(xllm_runtime *pRuntime, const xllm_adapter *pAdapter)
{
    xllm_adapter tCopy;

    if ( !pRuntime || !pAdapter || !pAdapter->sName ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__runtime_find_adapter(pRuntime, pAdapter->sName) ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__adapter_clone(&tCopy, pAdapter) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__append_buffer((void **)&pRuntime->pAdapters, sizeof(tCopy), &pRuntime->iAdapterCount, &pRuntime->iAdapterCapacity, &tCopy) != XRT_NET_OK ) {
        xllm__adapter_release(&tCopy);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_register_profile(xllm_runtime *pRuntime, const xllm_profile *pProfile)
{
    xllm_profile tCopy;

    if ( !pRuntime || !pProfile || !pProfile->sId || !pProfile->sAdapter ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__runtime_find_profile(pRuntime, pProfile->sId) ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__profile_clone(&tCopy, pProfile) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__append_buffer((void **)&pRuntime->pProfiles, sizeof(tCopy), &pRuntime->iProfileCount, &pRuntime->iProfileCapacity, &tCopy) != XRT_NET_OK ) {
        xllm__profile_release(&tCopy);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

XLLM_API int xllm_chat(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse
)
{
    const xllm_profile *pProfile;
    const xllm_adapter *pAdapter;
    xllm_error tError;
    int32 iStatus;

    if ( !pRuntime || !pRequest || !ppResponse ) {
        return XRT_NET_ERROR;
    }

    *ppResponse = NULL;
    xllm_error_init(&tError);
    iStatus = xllm_validate_request(pRuntime, pRequest, pOptions, &tError);
    xllm_error_free(&tError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    if ( pOptions && pOptions->pCancelToken && xllm_cancel_token_is_cancelled(pOptions->pCancelToken) ) {
        return XRT_NET_CANCELLED;
    }

    pProfile = xllm__runtime_find_profile(pRuntime, pRequest->sProfileId);
    pAdapter = pProfile ? xllm__runtime_find_adapter(pRuntime, pProfile->sAdapter) : NULL;
    if ( !pProfile || !pAdapter || !pAdapter->pfnChat ) {
        return XRT_NET_ERROR;
    }

    iStatus = pAdapter->pfnChat(
        pAdapter->pCtx,
        pProfile,
        pRequest,
        pOptions,
        ppResponse,
        &tError
    );
    xllm_error_free(&tError);
    return iStatus;
}

XLLM_API xfuture *xllm_chat_async_thread(
    xllm_runtime *pRuntime,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions
)
{
    xllm_async_chat_task *pTask;

    pTask = xllm__async_chat_task_create(pRuntime, pRequest, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm async task create failed");
    }

    return xTaskRunThread(xllm__async_chat_task_thread_fn, pTask, 0);
}

XLLM_API xfuture *xllm_chat_async_engine(
    xllm_runtime *pRuntime,
    xnetengine *pEngine,
    uint32 uAffinityKey,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions
)
{
    xllm_async_chat_task *pTask;

    if ( !pEngine ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm engine is null");
    }

    pTask = xllm__async_chat_task_create(pRuntime, pRequest, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm async task create failed");
    }

    return xTaskRunEngine(pEngine, uAffinityKey, xllm__async_chat_task_engine_fn, pTask);
}

XLLM_API xfuture *xllm_chat_async_co(
    xllm_runtime *pRuntime,
    xcosched *pSched,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    size_t iStackSize
)
{
    xllm_async_chat_task *pTask;

    if ( !pSched ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm coroutine scheduler is null");
    }

    pTask = xllm__async_chat_task_create(pRuntime, pRequest, pOptions);
    if ( !pTask ) {
        return xllm__make_error_future(XRT_NET_ERROR, "xllm async task create failed");
    }

#if !defined(XRT_NO_COROUTINE)
    return xTaskRunCo(pSched, xllm__async_chat_task_co_fn, pTask, iStackSize);
#else
    xllm__async_chat_task_destroy(pTask);
    return xllm__make_error_future(XRT_NET_ERROR, "xrt coroutine support is disabled");
#endif
}

/* ===== end: D:/Git/xllm/src/xllm_runtime/xllm_runtime.c ===== */

/* ===== begin: D:/Git/xllm/src/xllm_request/xllm_request.c ===== */


/* ===== begin: D:/Git/xllm/src/xllm_request/xllm_request.h ===== */

#ifndef XLLM_REQUEST_INTERNAL_H
#define XLLM_REQUEST_INTERNAL_H

/*
 * request 子库：
 * - turn -> request 归一化
 * - 参数归一化
 * - 请求校验
 * - token 预算与输入计划
 */

#endif

/* ===== end: D:/Git/xllm/src/xllm_request/xllm_request.h ===== */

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

/* ===== end: D:/Git/xllm/src/xllm_request/xllm_request.c ===== */

/* ===== begin: D:/Git/xllm/src/xllm_response/xllm_response.c ===== */


/* ===== begin: D:/Git/xllm/src/xllm_response/xllm_response.h ===== */

#ifndef XLLM_RESPONSE_INTERNAL_H
#define XLLM_RESPONSE_INTERNAL_H

/*
 * response 子库：
 * - 标准事件累积器
 * - 统一响应对象组装
 * - helper API
 */

#endif

/* ===== end: D:/Git/xllm/src/xllm_response/xllm_response.h ===== */

static void xllm__output_item_free(xllm_output_item *pOutput)
{
    size_t i;

    if ( !pOutput ) {
        return;
    }

    switch ( pOutput->eKind ) {
        case XLLM_OUTPUT_MESSAGE:
            if ( pOutput->as.tMessage.pParts ) {
                for ( i = 0; i < pOutput->as.tMessage.iPartCount; ++i ) {
                    xllm__content_part_free(&pOutput->as.tMessage.pParts[i]);
                }
                xrtFree(pOutput->as.tMessage.pParts);
            }
            break;
        case XLLM_OUTPUT_THINKING:
            xllm__free_cstr((char **)&pOutput->as.tThinking.sFormat);
            xllm__free_cstr((char **)&pOutput->as.tThinking.sText);
            xllm__xvalue_release(&pOutput->as.tThinking.tVendorExtra);
            break;
        case XLLM_OUTPUT_TOOL_CALL:
            xllm__free_cstr((char **)&pOutput->as.tToolCall.sCallId);
            xllm__free_cstr((char **)&pOutput->as.tToolCall.sToolId);
            xllm__free_cstr((char **)&pOutput->as.tToolCall.sToolName);
            xllm__free_cstr((char **)&pOutput->as.tToolCall.sArgumentsJson);
            xllm__xvalue_release(&pOutput->as.tToolCall.tContinuation);
            xllm__xvalue_release(&pOutput->as.tToolCall.tVendorExtra);
            break;
        case XLLM_OUTPUT_REFUSAL:
            xllm__free_cstr((char **)&pOutput->as.tRefusal.sText);
            xllm__free_cstr((char **)&pOutput->as.tRefusal.sCategory);
            xllm__xvalue_release(&pOutput->as.tRefusal.tVendorExtra);
            break;
        default:
            break;
    }

    memset(pOutput, 0, sizeof(*pOutput));
}

static void xllm__effective_params_reset(xllm_effective_params *pParams)
{
    if ( !pParams ) {
        return;
    }

    xllm__generation_params_reset(&pParams->tGeneration);
    xllm__reasoning_options_reset(&pParams->tReasoning);
    xllm__response_format_reset(&pParams->tResponseFormat);
    xllm__xvalue_release(&pParams->tVendorExtra);
    memset(pParams, 0, sizeof(*pParams));
}

XLLM_API const char *xllm_response_get_text(const xllm_response *pResponse)
{
    size_t i;

    if ( !pResponse ) {
        return NULL;
    }

    if ( pResponse->sVisibleText ) {
        return pResponse->sVisibleText;
    }

    for ( i = 0; i < pResponse->iOutputCount; ++i ) {
        const xllm_output_item *pOutput = &pResponse->pOutputs[i];
        if ( pOutput->eKind == XLLM_OUTPUT_MESSAGE && pOutput->as.tMessage.iPartCount > 0 ) {
            size_t j;
            for ( j = 0; j < pOutput->as.tMessage.iPartCount; ++j ) {
                const xllm_content_part *pPart = &pOutput->as.tMessage.pParts[j];
                if ( pPart->eKind == XLLM_PART_TEXT && pPart->as.tSource.eKind == XLLM_SOURCE_INLINE_TEXT ) {
                    return pPart->as.tSource.as.sText;
                }
            }
        }
    }

    return NULL;
}

XLLM_API size_t xllm_response_get_output_count(const xllm_response *pResponse)
{
    return pResponse ? pResponse->iOutputCount : 0;
}

XLLM_API const xllm_output_item *xllm_response_get_output(const xllm_response *pResponse, size_t iIndex)
{
    if ( !pResponse || iIndex >= pResponse->iOutputCount ) {
        return NULL;
    }
    return &pResponse->pOutputs[iIndex];
}

XLLM_API size_t xllm_response_get_tool_call_count(const xllm_response *pResponse)
{
    size_t i;
    size_t iCount = 0;

    if ( !pResponse ) {
        return 0;
    }

    for ( i = 0; i < pResponse->iOutputCount; ++i ) {
        if ( pResponse->pOutputs[i].eKind == XLLM_OUTPUT_TOOL_CALL ) {
            ++iCount;
        }
    }

    return iCount;
}

XLLM_API const xllm_output_tool_call *xllm_response_get_tool_call(const xllm_response *pResponse, size_t iIndex)
{
    size_t i;
    size_t iSeen = 0;

    if ( !pResponse ) {
        return NULL;
    }

    for ( i = 0; i < pResponse->iOutputCount; ++i ) {
        if ( pResponse->pOutputs[i].eKind == XLLM_OUTPUT_TOOL_CALL ) {
            if ( iSeen == iIndex ) {
                return &pResponse->pOutputs[i].as.tToolCall;
            }
            ++iSeen;
        }
    }

    return NULL;
}

XLLM_API const xvalue *xllm_response_get_json(const xllm_response *pResponse, size_t iOutputIndex, size_t iPartIndex)
{
    const xllm_output_item *pOutput;

    if ( !pResponse || iOutputIndex >= pResponse->iOutputCount ) {
        return NULL;
    }

    pOutput = &pResponse->pOutputs[iOutputIndex];
    if ( pOutput->eKind != XLLM_OUTPUT_MESSAGE || iPartIndex >= pOutput->as.tMessage.iPartCount ) {
        return NULL;
    }

    if ( pOutput->as.tMessage.pParts[iPartIndex].eKind != XLLM_PART_JSON ) {
        return NULL;
    }

    return &pOutput->as.tMessage.pParts[iPartIndex].as.tJsonValue;
}

XLLM_API void xllm_response_free(xllm_response *pResponse)
{
    size_t i;

    if ( !pResponse ) {
        return;
    }

    xllm__free_cstr((char **)&pResponse->sId);
    xllm__free_cstr((char **)&pResponse->sProvider);
    xllm__free_cstr((char **)&pResponse->sProfileId);
    xllm__free_cstr((char **)&pResponse->sModel);
    xllm__free_cstr((char **)&pResponse->sFinishReason);
    xllm__free_cstr((char **)&pResponse->sVisibleText);

    if ( pResponse->pOutputs ) {
        for ( i = 0; i < pResponse->iOutputCount; ++i ) {
            xllm__output_item_free(&pResponse->pOutputs[i]);
        }
        xrtFree(pResponse->pOutputs);
    }

    xllm__xvalue_release(&pResponse->tUsage.tVendorExtra);
    xllm__free_cstr((char **)&pResponse->tRefusal.sText);
    xllm__free_cstr((char **)&pResponse->tRefusal.sCategory);
    xllm__xvalue_release(&pResponse->tRefusal.tVendorExtra);
    xllm__free_cstr((char **)&pResponse->tSafety.sBlockReason);
    xllm__xvalue_release(&pResponse->tSafety.tRatings);
    xllm__xvalue_release(&pResponse->tSafety.tVendorExtra);
    xllm__effective_params_reset(&pResponse->tEffectiveParams);
    xllm_error_reset(&pResponse->tError);
    xllm__xvalue_release(&pResponse->tRaw);
    xllm__xvalue_release(&pResponse->tVendorExtra);
    xrtFree(pResponse);
}

/* ===== end: D:/Git/xllm/src/xllm_response/xllm_response.c ===== */

/* ===== begin: D:/Git/xllm/src/xllm_session/xllm_session.c ===== */


/* ===== begin: D:/Git/xllm/src/xllm_session/xllm_session.h ===== */

#ifndef XLLM_SESSION_INTERNAL_H
#define XLLM_SESSION_INTERNAL_H

/*
 * session 子库：
 * - 短期会话状态
 * - 自动/手动压缩
 * - 滚动摘要
 * - pending/commit 写回
 */

#endif

/* ===== end: D:/Git/xllm/src/xllm_session/xllm_session.h ===== */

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

/* ===== end: D:/Git/xllm/src/xllm_session/xllm_session.c ===== */

/* ===== begin: D:/Git/xllm/src/xllm_adapter/xllm_adapter.c ===== */


/* ===== begin: D:/Git/xllm/src/xllm_adapter/xllm_adapter.h ===== */

#ifndef XLLM_ADAPTER_INTERNAL_H
#define XLLM_ADAPTER_INTERNAL_H

/*
 * adapter 子库：
 * - 上游协议映射
 * - 流式事件归一化
 * - provider 错误映射
 */

#endif

/* ===== end: D:/Git/xllm/src/xllm_adapter/xllm_adapter.h ===== */

#include <stdio.h>
#include <string.h>

typedef struct {
    char *pData;
    size_t iLen;
    size_t iCap;
} xllm__json_builder;

typedef struct {
    xllm_response *pResponse;
    const xllm_profile *pProfile;
    const xllm_request *pRequest;
    const xllm_call_options *pOptions;
    xllm_error *pError;
    const char *sSelectedModel;
    size_t iOutputCapacity;
    size_t iParsedBytes;
    size_t iMessageOutputIndex;
    size_t iRefusalOutputIndex;
    size_t *pToolOutputIndices;
    size_t iToolOutputIndexCount;
    size_t iToolOutputIndexCapacity;
    bool bStartEmitted;
    bool bMessageOutputClosed;
    bool bCancelled;
    bool bDone;
} xllm__openai_stream_context;

static bool xllm__openai_request_uses_multimodal(const xllm_request *pRequest)
{
    size_t i;

    if ( !pRequest ) {
        return false;
    }

    for ( i = 0; i < pRequest->iMessageCount; ++i ) {
        size_t j;
        for ( j = 0; j < pRequest->pMessages[i].iPartCount; ++j ) {
            switch ( pRequest->pMessages[i].pParts[j].eKind ) {
                case XLLM_PART_IMAGE:
                case XLLM_PART_FILE:
                case XLLM_PART_AUDIO:
                case XLLM_PART_VIDEO:
                    return true;
                default:
                    break;
            }
        }
    }

    for ( i = 0; i < pRequest->iContextBlockCount; ++i ) {
        size_t j;
        for ( j = 0; j < pRequest->pContextBlocks[i].iMessageCount; ++j ) {
            size_t k;
            for ( k = 0; k < pRequest->pContextBlocks[i].pMessages[j].iPartCount; ++k ) {
                switch ( pRequest->pContextBlocks[i].pMessages[j].pParts[k].eKind ) {
                    case XLLM_PART_IMAGE:
                    case XLLM_PART_FILE:
                    case XLLM_PART_AUDIO:
                    case XLLM_PART_VIDEO:
                        return true;
                    default:
                        break;
                }
            }
        }
    }

    return false;
}

static const char *xllm__openai_role_name(xllm_role eRole)
{
    switch ( eRole ) {
        case XLLM_ROLE_SYSTEM:
            return "system";
        case XLLM_ROLE_USER:
            return "user";
        case XLLM_ROLE_ASSISTANT:
            return "assistant";
        case XLLM_ROLE_TOOL:
            return "tool";
        default:
            return "user";
    }
}

static char xllm__ascii_lower(char ch)
{
    if ( ch >= 'A' && ch <= 'Z' ) {
        return (char)(ch - 'A' + 'a');
    }
    return ch;
}

static bool xllm__text_contains_ci(const char *sText, const char *sNeedle)
{
    size_t i;
    size_t iNeedleLen;

    if ( !sText || !sNeedle || !sNeedle[0] ) {
        return false;
    }

    iNeedleLen = strlen(sNeedle);
    for ( i = 0; sText[i]; ++i ) {
        size_t j = 0u;
        while ( j < iNeedleLen && sText[i + j] &&
                xllm__ascii_lower(sText[i + j]) == xllm__ascii_lower(sNeedle[j]) ) {
            ++j;
        }
        if ( j == iNeedleLen ) {
            return true;
        }
    }

    return false;
}

static bool xllm__buffer_starts_with_sse_data(const char *sBuffer, size_t iLen)
{
    size_t i = 0u;

    if ( !sBuffer ) {
        return false;
    }

    while ( i < iLen ) {
        char ch = sBuffer[i];
        if ( ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ) {
            ++i;
            continue;
        }
        if ( i + 5u <= iLen && memcmp(sBuffer + i, "data:", 5u) == 0 ) {
            return true;
        }
        break;
    }

    return false;
}

static bool xllm__json_builder_reserve(xllm__json_builder *pBuilder, size_t iExtra)
{
    char *pNew;
    size_t iNeed;
    size_t iCap;

    if ( !pBuilder ) {
        return false;
    }

    iNeed = pBuilder->iLen + iExtra + 1u;
    if ( iNeed <= pBuilder->iCap ) {
        return true;
    }

    iCap = pBuilder->iCap ? pBuilder->iCap : 256u;
    while ( iCap < iNeed ) {
        if ( iCap > ((size_t)-1) / 2u ) {
            iCap = iNeed;
            break;
        }
        iCap *= 2u;
    }

    pNew = (char *)xrtRealloc(pBuilder->pData, iCap);
    if ( !pNew ) {
        return false;
    }

    pBuilder->pData = pNew;
    pBuilder->iCap = iCap;
    return true;
}

static bool xllm__json_builder_append_bytes(xllm__json_builder *pBuilder, const void *pData, size_t iLen)
{
    if ( !pBuilder || (!pData && iLen > 0) ) {
        return false;
    }

    if ( iLen == 0 ) {
        return true;
    }

    if ( !xllm__json_builder_reserve(pBuilder, iLen) ) {
        return false;
    }

    memcpy(pBuilder->pData + pBuilder->iLen, pData, iLen);
    pBuilder->iLen += iLen;
    pBuilder->pData[pBuilder->iLen] = '\0';
    return true;
}

static bool xllm__json_builder_append_cstr(xllm__json_builder *pBuilder, const char *sText)
{
    if ( !sText ) {
        return true;
    }
    return xllm__json_builder_append_bytes(pBuilder, sText, strlen(sText));
}

static bool xllm__json_builder_append_char(xllm__json_builder *pBuilder, char ch)
{
    return xllm__json_builder_append_bytes(pBuilder, &ch, 1u);
}

static bool xllm__json_builder_append_u32(xllm__json_builder *pBuilder, uint32 uValue)
{
    char sBuf[32];
    int iLen = snprintf(sBuf, sizeof(sBuf), "%u", (unsigned)uValue);
    if ( iLen < 0 ) {
        return false;
    }
    return xllm__json_builder_append_bytes(pBuilder, sBuf, (size_t)iLen);
}

static bool xllm__json_builder_append_f64(xllm__json_builder *pBuilder, double fValue)
{
    char sBuf[64];
    int iLen = snprintf(sBuf, sizeof(sBuf), "%.17g", fValue);
    if ( iLen < 0 ) {
        return false;
    }
    return xllm__json_builder_append_bytes(pBuilder, sBuf, (size_t)iLen);
}

static bool xllm__json_builder_append_escaped(xllm__json_builder *pBuilder, const char *sText)
{
    size_t i;

    if ( !xllm__json_builder_append_char(pBuilder, '"') ) {
        return false;
    }

    if ( sText ) {
        for ( i = 0; sText[i] != '\0'; ++i ) {
            unsigned char ch = (unsigned char)sText[i];
            switch ( ch ) {
                case '"':
                    if ( !xllm__json_builder_append_cstr(pBuilder, "\\\"") ) return false;
                    break;
                case '\\':
                    if ( !xllm__json_builder_append_cstr(pBuilder, "\\\\") ) return false;
                    break;
                case '\b':
                    if ( !xllm__json_builder_append_cstr(pBuilder, "\\b") ) return false;
                    break;
                case '\f':
                    if ( !xllm__json_builder_append_cstr(pBuilder, "\\f") ) return false;
                    break;
                case '\n':
                    if ( !xllm__json_builder_append_cstr(pBuilder, "\\n") ) return false;
                    break;
                case '\r':
                    if ( !xllm__json_builder_append_cstr(pBuilder, "\\r") ) return false;
                    break;
                case '\t':
                    if ( !xllm__json_builder_append_cstr(pBuilder, "\\t") ) return false;
                    break;
                default:
                    if ( ch < 0x20u ) {
                        char sBuf[7];
                        (void)snprintf(sBuf, sizeof(sBuf), "\\u%04x", (unsigned)ch);
                        if ( !xllm__json_builder_append_cstr(pBuilder, sBuf) ) return false;
                    } else {
                        if ( !xllm__json_builder_append_char(pBuilder, (char)ch) ) return false;
                    }
                    break;
            }
        }
    }

    return xllm__json_builder_append_char(pBuilder, '"');
}

static char *xllm__json_builder_detach(xllm__json_builder *pBuilder)
{
    char *pData;

    if ( !pBuilder ) {
        return NULL;
    }

    if ( !pBuilder->pData ) {
        pData = (char *)xrtCalloc(1, sizeof(char));
        return pData;
    }

    pData = pBuilder->pData;
    pBuilder->pData = NULL;
    pBuilder->iLen = 0;
    pBuilder->iCap = 0;
    return pData;
}

static void xllm__json_builder_reset(xllm__json_builder *pBuilder)
{
    if ( !pBuilder ) {
        return;
    }

    if ( pBuilder->pData ) {
        xrtFree(pBuilder->pData);
    }

    pBuilder->pData = NULL;
    pBuilder->iLen = 0;
    pBuilder->iCap = 0;
}

static xvalue xllm__json_table_get(xvalue pValue, const char *sKey)
{
    if ( !pValue || !sKey || xvoType(pValue) != XVO_DT_TABLE ) {
        return NULL;
    }
    return xvoTableGetValue(pValue, (str)sKey, (uint32)strlen(sKey));
}

static const char *xllm__json_table_get_text(xvalue pValue, const char *sKey)
{
    xvalue pField = xllm__json_table_get(pValue, sKey);
    if ( !pField || xvoType(pField) != XVO_DT_TEXT ) {
        return NULL;
    }
    return (const char *)xvoGetText(pField);
}

static uint32 xllm__json_table_get_u32(xvalue pValue, const char *sKey)
{
    xvalue pField = xllm__json_table_get(pValue, sKey);
    if ( !pField ) {
        return 0;
    }

    if ( xvoType(pField) == XVO_DT_INT ) {
        return (uint32)xvoGetInt(pField);
    }

    return 0;
}

static bool xllm__json_text_is_valid_json(const char *sText)
{
    const char *sTrim;
    size_t iLen;
    xvalue tParsed;

    if ( !sText ) {
        return false;
    }

    sTrim = sText;
    while ( *sTrim == ' ' || *sTrim == '\t' || *sTrim == '\r' || *sTrim == '\n' ) {
        ++sTrim;
    }

    iLen = strlen(sTrim);
    while ( iLen > 0u ) {
        char ch = sTrim[iLen - 1u];
        if ( ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n' ) {
            break;
        }
        --iLen;
    }

    tParsed = xrtParseJSON((str)sTrim, iLen);
    if ( !tParsed ) {
        return false;
    }

    if ( xvoType(tParsed) != XVO_DT_NULL ) {
        xvoUnref(tParsed);
        return true;
    }

    if ( iLen == 4u && memcmp(sTrim, "null", 4u) == 0 ) {
        xvoUnref(tParsed);
        return true;
    }

    xvoUnref(tParsed);
    return false;
}

static int xllm__openai_message_to_text(const xllm_message *pMessage, char **psText, xllm_error *pError)
{
    xllm__json_builder tBuilder;
    size_t i;
    bool bHasContent = false;

    if ( !psText ) {
        return XRT_NET_ERROR;
    }

    *psText = NULL;
    memset(&tBuilder, 0, sizeof(tBuilder));

    if ( !pMessage || pMessage->iPartCount == 0 ) {
        *psText = xllm__dup_cstr("");
        return *psText ? XRT_NET_OK : XRT_NET_ERROR;
    }

    for ( i = 0; i < pMessage->iPartCount; ++i ) {
        const xllm_content_part *pPart = &pMessage->pParts[i];

        if ( bHasContent && !xllm__json_builder_append_char(&tBuilder, '\n') ) {
            xllm__json_builder_reset(&tBuilder);
            return XRT_NET_ERROR;
        }

        switch ( pPart->eKind ) {
            case XLLM_PART_TEXT:
                if ( pPart->as.tSource.eKind != XLLM_SOURCE_INLINE_TEXT ) {
                    xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_INPUT_TYPE, "openai-compatible adapter currently only supports inline text content");
                    xllm__json_builder_reset(&tBuilder);
                    return XRT_NET_ERROR;
                }
                if ( !xllm__json_builder_append_cstr(&tBuilder, pPart->as.tSource.as.sText ? pPart->as.tSource.as.sText : "") ) {
                    xllm__json_builder_reset(&tBuilder);
                    return XRT_NET_ERROR;
                }
                bHasContent = true;
                break;
            case XLLM_PART_JSON: {
                char *sJson = (char *)xrtStringifyJSON(pPart->as.tJsonValue, 0, NULL);
                if ( !sJson ) {
                    xllm__error_set(pError, XLLM_ERROR_INTERNAL, "failed to stringify json part");
                    xllm__json_builder_reset(&tBuilder);
                    return XRT_NET_ERROR;
                }
                if ( !xllm__json_builder_append_cstr(&tBuilder, sJson) ) {
                    xrtFree(sJson);
                    xllm__json_builder_reset(&tBuilder);
                    return XRT_NET_ERROR;
                }
                xrtFree(sJson);
                bHasContent = true;
                break;
            }
            default:
                xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_CAPABILITY, "openai-compatible adapter multimodal input is not implemented yet");
                xllm__json_builder_reset(&tBuilder);
                return XRT_NET_ERROR;
        }
    }

    *psText = xllm__json_builder_detach(&tBuilder);
    if ( !*psText ) {
        xllm__json_builder_reset(&tBuilder);
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__openai_append_message_tool_calls(xllm__json_builder *pBuilder, const xllm_message *pMessage)
{
    size_t i;

    if ( !pBuilder || !pMessage ) {
        return XRT_NET_ERROR;
    }

    if ( !xllm__json_builder_append_cstr(pBuilder, ",\"tool_calls\":[") ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < pMessage->iToolCallCount; ++i ) {
        const xllm_tool_call *pCall = &pMessage->pToolCalls[i];
        const char *sToolName = pCall->sToolName ? pCall->sToolName : pCall->sToolId;

        if ( i > 0u && !xllm__json_builder_append_char(pBuilder, ',') ) {
            return XRT_NET_ERROR;
        }

        if ( !xllm__json_builder_append_cstr(pBuilder, "{\"id\":") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_escaped(pBuilder, pCall->sCallId ? pCall->sCallId : "") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_cstr(pBuilder, ",\"type\":\"function\",\"function\":{\"name\":") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_escaped(pBuilder, sToolName ? sToolName : "") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_cstr(pBuilder, ",\"arguments\":") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_escaped(pBuilder, pCall->sArgumentsJson ? pCall->sArgumentsJson : "{}") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_cstr(pBuilder, "}}") ) return XRT_NET_ERROR;
    }

    if ( !xllm__json_builder_append_char(pBuilder, ']') ) {
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__openai_append_message(xllm__json_builder *pBuilder, const xllm_message *pMessage, xllm_error *pError)
{
    const char *sRole;
    char *sContent = NULL;
    int iStatus;

    if ( !pBuilder || !pMessage ) {
        return XRT_NET_ERROR;
    }

    sRole = xllm__openai_role_name(pMessage->eRole);
    iStatus = xllm__openai_message_to_text(pMessage, &sContent, pError);
    if ( iStatus != XRT_NET_OK ) {
        return iStatus;
    }

    if ( !xllm__json_builder_append_cstr(pBuilder, "{\"role\":") ) goto fail;
    if ( !xllm__json_builder_append_escaped(pBuilder, sRole) ) goto fail;

    if ( pMessage->eRole == XLLM_ROLE_TOOL ) {
        if ( !xllm__json_builder_append_cstr(pBuilder, ",\"tool_call_id\":") ) goto fail;
        if ( !xllm__json_builder_append_escaped(pBuilder, pMessage->sToolCallId ? pMessage->sToolCallId : "") ) goto fail;
    }

    if ( pMessage->eRole == XLLM_ROLE_ASSISTANT && pMessage->iToolCallCount > 0u ) {
        if ( xllm__openai_append_message_tool_calls(pBuilder, pMessage) != XRT_NET_OK ) goto fail;
    }

    if ( pMessage->eRole == XLLM_ROLE_ASSISTANT && pMessage->iToolCallCount > 0u && (!sContent || sContent[0] == '\0') ) {
        if ( !xllm__json_builder_append_cstr(pBuilder, ",\"content\":null}") ) goto fail;
    } else {
        if ( !xllm__json_builder_append_cstr(pBuilder, ",\"content\":") ) goto fail;
        if ( !xllm__json_builder_append_escaped(pBuilder, sContent ? sContent : "") ) goto fail;
        if ( !xllm__json_builder_append_char(pBuilder, '}') ) goto fail;
    }

    xllm__free_cstr(&sContent);
    return XRT_NET_OK;

fail:
    xllm__free_cstr(&sContent);
    return XRT_NET_ERROR;
}

static int xllm__openai_append_context_messages(xllm__json_builder *pBuilder, const xllm_request *pRequest, xllm_error *pError)
{
    size_t i;
    bool bNeedComma = false;

    if ( !pBuilder || !pRequest ) {
        return XRT_NET_ERROR;
    }

    if ( !xllm__json_builder_append_cstr(pBuilder, "\"messages\":[") ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < pRequest->iContextBlockCount; ++i ) {
        size_t j;
        for ( j = 0; j < pRequest->pContextBlocks[i].iMessageCount; ++j ) {
            if ( bNeedComma && !xllm__json_builder_append_char(pBuilder, ',') ) {
                return XRT_NET_ERROR;
            }
            if ( xllm__openai_append_message(pBuilder, &pRequest->pContextBlocks[i].pMessages[j], pError) != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
            bNeedComma = true;
        }
    }

    for ( i = 0; i < pRequest->iMessageCount; ++i ) {
        if ( bNeedComma && !xllm__json_builder_append_char(pBuilder, ',') ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__openai_append_message(pBuilder, &pRequest->pMessages[i], pError) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        bNeedComma = true;
    }

    if ( !xllm__json_builder_append_char(pBuilder, ']') ) {
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__openai_append_tools(xllm__json_builder *pBuilder, const xllm_request *pRequest)
{
    size_t i;

    if ( !pBuilder || !pRequest || pRequest->iToolCount == 0u ) {
        return XRT_NET_OK;
    }

    if ( !xllm__json_builder_append_cstr(pBuilder, ",\"tools\":[") ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0; i < pRequest->iToolCount; ++i ) {
        const xllm_tool_def *pTool = &pRequest->pTools[i];
        const char *sWireName = pTool->sWireName ? pTool->sWireName : pTool->sToolId;
        char *sSchema = NULL;

        if ( i > 0u && !xllm__json_builder_append_char(pBuilder, ',') ) {
            return XRT_NET_ERROR;
        }

        if ( pTool->tInputSchema && xvoType(pTool->tInputSchema) != XVO_DT_NULL ) {
            sSchema = (char *)xrtStringifyJSON(pTool->tInputSchema, 0, NULL);
        }
        if ( !sSchema ) {
            sSchema = xllm__dup_cstr("{}");
        }
        if ( !sSchema ) {
            return XRT_NET_ERROR;
        }

        if ( !xllm__json_builder_append_cstr(pBuilder, "{\"type\":\"function\",\"function\":{\"name\":") ) {
            xrtFree(sSchema);
            return XRT_NET_ERROR;
        }
        if ( !xllm__json_builder_append_escaped(pBuilder, sWireName ? sWireName : "") ) {
            xrtFree(sSchema);
            return XRT_NET_ERROR;
        }
        if ( pTool->sDescription ) {
            if ( !xllm__json_builder_append_cstr(pBuilder, ",\"description\":") ) {
                xrtFree(sSchema);
                return XRT_NET_ERROR;
            }
            if ( !xllm__json_builder_append_escaped(pBuilder, pTool->sDescription) ) {
                xrtFree(sSchema);
                return XRT_NET_ERROR;
            }
        }
        if ( !xllm__json_builder_append_cstr(pBuilder, ",\"parameters\":") ) {
            xrtFree(sSchema);
            return XRT_NET_ERROR;
        }
        if ( !xllm__json_builder_append_cstr(pBuilder, sSchema) ) {
            xrtFree(sSchema);
            return XRT_NET_ERROR;
        }
        if ( !xllm__json_builder_append_cstr(pBuilder, "}}") ) {
            xrtFree(sSchema);
            return XRT_NET_ERROR;
        }

        xrtFree(sSchema);
    }

    if ( !xllm__json_builder_append_char(pBuilder, ']') ) {
        return XRT_NET_ERROR;
    }

    return XRT_NET_OK;
}

static int xllm__openai_append_tool_policy(xllm__json_builder *pBuilder, const xllm_request *pRequest)
{
    if ( !pBuilder || !pRequest || pRequest->iToolCount == 0u ) {
        return XRT_NET_OK;
    }

    switch ( pRequest->tToolPolicy.eMode ) {
        case XLLM_TOOL_CHOICE_NONE:
            return xllm__json_builder_append_cstr(pBuilder, ",\"tool_choice\":\"none\"") ? XRT_NET_OK : XRT_NET_ERROR;
        case XLLM_TOOL_CHOICE_REQUIRED:
            return xllm__json_builder_append_cstr(pBuilder, ",\"tool_choice\":\"required\"") ? XRT_NET_OK : XRT_NET_ERROR;
        case XLLM_TOOL_CHOICE_NAMED:
            if ( !xllm__json_builder_append_cstr(pBuilder, ",\"tool_choice\":{\"type\":\"function\",\"function\":{\"name\":") ) return XRT_NET_ERROR;
            if ( !xllm__json_builder_append_escaped(pBuilder, pRequest->tToolPolicy.sToolName ? pRequest->tToolPolicy.sToolName : "") ) return XRT_NET_ERROR;
            if ( !xllm__json_builder_append_cstr(pBuilder, "}}") ) return XRT_NET_ERROR;
            return XRT_NET_OK;
        case XLLM_TOOL_CHOICE_AUTO:
        default:
            return xllm__json_builder_append_cstr(pBuilder, ",\"tool_choice\":\"auto\"") ? XRT_NET_OK : XRT_NET_ERROR;
    }
}

static int xllm__openai_append_response_format(xllm__json_builder *pBuilder, const xllm_response_format *pFormat)
{
    char *sSchema = NULL;

    if ( !pBuilder || !pFormat ) {
        return XRT_NET_OK;
    }

    switch ( pFormat->eKind ) {
        case XLLM_RESPONSE_JSON:
            return xllm__json_builder_append_cstr(pBuilder, ",\"response_format\":{\"type\":\"json_object\"}") ? XRT_NET_OK : XRT_NET_ERROR;
        case XLLM_RESPONSE_JSON_SCHEMA:
            if ( pFormat->tJsonSchema && xvoType(pFormat->tJsonSchema) != XVO_DT_NULL ) {
                sSchema = (char *)xrtStringifyJSON(pFormat->tJsonSchema, 0, NULL);
            }
            if ( !sSchema ) {
                sSchema = xllm__dup_cstr("{}");
            }
            if ( !sSchema ) {
                return XRT_NET_ERROR;
            }
            if ( !xllm__json_builder_append_cstr(pBuilder, ",\"response_format\":{\"type\":\"json_schema\",\"json_schema\":{\"name\":") ) {
                xrtFree(sSchema);
                return XRT_NET_ERROR;
            }
            if ( !xllm__json_builder_append_escaped(pBuilder, pFormat->sSchemaName ? pFormat->sSchemaName : "xllm_schema") ) {
                xrtFree(sSchema);
                return XRT_NET_ERROR;
            }
            if ( !xllm__json_builder_append_cstr(pBuilder, ",\"schema\":") ) {
                xrtFree(sSchema);
                return XRT_NET_ERROR;
            }
            if ( !xllm__json_builder_append_cstr(pBuilder, sSchema) ) {
                xrtFree(sSchema);
                return XRT_NET_ERROR;
            }
            if ( !xllm__json_builder_append_cstr(pBuilder, "}}") ) {
                xrtFree(sSchema);
                return XRT_NET_ERROR;
            }
            xrtFree(sSchema);
            return XRT_NET_OK;
        case XLLM_RESPONSE_TEXT:
        default:
            return XRT_NET_OK;
    }
}

static const char *xllm__openai_select_model(const xllm_profile *pProfile, const xllm_request *pRequest, bool *pbMultimodal)
{
    bool bMultimodal = false;

    if ( pbMultimodal ) {
        *pbMultimodal = false;
    }

    if ( !pProfile || !pRequest ) {
        return NULL;
    }

    if ( pRequest->eSlot == XLLM_SLOT_MULTIMODAL ) {
        bMultimodal = true;
    } else if ( pRequest->eSlot == XLLM_SLOT_AUTO ) {
        bMultimodal = xllm__openai_request_uses_multimodal(pRequest);
    }

    if ( pbMultimodal ) {
        *pbMultimodal = bMultimodal;
    }

    if ( bMultimodal ) {
        return pProfile->tModels.tMultimodal.sModelId;
    }

    return pProfile->tModels.tText.sModelId ? pProfile->tModels.tText.sModelId : pProfile->tModels.tMultimodal.sModelId;
}

static char *xllm__openai_build_url(const char *sBaseUrl)
{
    static const char sPath[] = "chat/completions";
    size_t iLen;
    bool bNeedsSlash;
    char *sUrl;

    if ( !sBaseUrl || !sBaseUrl[0] ) {
        return NULL;
    }

    if ( strstr(sBaseUrl, "/chat/completions") != NULL ) {
        return xllm__dup_cstr(sBaseUrl);
    }

    iLen = strlen(sBaseUrl);
    bNeedsSlash = (iLen > 0u && sBaseUrl[iLen - 1u] != '/');
    sUrl = (char *)xrtCalloc(iLen + (bNeedsSlash ? 1u : 0u) + sizeof(sPath), sizeof(char));
    if ( !sUrl ) {
        return NULL;
    }

    memcpy(sUrl, sBaseUrl, iLen);
    if ( bNeedsSlash ) {
        sUrl[iLen++] = '/';
    }
    memcpy(sUrl + iLen, sPath, sizeof(sPath));
    return sUrl;
}

static int xllm__openai_fill_request_headers(xhttprequest *pHttpRequest, const xllm_profile *pProfile)
{
    size_t i;

    if ( !pHttpRequest || !pProfile ) {
        return XRT_NET_ERROR;
    }

    if ( !xrtHttpRequestSetHeader(pHttpRequest, "Accept", "application/json") ) {
        return XRT_NET_ERROR;
    }
    if ( !xrtHttpRequestSetHeader(pHttpRequest, "User-Agent", "xllm/0.1.0") ) {
        return XRT_NET_ERROR;
    }

    switch ( pProfile->tAuth.eKind ) {
        case XLLM_AUTH_BEARER: {
            const char *sScheme = pProfile->tAuth.sScheme ? pProfile->tAuth.sScheme : "Bearer";
            size_t iSchemeLen = strlen(sScheme);
            size_t iSecretLen = pProfile->tAuth.sSecret ? strlen(pProfile->tAuth.sSecret) : 0u;
            char *sValue = (char *)xrtCalloc(iSchemeLen + iSecretLen + 2u, sizeof(char));
            if ( !sValue ) {
                return XRT_NET_ERROR;
            }
            memcpy(sValue, sScheme, iSchemeLen);
            sValue[iSchemeLen] = ' ';
            if ( pProfile->tAuth.sSecret ) {
                memcpy(sValue + iSchemeLen + 1u, pProfile->tAuth.sSecret, iSecretLen);
            }
            if ( !xrtHttpRequestSetHeader(pHttpRequest, "Authorization", sValue) ) {
                xrtFree(sValue);
                return XRT_NET_ERROR;
            }
            xrtFree(sValue);
            break;
        }
        case XLLM_AUTH_API_KEY_HEADER:
            if ( pProfile->tAuth.sHeaderName && pProfile->tAuth.sSecret ) {
                if ( !xrtHttpRequestSetHeader(pHttpRequest, pProfile->tAuth.sHeaderName, pProfile->tAuth.sSecret) ) {
                    return XRT_NET_ERROR;
                }
            }
            break;
        case XLLM_AUTH_NONE:
        default:
            break;
    }

    if ( pProfile->tProviderOptions.sOpenAIOrganizationId ) {
        if ( !xrtHttpRequestSetHeader(pHttpRequest, "OpenAI-Organization", pProfile->tProviderOptions.sOpenAIOrganizationId) ) {
            return XRT_NET_ERROR;
        }
    }
    if ( pProfile->tProviderOptions.sOpenAIProjectId ) {
        if ( !xrtHttpRequestSetHeader(pHttpRequest, "OpenAI-Project", pProfile->tProviderOptions.sOpenAIProjectId) ) {
            return XRT_NET_ERROR;
        }
    }

    for ( i = 0; i < pProfile->iDefaultHeaderCount; ++i ) {
        if ( pProfile->pDefaultHeaders[i].sName && pProfile->pDefaultHeaders[i].sValue ) {
            if ( !xrtHttpRequestSetHeader(pHttpRequest, pProfile->pDefaultHeaders[i].sName, pProfile->pDefaultHeaders[i].sValue) ) {
                return XRT_NET_ERROR;
            }
        }
    }

    return XRT_NET_OK;
}

static void xllm__openai_apply_transport(xhttprequest *pHttpRequest, const xllm_runtime *pRuntime, const xllm_profile *pProfile, const xllm_call_options *pOptions)
{
    uint32 uTimeoutMs = 0u;
    bool bVerifyPeer = true;

    if ( !pHttpRequest ) {
        return;
    }

    if ( pRuntime && pRuntime->tOptions.tTransportDefaults.tReadTimeoutMs.bSet ) {
        uTimeoutMs = pRuntime->tOptions.tTransportDefaults.tReadTimeoutMs.iValue;
    } else if ( pRuntime && pRuntime->tOptions.tTransportDefaults.tConnectTimeoutMs.bSet ) {
        uTimeoutMs = pRuntime->tOptions.tTransportDefaults.tConnectTimeoutMs.iValue;
    }

    if ( pProfile && pProfile->tTransport.tReadTimeoutMs.bSet ) {
        uTimeoutMs = pProfile->tTransport.tReadTimeoutMs.iValue;
    } else if ( pProfile && pProfile->tTransport.tConnectTimeoutMs.bSet ) {
        uTimeoutMs = pProfile->tTransport.tConnectTimeoutMs.iValue;
    }

    if ( pOptions && pOptions->uTimeoutMs > 0u ) {
        uTimeoutMs = pOptions->uTimeoutMs;
    }

    if ( pRuntime && pRuntime->tOptions.tTransportDefaults.tVerifyPeer.bSet ) {
        bVerifyPeer = pRuntime->tOptions.tTransportDefaults.tVerifyPeer.bValue;
    }
    if ( pProfile && pProfile->tTransport.tVerifyPeer.bSet ) {
        bVerifyPeer = pProfile->tTransport.tVerifyPeer.bValue;
    }

    if ( uTimeoutMs > 0u ) {
        xrtHttpRequestSetTimeout(pHttpRequest, uTimeoutMs);
    }
    xrtHttpRequestSetVerifyPeer(pHttpRequest, bVerifyPeer);
}


static void xllm__openai_fill_error_from_http(xllm_error *pError, const xhttpresponse *pHttpResponse, xvalue tRoot, const char *sRequestId)
{
    xvalue tErrorObj;
    const char *sMessage = "upstream request failed";

    if ( !pError ) {
        return;
    }

    if ( pHttpResponse ) {
        if ( pHttpResponse->iStatusCode == 400u ) {
            xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, sMessage);
        } else if ( pHttpResponse->iStatusCode == 401u || pHttpResponse->iStatusCode == 403u ) {
            xllm__error_set(pError, XLLM_ERROR_AUTH, sMessage);
        } else if ( pHttpResponse->iStatusCode == 404u ) {
            xllm__error_set(pError, XLLM_ERROR_MODEL_NOT_FOUND, sMessage);
        } else if ( pHttpResponse->iStatusCode == 429u ) {
            xllm__error_set(pError, XLLM_ERROR_RATE_LIMIT, sMessage);
        } else if ( pHttpResponse->iStatusCode >= 500u ) {
            xllm__error_set(pError, XLLM_ERROR_UPSTREAM_5XX, sMessage);
        } else if ( pHttpResponse->iStatusCode >= 400u ) {
            xllm__error_set(pError, XLLM_ERROR_UPSTREAM_4XX, sMessage);
        } else {
            xllm__error_set(pError, XLLM_ERROR_INTERNAL, sMessage);
        }
        pError->iHttpStatus = (int32)pHttpResponse->iStatusCode;
    }

    if ( sRequestId ) {
        pError->sRequestId = xllm__dup_cstr(sRequestId);
    }

    tErrorObj = xllm__json_table_get(tRoot, "error");
    if ( tErrorObj && xvoType(tErrorObj) == XVO_DT_TABLE ) {
        const char *sProviderMessage = xllm__json_table_get_text(tErrorObj, "message");
        const char *sProviderCode = xllm__json_table_get_text(tErrorObj, "code");
        if ( sProviderMessage ) {
            xllm__free_cstr((char **)&pError->sMessage);
            pError->sMessage = xllm__dup_cstr(sProviderMessage);
            pError->sProviderMessage = xllm__dup_cstr(sProviderMessage);
        }
        if ( sProviderCode ) {
            pError->sProviderCode = xllm__dup_cstr(sProviderCode);
        }
    }
}


static int xllm__openai_extract_text_content(xvalue tContent, char **psText, char **psRefusalText)
{
    xllm__json_builder tBuilder;
    size_t i;

    if ( psText ) {
        *psText = NULL;
    }
    if ( psRefusalText ) {
        *psRefusalText = NULL;
    }

    if ( !tContent ) {
        return XRT_NET_OK;
    }

    if ( xvoType(tContent) == XVO_DT_TEXT ) {
        if ( psText ) {
            *psText = xllm__dup_cstr((const char *)xvoGetText(tContent));
            return *psText ? XRT_NET_OK : XRT_NET_ERROR;
        }
        return XRT_NET_OK;
    }

    if ( xvoType(tContent) != XVO_DT_ARRAY ) {
        return XRT_NET_OK;
    }

    memset(&tBuilder, 0, sizeof(tBuilder));

    for ( i = 0; i < (size_t)xvoArrayItemCount(tContent); ++i ) {
        xvalue tItem = xvoArrayGetValue(tContent, (uint32)i);
        const char *sType;

        if ( !tItem || xvoType(tItem) != XVO_DT_TABLE ) {
            continue;
        }

        sType = xllm__json_table_get_text(tItem, "type");
        if ( sType && (strcmp(sType, "text") == 0 || strcmp(sType, "output_text") == 0) ) {
            const char *sText = xllm__json_table_get_text(tItem, "text");
            if ( sText ) {
                if ( tBuilder.iLen > 0u && !xllm__json_builder_append_char(&tBuilder, '\n') ) {
                    xllm__json_builder_reset(&tBuilder);
                    return XRT_NET_ERROR;
                }
                if ( !xllm__json_builder_append_cstr(&tBuilder, sText) ) {
                    xllm__json_builder_reset(&tBuilder);
                    return XRT_NET_ERROR;
                }
            }
        } else if ( sType && strcmp(sType, "refusal") == 0 ) {
            const char *sRefusal = xllm__json_table_get_text(tItem, "refusal");
            if ( !sRefusal ) {
                sRefusal = xllm__json_table_get_text(tItem, "text");
            }
            if ( sRefusal && psRefusalText && !*psRefusalText ) {
                *psRefusalText = xllm__dup_cstr(sRefusal);
            }
        }
    }

    if ( psText && tBuilder.iLen > 0u ) {
        *psText = xllm__json_builder_detach(&tBuilder);
    }
    xllm__json_builder_reset(&tBuilder);
    return XRT_NET_OK;
}

static int xllm__openai_build_response(
    const xllm_profile *pProfile,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xvalue tRoot,
    xllm_response **ppResponse,
    xllm_error *pError
)
{
    xllm_response *pResponse;
    xvalue tChoices;
    xvalue tChoice;
    xvalue tMessage;
    xvalue tToolCalls;
    xvalue tUsage;
    const char *sFinishReason;
    char *sMessageText = NULL;
    char *sRefusalText = NULL;
    size_t iToolCallCount = 0u;
    bool bJsonOutput = false;
    size_t iOutputCount = 0u;
    size_t iOutputIndex = 0u;
    xvalue tJsonValue = NULL;
    const char *sModel;

    if ( !pProfile || !pRequest || !ppResponse || !tRoot || xvoType(tRoot) != XVO_DT_TABLE ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "invalid openai-compatible response");
        return XRT_NET_ERROR;
    }

    tChoices = xllm__json_table_get(tRoot, "choices");
    if ( !tChoices || xvoType(tChoices) != XVO_DT_ARRAY || xvoArrayItemCount(tChoices) == 0u ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "openai-compatible response missing choices");
        return XRT_NET_ERROR;
    }

    tChoice = xvoArrayGetValue(tChoices, 0u);
    if ( !tChoice || xvoType(tChoice) != XVO_DT_TABLE ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "openai-compatible choice payload is invalid");
        return XRT_NET_ERROR;
    }

    tMessage = xllm__json_table_get(tChoice, "message");
    if ( !tMessage || xvoType(tMessage) != XVO_DT_TABLE ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "openai-compatible response missing message");
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_extract_text_content(xllm__json_table_get(tMessage, "content"), &sMessageText, &sRefusalText) != XRT_NET_OK ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "failed to parse openai-compatible content");
        goto fail;
    }

    if ( !sRefusalText ) {
        const char *sMessageRefusal = xllm__json_table_get_text(tMessage, "refusal");
        if ( sMessageRefusal ) {
            sRefusalText = xllm__dup_cstr(sMessageRefusal);
        }
    }

    if ( pRequest->tResponseFormat.eKind != XLLM_RESPONSE_TEXT && sMessageText && sMessageText[0] ) {
        if ( xllm__json_text_is_valid_json(sMessageText) ) {
            tJsonValue = xrtParseJSON((str)sMessageText, strlen(sMessageText));
            bJsonOutput = true;
        } else if ( !pOptions || !pOptions->bBestEffortStructuredOutput ) {
            xllm__error_set(pError, XLLM_ERROR_PARSE, "structured output response is not valid json");
            goto fail;
        }
    }

    tToolCalls = xllm__json_table_get(tMessage, "tool_calls");
    if ( tToolCalls && xvoType(tToolCalls) == XVO_DT_ARRAY ) {
        iToolCallCount = (size_t)xvoArrayItemCount(tToolCalls);
    }

    if ( sMessageText && sMessageText[0] ) {
        ++iOutputCount;
    }
    iOutputCount += iToolCallCount;
    if ( sRefusalText && sRefusalText[0] ) {
        ++iOutputCount;
    }

    pResponse = (xllm_response *)xrtCalloc(1, sizeof(*pResponse));
    if ( !pResponse ) {
        goto fail;
    }

    pResponse->sId = xllm__dup_cstr(xllm__json_table_get_text(tRoot, "id"));
    pResponse->sProvider = xllm__dup_cstr(pProfile->sProvider ? pProfile->sProvider : "openai_compat");
    pResponse->sProfileId = xllm__dup_cstr(pProfile->sId);
    sModel = xllm__json_table_get_text(tRoot, "model");
    pResponse->sModel = xllm__dup_cstr(sModel ? sModel : xllm__openai_select_model(pProfile, pRequest, NULL));
    sFinishReason = xllm__json_table_get_text(tChoice, "finish_reason");
    pResponse->sFinishReason = xllm__dup_cstr(sFinishReason ? sFinishReason : "stop");
    pResponse->sVisibleText = xllm__dup_cstr(sMessageText);

    if ( iOutputCount > 0u ) {
        pResponse->pOutputs = (xllm_output_item *)xrtCalloc(iOutputCount, sizeof(xllm_output_item));
        if ( !pResponse->pOutputs ) {
            xllm_response_free(pResponse);
            pResponse = NULL;
            goto fail;
        }
        pResponse->iOutputCount = iOutputCount;
    }

    if ( sMessageText && sMessageText[0] ) {
        xllm_output_item *pOutput = &pResponse->pOutputs[iOutputIndex++];
        pOutput->eKind = XLLM_OUTPUT_MESSAGE;
        pOutput->as.tMessage.iPartCount = 1u;
        pOutput->as.tMessage.pParts = (xllm_content_part *)xrtCalloc(1, sizeof(xllm_content_part));
        if ( !pOutput->as.tMessage.pParts ) {
            xllm_response_free(pResponse);
            pResponse = NULL;
            goto fail;
        }

        if ( bJsonOutput && tJsonValue ) {
            pOutput->as.tMessage.pParts[0].eKind = XLLM_PART_JSON;
            pOutput->as.tMessage.pParts[0].as.tJsonValue = tJsonValue;
            tJsonValue = NULL;
        } else {
            pOutput->as.tMessage.pParts[0].eKind = XLLM_PART_TEXT;
            pOutput->as.tMessage.pParts[0].as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
            pOutput->as.tMessage.pParts[0].as.tSource.sMimeType = xllm__dup_cstr("text/plain");
            pOutput->as.tMessage.pParts[0].as.tSource.as.sText = xllm__dup_cstr(sMessageText);
        }
    }

    if ( iToolCallCount > 0u ) {
        size_t i;
        for ( i = 0; i < iToolCallCount; ++i ) {
            xvalue tToolCall = xvoArrayGetValue(tToolCalls, (uint32)i);
            xvalue tFunction = xllm__json_table_get(tToolCall, "function");
            const char *sCallId = xllm__json_table_get_text(tToolCall, "id");
            const char *sToolName = xllm__json_table_get_text(tFunction, "name");
            const char *sArguments = xllm__json_table_get_text(tFunction, "arguments");
            xllm_output_item *pOutput = &pResponse->pOutputs[iOutputIndex++];

            pOutput->eKind = XLLM_OUTPUT_TOOL_CALL;
            pOutput->as.tToolCall.sCallId = xllm__dup_cstr(sCallId);
            pOutput->as.tToolCall.sToolId = xllm__dup_cstr(sToolName);
            pOutput->as.tToolCall.sToolName = xllm__dup_cstr(sToolName);
            pOutput->as.tToolCall.sArgumentsJson = xllm__dup_cstr(sArguments ? sArguments : "{}");
        }
    }

    if ( sRefusalText && sRefusalText[0] ) {
        xllm_output_item *pOutput = &pResponse->pOutputs[iOutputIndex++];
        pOutput->eKind = XLLM_OUTPUT_REFUSAL;
        pOutput->as.tRefusal.sText = xllm__dup_cstr(sRefusalText);
        pResponse->tRefusal.sText = xllm__dup_cstr(sRefusalText);
        pResponse->eStatus = XLLM_STATUS_REFUSED;
    } else if ( sFinishReason && strcmp(sFinishReason, "tool_calls") == 0 ) {
        pResponse->eStatus = XLLM_STATUS_TOOL_CALL_REQUIRED;
    } else {
        pResponse->eStatus = XLLM_STATUS_COMPLETED;
    }

    tUsage = xllm__json_table_get(tRoot, "usage");
    if ( tUsage && xvoType(tUsage) == XVO_DT_TABLE ) {
        xvalue tPromptDetails = xllm__json_table_get(tUsage, "prompt_tokens_details");
        xvalue tCompletionDetails = xllm__json_table_get(tUsage, "completion_tokens_details");
        pResponse->tUsage.uInputTokens = xllm__json_table_get_u32(tUsage, "prompt_tokens");
        pResponse->tUsage.uOutputTokens = xllm__json_table_get_u32(tUsage, "completion_tokens");
        if ( tPromptDetails && xvoType(tPromptDetails) == XVO_DT_TABLE ) {
            pResponse->tUsage.uCachedInputTokens = xllm__json_table_get_u32(tPromptDetails, "cached_tokens");
        }
        if ( tCompletionDetails && xvoType(tCompletionDetails) == XVO_DT_TABLE ) {
            pResponse->tUsage.uReasoningTokens = xllm__json_table_get_u32(tCompletionDetails, "reasoning_tokens");
        }
    }

    if ( xllm__generation_params_clone(&pResponse->tEffectiveParams.tGeneration, &pProfile->tDefaults.tGeneration) != XRT_NET_OK ) {
        xllm_response_free(pResponse);
        pResponse = NULL;
        goto fail;
    }
    if ( xllm__reasoning_options_clone(&pResponse->tEffectiveParams.tReasoning, &pProfile->tDefaults.tReasoning) != XRT_NET_OK ) {
        xllm_response_free(pResponse);
        pResponse = NULL;
        goto fail;
    }
    if ( xllm__response_format_clone(&pResponse->tEffectiveParams.tResponseFormat, &pProfile->tDefaults.tResponseFormat) != XRT_NET_OK ) {
        xllm_response_free(pResponse);
        pResponse = NULL;
        goto fail;
    }

    if ( pRequest->tGeneration.tTemperature.bSet ) {
        pResponse->tEffectiveParams.tGeneration.tTemperature = pRequest->tGeneration.tTemperature;
    }
    if ( pRequest->tGeneration.tTopP.bSet ) {
        pResponse->tEffectiveParams.tGeneration.tTopP = pRequest->tGeneration.tTopP;
    }
    if ( pRequest->tGeneration.tMaxOutputTokens.bSet ) {
        pResponse->tEffectiveParams.tGeneration.tMaxOutputTokens = pRequest->tGeneration.tMaxOutputTokens;
    }
    if ( pRequest->tGeneration.tSeed.bSet ) {
        pResponse->tEffectiveParams.tGeneration.tSeed = pRequest->tGeneration.tSeed;
    }
    if ( pRequest->tGeneration.iStopCount > 0u ) {
        xllm__generation_params_reset(&pResponse->tEffectiveParams.tGeneration);
        if ( xllm__generation_params_clone(&pResponse->tEffectiveParams.tGeneration, &pRequest->tGeneration) != XRT_NET_OK ) {
            xllm_response_free(pResponse);
            pResponse = NULL;
            goto fail;
        }
    }
    if ( pRequest->tReasoning.tEnabled.bSet || pRequest->tReasoning.eLevel != XLLM_REASONING_DEFAULT ||
         pRequest->tReasoning.tBudgetTokens.bSet || pRequest->tReasoning.tExposeThinking.bSet ) {
        xllm__reasoning_options_reset(&pResponse->tEffectiveParams.tReasoning);
        if ( xllm__reasoning_options_clone(&pResponse->tEffectiveParams.tReasoning, &pRequest->tReasoning) != XRT_NET_OK ) {
            xllm_response_free(pResponse);
            pResponse = NULL;
            goto fail;
        }
    }
    if ( pRequest->tResponseFormat.eKind != XLLM_RESPONSE_TEXT ||
         pRequest->tResponseFormat.sSchemaName ||
         pRequest->tResponseFormat.tJsonSchema ||
         pRequest->tResponseFormat.tVendorExtra ) {
        xllm__response_format_reset(&pResponse->tEffectiveParams.tResponseFormat);
        if ( xllm__response_format_clone(&pResponse->tEffectiveParams.tResponseFormat, &pRequest->tResponseFormat) != XRT_NET_OK ) {
            xllm_response_free(pResponse);
            pResponse = NULL;
            goto fail;
        }
    }
    pResponse->tEffectiveParams.eStreamMode = XLLM_STREAM_OFF;
    pResponse->tRaw = tRoot;

    *ppResponse = pResponse;
    xllm__free_cstr(&sMessageText);
    xllm__free_cstr(&sRefusalText);
    if ( tJsonValue ) {
        xvoUnref(tJsonValue);
    }
    return XRT_NET_OK;

fail:
    xllm__free_cstr(&sMessageText);
    xllm__free_cstr(&sRefusalText);
    if ( tJsonValue ) {
        xvoUnref(tJsonValue);
    }
    return XRT_NET_ERROR;
}

static int xllm__append_owned_text(char **psTarget, const char *sDelta)
{
    size_t iOldLen;
    size_t iDeltaLen;
    char *sNew;

    if ( !psTarget || !sDelta || !sDelta[0] ) {
        return XRT_NET_OK;
    }

    iOldLen = (*psTarget) ? strlen(*psTarget) : 0u;
    iDeltaLen = strlen(sDelta);
    sNew = (char *)xrtRealloc(*psTarget, iOldLen + iDeltaLen + 1u);
    if ( !sNew ) {
        return XRT_NET_ERROR;
    }

    memcpy(sNew + iOldLen, sDelta, iDeltaLen + 1u);
    *psTarget = sNew;
    return XRT_NET_OK;
}

static int xllm__openai_fill_effective_params(
    xllm_effective_params *pOut,
    const xllm_profile *pProfile,
    const xllm_request *pRequest,
    xllm_stream_mode eStreamMode
)
{
    if ( !pOut || !pProfile || !pRequest ) {
        return XRT_NET_ERROR;
    }

    memset(pOut, 0, sizeof(*pOut));
    if ( xllm__generation_params_clone(&pOut->tGeneration, &pProfile->tDefaults.tGeneration) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( xllm__reasoning_options_clone(&pOut->tReasoning, &pProfile->tDefaults.tReasoning) != XRT_NET_OK ) {
        xllm__generation_params_reset(&pOut->tGeneration);
        return XRT_NET_ERROR;
    }
    if ( xllm__response_format_clone(&pOut->tResponseFormat, &pProfile->tDefaults.tResponseFormat) != XRT_NET_OK ) {
        xllm__generation_params_reset(&pOut->tGeneration);
        xllm__reasoning_options_reset(&pOut->tReasoning);
        return XRT_NET_ERROR;
    }

    if ( pRequest->tGeneration.tTemperature.bSet ) {
        pOut->tGeneration.tTemperature = pRequest->tGeneration.tTemperature;
    }
    if ( pRequest->tGeneration.tTopP.bSet ) {
        pOut->tGeneration.tTopP = pRequest->tGeneration.tTopP;
    }
    if ( pRequest->tGeneration.tMaxOutputTokens.bSet ) {
        pOut->tGeneration.tMaxOutputTokens = pRequest->tGeneration.tMaxOutputTokens;
    }
    if ( pRequest->tGeneration.tSeed.bSet ) {
        pOut->tGeneration.tSeed = pRequest->tGeneration.tSeed;
    }
    if ( pRequest->tGeneration.iStopCount > 0u ) {
        xllm__generation_params_reset(&pOut->tGeneration);
        if ( xllm__generation_params_clone(&pOut->tGeneration, &pRequest->tGeneration) != XRT_NET_OK ) {
            xllm__generation_params_reset(&pOut->tGeneration);
            xllm__reasoning_options_reset(&pOut->tReasoning);
            xllm__response_format_reset(&pOut->tResponseFormat);
            return XRT_NET_ERROR;
        }
    }
    if ( pRequest->tReasoning.tEnabled.bSet || pRequest->tReasoning.eLevel != XLLM_REASONING_DEFAULT ||
         pRequest->tReasoning.tBudgetTokens.bSet || pRequest->tReasoning.tExposeThinking.bSet ) {
        xllm__reasoning_options_reset(&pOut->tReasoning);
        if ( xllm__reasoning_options_clone(&pOut->tReasoning, &pRequest->tReasoning) != XRT_NET_OK ) {
            xllm__generation_params_reset(&pOut->tGeneration);
            xllm__reasoning_options_reset(&pOut->tReasoning);
            xllm__response_format_reset(&pOut->tResponseFormat);
            return XRT_NET_ERROR;
        }
    }
    if ( pRequest->tResponseFormat.eKind != XLLM_RESPONSE_TEXT ||
         pRequest->tResponseFormat.sSchemaName ||
         pRequest->tResponseFormat.tJsonSchema ||
         pRequest->tResponseFormat.tVendorExtra ) {
        xllm__response_format_reset(&pOut->tResponseFormat);
        if ( xllm__response_format_clone(&pOut->tResponseFormat, &pRequest->tResponseFormat) != XRT_NET_OK ) {
            xllm__generation_params_reset(&pOut->tGeneration);
            xllm__reasoning_options_reset(&pOut->tReasoning);
            xllm__response_format_reset(&pOut->tResponseFormat);
            return XRT_NET_ERROR;
        }
    }

    pOut->eStreamMode = eStreamMode;
    return XRT_NET_OK;
}

static int xllm__openai_stream_dispatch(xllm__openai_stream_context *pCtx, xllm_event *pEvent)
{
    if ( !pCtx ) {
        return XRT_NET_ERROR;
    }

    if ( pCtx->pOptions && pCtx->pOptions->pCancelToken &&
         xllm_cancel_token_is_cancelled(pCtx->pOptions->pCancelToken) ) {
        pCtx->bCancelled = true;
        return XRT_NET_CANCELLED;
    }

    if ( !pCtx->pOptions || !pCtx->pOptions->pfnOnEvent ) {
        return XRT_NET_OK;
    }

    if ( !pCtx->pOptions->pfnOnEvent(pEvent, pCtx->pOptions->pUserData) ) {
        pCtx->bCancelled = true;
        return XRT_NET_CANCELLED;
    }

    return XRT_NET_OK;
}

static int xllm__openai_stream_ensure_response(xllm__openai_stream_context *pCtx)
{
    xllm_response *pResponse;

    if ( !pCtx ) {
        return XRT_NET_ERROR;
    }
    if ( pCtx->pResponse ) {
        return XRT_NET_OK;
    }

    pResponse = (xllm_response *)xrtCalloc(1, sizeof(*pResponse));
    if ( !pResponse ) {
        return XRT_NET_ERROR;
    }

    pResponse->sProvider = xllm__dup_cstr(
        (pCtx->pProfile && pCtx->pProfile->sProvider) ? pCtx->pProfile->sProvider : "openai_compat"
    );
    pResponse->sProfileId = xllm__dup_cstr(pCtx->pProfile ? pCtx->pProfile->sId : NULL);
    pResponse->sModel = xllm__dup_cstr(pCtx->sSelectedModel);
    pResponse->eStatus = XLLM_STATUS_INCOMPLETE;
    if ( xllm__openai_fill_effective_params(
            &pResponse->tEffectiveParams,
            pCtx->pProfile,
            pCtx->pRequest,
            (pCtx->pOptions ? pCtx->pOptions->eStreamMode : XLLM_STREAM_PREFER)
         ) != XRT_NET_OK ) {
        xllm_response_free(pResponse);
        return XRT_NET_ERROR;
    }

    pCtx->pResponse = pResponse;
    return XRT_NET_OK;
}

static int xllm__openai_stream_emit_start(xllm__openai_stream_context *pCtx)
{
    xllm_event tEvent;

    if ( !pCtx || pCtx->bStartEmitted ) {
        return XRT_NET_OK;
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_START;
    tEvent.as.tStart.sResponseId = pCtx->pResponse ? pCtx->pResponse->sId : NULL;
    tEvent.as.tStart.sModel = (pCtx->pResponse && pCtx->pResponse->sModel) ? pCtx->pResponse->sModel : pCtx->sSelectedModel;
    if ( xllm__openai_stream_dispatch(pCtx, &tEvent) != XRT_NET_OK ) {
        return XRT_NET_CANCELLED;
    }

    pCtx->bStartEmitted = true;
    return XRT_NET_OK;
}

static int xllm__openai_stream_append_output(
    xllm__openai_stream_context *pCtx,
    xllm_output_kind eKind,
    size_t *piIndex
)
{
    xllm_output_item tOutput;

    if ( !pCtx || !piIndex ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_stream_ensure_response(pCtx) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    memset(&tOutput, 0, sizeof(tOutput));
    tOutput.eKind = eKind;
    if ( xllm__append_buffer(
            (void **)&pCtx->pResponse->pOutputs,
            sizeof(tOutput),
            &pCtx->pResponse->iOutputCount,
            &pCtx->iOutputCapacity,
            &tOutput
         ) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    *piIndex = pCtx->pResponse->iOutputCount - 1u;
    return XRT_NET_OK;
}

static int xllm__openai_stream_emit_output_begin(
    xllm__openai_stream_context *pCtx,
    size_t iOutputIndex,
    xllm_output_kind eKind
)
{
    xllm_event tEvent;

    if ( xllm__openai_stream_emit_start(pCtx) != XRT_NET_OK ) {
        return XRT_NET_CANCELLED;
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_OUTPUT_BEGIN;
    tEvent.uOutputIndex = (uint32)iOutputIndex;
    tEvent.as.tOutputBegin.eKind = eKind;
    return xllm__openai_stream_dispatch(pCtx, &tEvent);
}

static int xllm__openai_stream_emit_output_end(xllm__openai_stream_context *pCtx, size_t iOutputIndex)
{
    xllm_event tEvent;

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_OUTPUT_END;
    tEvent.uOutputIndex = (uint32)iOutputIndex;
    return xllm__openai_stream_dispatch(pCtx, &tEvent);
}

static int xllm__openai_stream_ensure_message_output(
    xllm__openai_stream_context *pCtx,
    xllm_output_item **ppOutput
)
{
    xllm_output_item *pOutput;

    if ( !pCtx || !ppOutput ) {
        return XRT_NET_ERROR;
    }

    if ( pCtx->iMessageOutputIndex != (size_t)-1 ) {
        *ppOutput = &pCtx->pResponse->pOutputs[pCtx->iMessageOutputIndex];
        return XRT_NET_OK;
    }

    if ( xllm__openai_stream_append_output(pCtx, XLLM_OUTPUT_MESSAGE, &pCtx->iMessageOutputIndex) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    pOutput = &pCtx->pResponse->pOutputs[pCtx->iMessageOutputIndex];
    pOutput->as.tMessage.iPartCount = 1u;
    pOutput->as.tMessage.pParts = (xllm_content_part *)xrtCalloc(1, sizeof(xllm_content_part));
    if ( !pOutput->as.tMessage.pParts ) {
        return XRT_NET_ERROR;
    }
    pOutput->as.tMessage.pParts[0].eKind = XLLM_PART_TEXT;
    pOutput->as.tMessage.pParts[0].as.tSource.eKind = XLLM_SOURCE_INLINE_TEXT;
    pOutput->as.tMessage.pParts[0].as.tSource.sMimeType = xllm__dup_cstr("text/plain");
    pOutput->as.tMessage.pParts[0].as.tSource.as.sText = xllm__dup_cstr("");
    if ( !pOutput->as.tMessage.pParts[0].as.tSource.sMimeType ||
         !pOutput->as.tMessage.pParts[0].as.tSource.as.sText ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_stream_emit_output_begin(pCtx, pCtx->iMessageOutputIndex, XLLM_OUTPUT_MESSAGE) != XRT_NET_OK ) {
        return XRT_NET_CANCELLED;
    }

    *ppOutput = pOutput;
    return XRT_NET_OK;
}

static int xllm__openai_stream_append_text(xllm__openai_stream_context *pCtx, const char *sDelta)
{
    xllm_output_item *pOutput;
    xllm_event tEvent;

    if ( !pCtx || !sDelta || !sDelta[0] ) {
        return XRT_NET_OK;
    }

    if ( xllm__openai_stream_ensure_message_output(pCtx, &pOutput) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( xllm__append_owned_text((char **)&pOutput->as.tMessage.pParts[0].as.tSource.as.sText, sDelta) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_TEXT_DELTA;
    tEvent.uOutputIndex = (uint32)pCtx->iMessageOutputIndex;
    tEvent.as.tTextDelta.sText = sDelta;
    return xllm__openai_stream_dispatch(pCtx, &tEvent);
}

static int xllm__openai_stream_ensure_refusal_output(
    xllm__openai_stream_context *pCtx,
    xllm_output_item **ppOutput
)
{
    xllm_output_item *pOutput;

    if ( !pCtx || !ppOutput ) {
        return XRT_NET_ERROR;
    }

    if ( pCtx->iRefusalOutputIndex != (size_t)-1 ) {
        *ppOutput = &pCtx->pResponse->pOutputs[pCtx->iRefusalOutputIndex];
        return XRT_NET_OK;
    }

    if ( xllm__openai_stream_append_output(pCtx, XLLM_OUTPUT_REFUSAL, &pCtx->iRefusalOutputIndex) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    pOutput = &pCtx->pResponse->pOutputs[pCtx->iRefusalOutputIndex];
    pOutput->as.tRefusal.sText = xllm__dup_cstr("");
    pCtx->pResponse->tRefusal.sText = xllm__dup_cstr("");
    if ( !pOutput->as.tRefusal.sText || !pCtx->pResponse->tRefusal.sText ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_stream_emit_output_begin(pCtx, pCtx->iRefusalOutputIndex, XLLM_OUTPUT_REFUSAL) != XRT_NET_OK ) {
        return XRT_NET_CANCELLED;
    }

    *ppOutput = pOutput;
    return XRT_NET_OK;
}

static int xllm__openai_stream_append_refusal(xllm__openai_stream_context *pCtx, const char *sText)
{
    xllm_output_item *pOutput;
    xllm_event tEvent;

    if ( !pCtx || !sText || !sText[0] ) {
        return XRT_NET_OK;
    }

    if ( xllm__openai_stream_ensure_refusal_output(pCtx, &pOutput) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( xllm__append_owned_text((char **)&pOutput->as.tRefusal.sText, sText) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }
    if ( xllm__append_owned_text((char **)&pCtx->pResponse->tRefusal.sText, sText) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_REFUSAL;
    tEvent.uOutputIndex = (uint32)pCtx->iRefusalOutputIndex;
    tEvent.as.tRefusal.tRefusal = pOutput->as.tRefusal;
    return xllm__openai_stream_dispatch(pCtx, &tEvent);
}

static int xllm__openai_stream_ensure_tool_output_slot(
    xllm__openai_stream_context *pCtx,
    size_t iToolIndex,
    xllm_output_item **ppOutput,
    size_t *piOutputIndex
)
{
    xllm_output_item *pOutput;
    size_t *pNew;
    size_t i;

    if ( !pCtx || !ppOutput || !piOutputIndex ) {
        return XRT_NET_ERROR;
    }

    if ( iToolIndex >= pCtx->iToolOutputIndexCount ) {
        size_t iNewCount = iToolIndex + 1u;
        if ( iNewCount > pCtx->iToolOutputIndexCapacity ) {
            size_t iNewCap = pCtx->iToolOutputIndexCapacity ? pCtx->iToolOutputIndexCapacity : 4u;
            while ( iNewCap < iNewCount ) {
                iNewCap *= 2u;
            }
            pNew = (size_t *)xrtRealloc(pCtx->pToolOutputIndices, iNewCap * sizeof(size_t));
            if ( !pNew ) {
                return XRT_NET_ERROR;
            }
            pCtx->pToolOutputIndices = pNew;
            pCtx->iToolOutputIndexCapacity = iNewCap;
        }

        for ( i = pCtx->iToolOutputIndexCount; i < iNewCount; ++i ) {
            pCtx->pToolOutputIndices[i] = (size_t)-1;
        }
        pCtx->iToolOutputIndexCount = iNewCount;
    }

    if ( pCtx->pToolOutputIndices[iToolIndex] == (size_t)-1 ) {
        size_t iOutputIndex;
        if ( xllm__openai_stream_append_output(pCtx, XLLM_OUTPUT_TOOL_CALL, &iOutputIndex) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        pCtx->pToolOutputIndices[iToolIndex] = iOutputIndex;
        pOutput = &pCtx->pResponse->pOutputs[iOutputIndex];
        pOutput->as.tToolCall.sArgumentsJson = xllm__dup_cstr("");
        if ( !pOutput->as.tToolCall.sArgumentsJson ) {
            return XRT_NET_ERROR;
        }

        if ( xllm__openai_stream_emit_output_begin(pCtx, iOutputIndex, XLLM_OUTPUT_TOOL_CALL) != XRT_NET_OK ) {
            return XRT_NET_CANCELLED;
        }
    }

    *piOutputIndex = pCtx->pToolOutputIndices[iToolIndex];
    *ppOutput = &pCtx->pResponse->pOutputs[*piOutputIndex];
    return XRT_NET_OK;
}

static int xllm__openai_stream_append_tool_delta(
    xllm__openai_stream_context *pCtx,
    size_t iToolIndex,
    const char *sCallId,
    const char *sToolNameDelta,
    const char *sArgumentsDelta
)
{
    xllm_output_item *pOutput;
    xllm_event tEvent;
    size_t iOutputIndex;

    if ( !pCtx ) {
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_stream_ensure_tool_output_slot(pCtx, iToolIndex, &pOutput, &iOutputIndex) != XRT_NET_OK ) {
        return XRT_NET_ERROR;
    }

    if ( sCallId && sCallId[0] && !pOutput->as.tToolCall.sCallId ) {
        pOutput->as.tToolCall.sCallId = xllm__dup_cstr(sCallId);
        if ( !pOutput->as.tToolCall.sCallId ) {
            return XRT_NET_ERROR;
        }
    }
    if ( sToolNameDelta && sToolNameDelta[0] ) {
        if ( xllm__append_owned_text((char **)&pOutput->as.tToolCall.sToolName, sToolNameDelta) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
        if ( xllm__append_owned_text((char **)&pOutput->as.tToolCall.sToolId, sToolNameDelta) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
    }
    if ( sArgumentsDelta && sArgumentsDelta[0] ) {
        if ( xllm__append_owned_text((char **)&pOutput->as.tToolCall.sArgumentsJson, sArgumentsDelta) != XRT_NET_OK ) {
            return XRT_NET_ERROR;
        }
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_TOOL_CALL_DELTA;
    tEvent.uOutputIndex = (uint32)iOutputIndex;
    tEvent.as.tToolCallDelta.sCallId = sCallId ? sCallId : pOutput->as.tToolCall.sCallId;
    tEvent.as.tToolCallDelta.sToolId = sToolNameDelta ? sToolNameDelta : NULL;
    tEvent.as.tToolCallDelta.sToolName = sToolNameDelta ? sToolNameDelta : NULL;
    tEvent.as.tToolCallDelta.sArgumentsDelta = sArgumentsDelta;
    return xllm__openai_stream_dispatch(pCtx, &tEvent);
}

static int xllm__openai_stream_apply_usage(xllm__openai_stream_context *pCtx, xvalue tUsage)
{
    xllm_event tEvent;
    xvalue tPromptDetails;
    xvalue tCompletionDetails;

    if ( !pCtx || !pCtx->pResponse || !tUsage || xvoType(tUsage) != XVO_DT_TABLE ) {
        return XRT_NET_OK;
    }

    pCtx->pResponse->tUsage.uInputTokens = xllm__json_table_get_u32(tUsage, "prompt_tokens");
    pCtx->pResponse->tUsage.uOutputTokens = xllm__json_table_get_u32(tUsage, "completion_tokens");
    tPromptDetails = xllm__json_table_get(tUsage, "prompt_tokens_details");
    tCompletionDetails = xllm__json_table_get(tUsage, "completion_tokens_details");
    if ( tPromptDetails && xvoType(tPromptDetails) == XVO_DT_TABLE ) {
        pCtx->pResponse->tUsage.uCachedInputTokens = xllm__json_table_get_u32(tPromptDetails, "cached_tokens");
    }
    if ( tCompletionDetails && xvoType(tCompletionDetails) == XVO_DT_TABLE ) {
        pCtx->pResponse->tUsage.uReasoningTokens = xllm__json_table_get_u32(tCompletionDetails, "reasoning_tokens");
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_USAGE;
    tEvent.as.tUsage.tUsage = pCtx->pResponse->tUsage;
    return xllm__openai_stream_dispatch(pCtx, &tEvent);
}

static int xllm__openai_stream_process_payload(
    xllm__openai_stream_context *pCtx,
    const char *sPayload,
    size_t iPayloadLen
)
{
    xvalue tRoot = NULL;
    xvalue tChoices;
    size_t i;

    if ( !pCtx || !sPayload ) {
        return XRT_NET_ERROR;
    }

    if ( iPayloadLen == 6u && memcmp(sPayload, "[DONE]", 6u) == 0 ) {
        pCtx->bDone = true;
        return XRT_NET_OK;
    }

    tRoot = xrtParseJSON((str)sPayload, iPayloadLen);
    if ( !tRoot || xvoType(tRoot) != XVO_DT_TABLE ) {
        xllm__error_set(pCtx->pError, XLLM_ERROR_PARSE, "failed to parse openai-compatible stream event");
        if ( tRoot ) {
            xvoUnref(tRoot);
        }
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_stream_ensure_response(pCtx) != XRT_NET_OK ) {
        xvoUnref(tRoot);
        return XRT_NET_ERROR;
    }

    if ( !pCtx->pResponse->sId ) {
        const char *sId = xllm__json_table_get_text(tRoot, "id");
        if ( sId ) {
            pCtx->pResponse->sId = xllm__dup_cstr(sId);
        }
    }
    if ( !pCtx->pResponse->sModel ) {
        const char *sModel = xllm__json_table_get_text(tRoot, "model");
        pCtx->pResponse->sModel = xllm__dup_cstr(sModel ? sModel : pCtx->sSelectedModel);
    }

    if ( xllm__openai_stream_emit_start(pCtx) != XRT_NET_OK ) {
        xvoUnref(tRoot);
        return XRT_NET_CANCELLED;
    }
    if ( xllm__openai_stream_apply_usage(pCtx, xllm__json_table_get(tRoot, "usage")) != XRT_NET_OK ) {
        xvoUnref(tRoot);
        return XRT_NET_CANCELLED;
    }

    tChoices = xllm__json_table_get(tRoot, "choices");
    if ( tChoices && xvoType(tChoices) == XVO_DT_ARRAY ) {
        for ( i = 0; i < (size_t)xvoArrayItemCount(tChoices); ++i ) {
            xvalue tChoice = xvoArrayGetValue(tChoices, (uint32)i);
            xvalue tDelta;
            const char *sFinishReason;

            if ( !tChoice || xvoType(tChoice) != XVO_DT_TABLE ) {
                continue;
            }

            sFinishReason = xllm__json_table_get_text(tChoice, "finish_reason");
            if ( sFinishReason && sFinishReason[0] ) {
                xllm__free_cstr((char **)&pCtx->pResponse->sFinishReason);
                pCtx->pResponse->sFinishReason = xllm__dup_cstr(sFinishReason);
            }

            tDelta = xllm__json_table_get(tChoice, "delta");
            if ( tDelta && xvoType(tDelta) == XVO_DT_TABLE ) {
                char *sText = NULL;
                char *sRefusal = NULL;
                xvalue tToolCalls;

                if ( xllm__openai_extract_text_content(xllm__json_table_get(tDelta, "content"), &sText, &sRefusal) != XRT_NET_OK ) {
                    xllm__error_set(pCtx->pError, XLLM_ERROR_PARSE, "failed to parse openai-compatible stream delta");
                    xllm__free_cstr(&sText);
                    xllm__free_cstr(&sRefusal);
                    xvoUnref(tRoot);
                    return XRT_NET_ERROR;
                }

                if ( !sRefusal ) {
                    const char *sDeltaRefusal = xllm__json_table_get_text(tDelta, "refusal");
                    if ( sDeltaRefusal ) {
                        sRefusal = xllm__dup_cstr(sDeltaRefusal);
                    }
                }

                if ( sText && xllm__openai_stream_append_text(pCtx, sText) != XRT_NET_OK ) {
                    xllm__free_cstr(&sText);
                    xllm__free_cstr(&sRefusal);
                    xvoUnref(tRoot);
                    return pCtx->bCancelled ? XRT_NET_CANCELLED : XRT_NET_ERROR;
                }
                if ( sRefusal && xllm__openai_stream_append_refusal(pCtx, sRefusal) != XRT_NET_OK ) {
                    xllm__free_cstr(&sText);
                    xllm__free_cstr(&sRefusal);
                    xvoUnref(tRoot);
                    return pCtx->bCancelled ? XRT_NET_CANCELLED : XRT_NET_ERROR;
                }

                xllm__free_cstr(&sText);
                xllm__free_cstr(&sRefusal);

                tToolCalls = xllm__json_table_get(tDelta, "tool_calls");
                if ( tToolCalls && xvoType(tToolCalls) == XVO_DT_ARRAY ) {
                    size_t j;
                    for ( j = 0; j < (size_t)xvoArrayItemCount(tToolCalls); ++j ) {
                        xvalue tToolCall = xvoArrayGetValue(tToolCalls, (uint32)j);
                        xvalue tFunction;
                        xvalue tIndexValue;
                        size_t iToolIndex = j;
                        const char *sCallId;
                        const char *sToolName = NULL;
                        const char *sArguments = NULL;

                        if ( !tToolCall || xvoType(tToolCall) != XVO_DT_TABLE ) {
                            continue;
                        }

                        tIndexValue = xllm__json_table_get(tToolCall, "index");
                        if ( tIndexValue && xvoType(tIndexValue) == XVO_DT_INT ) {
                            iToolIndex = (size_t)xvoGetInt(tIndexValue);
                        }

                        sCallId = xllm__json_table_get_text(tToolCall, "id");
                        tFunction = xllm__json_table_get(tToolCall, "function");
                        if ( tFunction && xvoType(tFunction) == XVO_DT_TABLE ) {
                            sToolName = xllm__json_table_get_text(tFunction, "name");
                            sArguments = xllm__json_table_get_text(tFunction, "arguments");
                        }

                        if ( xllm__openai_stream_append_tool_delta(
                                pCtx,
                                iToolIndex,
                                sCallId,
                                sToolName,
                                sArguments
                             ) != XRT_NET_OK ) {
                            xvoUnref(tRoot);
                            return pCtx->bCancelled ? XRT_NET_CANCELLED : XRT_NET_ERROR;
                        }
                    }
                }
            }
        }
    }

    xvoUnref(tRoot);
    return XRT_NET_OK;
}

static int xllm__openai_stream_process_event_block(
    xllm__openai_stream_context *pCtx,
    const char *sEvent,
    size_t iEventLen
)
{
    xllm__json_builder tPayload;
    size_t iOffset = 0u;
    bool bSawData = false;
    int iStatus;

    if ( !pCtx || !sEvent ) {
        return XRT_NET_ERROR;
    }

    memset(&tPayload, 0, sizeof(tPayload));
    while ( iOffset < iEventLen ) {
        size_t iLineStart = iOffset;
        size_t iLineLen;
        const char *sLine;

        while ( iOffset < iEventLen && sEvent[iOffset] != '\n' ) {
            ++iOffset;
        }
        iLineLen = iOffset - iLineStart;
        if ( iOffset < iEventLen && sEvent[iOffset] == '\n' ) {
            ++iOffset;
        }
        if ( iLineLen > 0u && sEvent[iLineStart + iLineLen - 1u] == '\r' ) {
            --iLineLen;
        }
        sLine = sEvent + iLineStart;

        if ( iLineLen == 0u || sLine[0] == ':' ) {
            continue;
        }
        if ( iLineLen >= 5u && memcmp(sLine, "data:", 5u) == 0 ) {
            const char *sData = sLine + 5u;
            size_t iDataLen = iLineLen - 5u;
            while ( iDataLen > 0u && (*sData == ' ' || *sData == '\t') ) {
                ++sData;
                --iDataLen;
            }
            if ( bSawData && !xllm__json_builder_append_char(&tPayload, '\n') ) {
                xllm__json_builder_reset(&tPayload);
                return XRT_NET_ERROR;
            }
            if ( !xllm__json_builder_append_bytes(&tPayload, sData, iDataLen) ) {
                xllm__json_builder_reset(&tPayload);
                return XRT_NET_ERROR;
            }
            bSawData = true;
        }
    }

    if ( !bSawData || !tPayload.pData ) {
        xllm__json_builder_reset(&tPayload);
        return XRT_NET_OK;
    }

    iStatus = xllm__openai_stream_process_payload(pCtx, tPayload.pData, tPayload.iLen);
    xllm__json_builder_reset(&tPayload);
    return iStatus;
}

static int xllm__openai_stream_process_buffer(
    xllm__openai_stream_context *pCtx,
    const char *sBuffer,
    size_t iLen
)
{
    size_t iCursor;

    if ( !pCtx || !sBuffer ) {
        return XRT_NET_ERROR;
    }

    if ( iLen <= pCtx->iParsedBytes ) {
        return XRT_NET_OK;
    }

    iCursor = pCtx->iParsedBytes;
    while ( iCursor < iLen ) {
        size_t i;
        size_t iEventEnd = (size_t)-1;
        size_t iDelimiterLen = 0u;

        for ( i = iCursor; i + 1u < iLen; ++i ) {
            if ( sBuffer[i] == '\n' && sBuffer[i + 1u] == '\n' ) {
                iEventEnd = i;
                iDelimiterLen = 2u;
                break;
            }
            if ( i + 3u < iLen &&
                 sBuffer[i] == '\r' &&
                 sBuffer[i + 1u] == '\n' &&
                 sBuffer[i + 2u] == '\r' &&
                 sBuffer[i + 3u] == '\n' ) {
                iEventEnd = i;
                iDelimiterLen = 4u;
                break;
            }
        }

        if ( iEventEnd == (size_t)-1 ) {
            break;
        }

        if ( xllm__openai_stream_process_event_block(pCtx, sBuffer + iCursor, iEventEnd - iCursor) != XRT_NET_OK ) {
            return pCtx->bCancelled ? XRT_NET_CANCELLED : XRT_NET_ERROR;
        }
        iCursor = iEventEnd + iDelimiterLen;
        pCtx->iParsedBytes = iCursor;
    }

    return pCtx->bCancelled ? XRT_NET_CANCELLED : XRT_NET_OK;
}

static int xllm__openai_stream_finalize_response(xllm__openai_stream_context *pCtx)
{
    size_t i;

    if ( !pCtx || !pCtx->pResponse ) {
        return XRT_NET_OK;
    }

    if ( pCtx->iMessageOutputIndex != (size_t)-1 ) {
        xllm_output_item *pOutput = &pCtx->pResponse->pOutputs[pCtx->iMessageOutputIndex];
        xllm_content_part *pPart = &pOutput->as.tMessage.pParts[0];
        const char *sText = pPart->as.tSource.as.sText;

        xllm__free_cstr((char **)&pCtx->pResponse->sVisibleText);
        pCtx->pResponse->sVisibleText = xllm__dup_cstr(sText);

        if ( pCtx->pRequest->tResponseFormat.eKind != XLLM_RESPONSE_TEXT && sText && sText[0] ) {
            if ( xllm__json_text_is_valid_json(sText) ) {
                xvalue tJsonValue = xrtParseJSON((str)sText, strlen(sText));
                if ( tJsonValue ) {
                    xllm__content_part_free(pPart);
                    memset(pPart, 0, sizeof(*pPart));
                    pPart->eKind = XLLM_PART_JSON;
                    pPart->as.tJsonValue = tJsonValue;
                }
            } else if ( !pCtx->pOptions || !pCtx->pOptions->bBestEffortStructuredOutput ) {
                xllm__error_set(pCtx->pError, XLLM_ERROR_PARSE, "structured output response is not valid json");
                return XRT_NET_ERROR;
            }
        }
    }

    if ( !pCtx->pResponse->sFinishReason ) {
        pCtx->pResponse->sFinishReason = xllm__dup_cstr(
            pCtx->bCancelled ? "cancelled" : (pCtx->bDone ? "stop" : "incomplete")
        );
    }

    if ( pCtx->bCancelled ) {
        pCtx->pResponse->eStatus = XLLM_STATUS_CANCELLED;
    } else if ( pCtx->pResponse->tRefusal.sText && pCtx->pResponse->tRefusal.sText[0] ) {
        pCtx->pResponse->eStatus = XLLM_STATUS_REFUSED;
    } else if ( pCtx->pResponse->sFinishReason && strcmp(pCtx->pResponse->sFinishReason, "tool_calls") == 0 ) {
        pCtx->pResponse->eStatus = XLLM_STATUS_TOOL_CALL_REQUIRED;
    } else if ( pCtx->bDone ) {
        pCtx->pResponse->eStatus = XLLM_STATUS_COMPLETED;
    } else {
        pCtx->pResponse->eStatus = XLLM_STATUS_INCOMPLETE;
    }

    if ( pCtx->pOptions && pCtx->pOptions->pfnOnEvent ) {
        for ( i = 0; i < pCtx->pResponse->iOutputCount; ++i ) {
            xllm_output_item *pOutput = &pCtx->pResponse->pOutputs[i];

            if ( pOutput->eKind == XLLM_OUTPUT_TOOL_CALL ) {
                xllm_event tToolReady;
                if ( !pOutput->as.tToolCall.sArgumentsJson || !pOutput->as.tToolCall.sArgumentsJson[0] ) {
                    xllm__free_cstr((char **)&pOutput->as.tToolCall.sArgumentsJson);
                    pOutput->as.tToolCall.sArgumentsJson = xllm__dup_cstr("{}");
                }
                memset(&tToolReady, 0, sizeof(tToolReady));
                tToolReady.eType = XLLM_EVENT_TOOL_CALL_READY;
                tToolReady.uOutputIndex = (uint32)i;
                tToolReady.as.tToolCallReady.tToolCall = pOutput->as.tToolCall;
                if ( xllm__openai_stream_dispatch(pCtx, &tToolReady) != XRT_NET_OK ) {
                    return XRT_NET_CANCELLED;
                }
            }

            if ( xllm__openai_stream_emit_output_end(pCtx, i) != XRT_NET_OK ) {
                return XRT_NET_CANCELLED;
            }
        }

        {
            xllm_event tEnd;
            memset(&tEnd, 0, sizeof(tEnd));
            tEnd.eType = XLLM_EVENT_END;
            if ( xllm__openai_stream_dispatch(pCtx, &tEnd) != XRT_NET_OK ) {
                return XRT_NET_CANCELLED;
            }
        }
    }

    return XRT_NET_OK;
}

static int xllm__openai_build_chat_body(
    xllm__json_builder *pBody,
    const xllm_request *pRequest,
    const char *sModel,
    bool bStream,
    xllm_error *pError
)
{
    if ( !pBody || !pRequest || !sModel ) {
        return XRT_NET_ERROR;
    }

    if ( !xllm__json_builder_append_char(pBody, '{') ) return XRT_NET_ERROR;
    if ( !xllm__json_builder_append_cstr(pBody, "\"model\":") ) return XRT_NET_ERROR;
    if ( !xllm__json_builder_append_escaped(pBody, sModel) ) return XRT_NET_ERROR;
    if ( !xllm__json_builder_append_cstr(pBody, bStream ? ",\"stream\":true," : ",\"stream\":false,") ) return XRT_NET_ERROR;
    if ( xllm__openai_append_context_messages(pBody, pRequest, pError) != XRT_NET_OK ) return XRT_NET_ERROR;

    if ( pRequest->tGeneration.tTemperature.bSet ) {
        if ( !xllm__json_builder_append_cstr(pBody, ",\"temperature\":") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_f64(pBody, pRequest->tGeneration.tTemperature.fValue) ) return XRT_NET_ERROR;
    }
    if ( pRequest->tGeneration.tTopP.bSet ) {
        if ( !xllm__json_builder_append_cstr(pBody, ",\"top_p\":") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_f64(pBody, pRequest->tGeneration.tTopP.fValue) ) return XRT_NET_ERROR;
    }
    if ( pRequest->tGeneration.tMaxOutputTokens.bSet ) {
        if ( !xllm__json_builder_append_cstr(pBody, ",\"max_tokens\":") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_u32(pBody, pRequest->tGeneration.tMaxOutputTokens.iValue) ) return XRT_NET_ERROR;
    }
    if ( pRequest->tGeneration.tSeed.bSet ) {
        if ( !xllm__json_builder_append_cstr(pBody, ",\"seed\":") ) return XRT_NET_ERROR;
        if ( !xllm__json_builder_append_u32(pBody, pRequest->tGeneration.tSeed.iValue) ) return XRT_NET_ERROR;
    }
    if ( pRequest->iToolCount > 0u ) {
        if ( xllm__openai_append_tools(pBody, pRequest) != XRT_NET_OK ) return XRT_NET_ERROR;
        if ( xllm__openai_append_tool_policy(pBody, pRequest) != XRT_NET_OK ) return XRT_NET_ERROR;
    }
    if ( xllm__openai_append_response_format(pBody, &pRequest->tResponseFormat) != XRT_NET_OK ) return XRT_NET_ERROR;
    if ( bStream ) {
        if ( !xllm__json_builder_append_cstr(pBody, ",\"stream_options\":{\"include_usage\":true}") ) return XRT_NET_ERROR;
    }
    if ( !xllm__json_builder_append_char(pBody, '}') ) return XRT_NET_ERROR;

    return XRT_NET_OK;
}

static int xllm__openai_emit_synthetic_events(const xllm_response *pResponse, const xllm_call_options *pOptions)
{
    xllm_event tEvent;
    size_t i;

    if ( !pResponse || !pOptions || !pOptions->pfnOnEvent ) {
        return XRT_NET_OK;
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_START;
    tEvent.bSynthetic = true;
    tEvent.as.tStart.sResponseId = pResponse->sId;
    tEvent.as.tStart.sModel = pResponse->sModel;
    if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
        return XRT_NET_CANCELLED;
    }

    for ( i = 0; i < pResponse->iOutputCount; ++i ) {
        const xllm_output_item *pOutput = &pResponse->pOutputs[i];

        if ( pOptions->pCancelToken && xllm_cancel_token_is_cancelled(pOptions->pCancelToken) ) {
            return XRT_NET_CANCELLED;
        }

        memset(&tEvent, 0, sizeof(tEvent));
        tEvent.eType = XLLM_EVENT_OUTPUT_BEGIN;
        tEvent.bSynthetic = true;
        tEvent.uOutputIndex = (uint32)i;
        tEvent.as.tOutputBegin.eKind = pOutput->eKind;
        if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
            return XRT_NET_CANCELLED;
        }

        switch ( pOutput->eKind ) {
            case XLLM_OUTPUT_MESSAGE:
                if ( pOutput->as.tMessage.iPartCount > 0u ) {
                    size_t j;
                    for ( j = 0; j < pOutput->as.tMessage.iPartCount; ++j ) {
                        const xllm_content_part *pPart = &pOutput->as.tMessage.pParts[j];
                        if ( pPart->eKind == XLLM_PART_TEXT &&
                             pPart->as.tSource.eKind == XLLM_SOURCE_INLINE_TEXT ) {
                            memset(&tEvent, 0, sizeof(tEvent));
                            tEvent.eType = XLLM_EVENT_TEXT_DELTA;
                            tEvent.bSynthetic = true;
                            tEvent.uOutputIndex = (uint32)i;
                            tEvent.as.tTextDelta.sText = pPart->as.tSource.as.sText;
                            if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
                                return XRT_NET_CANCELLED;
                            }
                        }
                    }
                }
                break;
            case XLLM_OUTPUT_TOOL_CALL:
                memset(&tEvent, 0, sizeof(tEvent));
                tEvent.eType = XLLM_EVENT_TOOL_CALL_READY;
                tEvent.bSynthetic = true;
                tEvent.uOutputIndex = (uint32)i;
                tEvent.as.tToolCallReady.tToolCall = pOutput->as.tToolCall;
                if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
                    return XRT_NET_CANCELLED;
                }
                break;
            case XLLM_OUTPUT_REFUSAL:
                memset(&tEvent, 0, sizeof(tEvent));
                tEvent.eType = XLLM_EVENT_REFUSAL;
                tEvent.bSynthetic = true;
                tEvent.uOutputIndex = (uint32)i;
                tEvent.as.tRefusal.tRefusal = pOutput->as.tRefusal;
                if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
                    return XRT_NET_CANCELLED;
                }
                break;
            default:
                break;
        }

        memset(&tEvent, 0, sizeof(tEvent));
        tEvent.eType = XLLM_EVENT_OUTPUT_END;
        tEvent.bSynthetic = true;
        tEvent.uOutputIndex = (uint32)i;
        if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
            return XRT_NET_CANCELLED;
        }
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_USAGE;
    tEvent.bSynthetic = true;
    tEvent.as.tUsage.tUsage = pResponse->tUsage;
    if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
        return XRT_NET_CANCELLED;
    }

    memset(&tEvent, 0, sizeof(tEvent));
    tEvent.eType = XLLM_EVENT_END;
    tEvent.bSynthetic = true;
    if ( !pOptions->pfnOnEvent(&tEvent, pOptions->pUserData) ) {
        return XRT_NET_CANCELLED;
    }

    return XRT_NET_OK;
}

static int32 xllm__openai_compat_chat_stream(
    void *pCtx,
    const xllm_profile *pProfile,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse,
    xllm_error *pError
)
{
    xllm_runtime *pRuntime = (xllm_runtime *)pCtx;
    xllm__json_builder tBody;
    xllm__openai_stream_context tStream;
    xhttprequest tHttpRequest;
    xhttpresponse *pHttpResponse = NULL;
    xllm_response *pResponse = NULL;
    char *sBody = NULL;
    char *sUrl = NULL;
    const char *sModel;
    const char *sRequestId = NULL;
    const char *sContentType = NULL;
    bool bMultimodal = false;
    bool bTreatAsSse = false;
    bool bParsedSse = false;
    int iStatus = XRT_NET_ERROR;
    xnet_result iNetStatus = XRT_NET_ERROR;
    xvalue tRoot = NULL;

    if ( !pProfile || !pRequest || !ppResponse ) {
        return XRT_NET_ERROR;
    }

    *ppResponse = NULL;
    memset(&tBody, 0, sizeof(tBody));
    memset(&tStream, 0, sizeof(tStream));
    xrtHttpRequestInit(&tHttpRequest);
    tStream.pProfile = pProfile;
    tStream.pRequest = pRequest;
    tStream.pOptions = pOptions;
    tStream.pError = pError;
    tStream.iMessageOutputIndex = (size_t)-1;
    tStream.iRefusalOutputIndex = (size_t)-1;

    sModel = xllm__openai_select_model(pProfile, pRequest, &bMultimodal);
    tStream.sSelectedModel = sModel;
    if ( !sModel || !sModel[0] ) {
        xllm__error_set(pError, XLLM_ERROR_MODEL_NOT_FOUND, "no model bound for openai-compatible request");
        return XRT_NET_ERROR;
    }
    if ( bMultimodal ) {
        xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_CAPABILITY, "openai-compatible adapter multimodal input is not implemented yet");
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_build_chat_body(&tBody, pRequest, sModel, true, pError) != XRT_NET_OK ) goto fail;
    sBody = xllm__json_builder_detach(&tBody);
    if ( !sBody ) goto fail;

    sUrl = xllm__openai_build_url(pProfile->sBaseUrl);
    if ( !sUrl ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "openai-compatible profile missing base url");
        goto fail;
    }

    if ( !xrtHttpRequestSetMethod(&tHttpRequest, "POST") ) goto fail;
    if ( !xrtHttpRequestSetURL(&tHttpRequest, sUrl) ) goto fail;
    if ( !xrtHttpRequestSetBodyCopy(&tHttpRequest, sBody, strlen(sBody), "application/json") ) goto fail;
    if ( xllm__openai_fill_request_headers(&tHttpRequest, pProfile) != XRT_NET_OK ) goto fail;
    if ( !xrtHttpRequestSetHeader(&tHttpRequest, "Accept", "text/event-stream") ) goto fail;
    xllm__openai_apply_transport(&tHttpRequest, pRuntime, pProfile, pOptions);

    pHttpResponse = xrtHttpExecuteSync(NULL, &tHttpRequest, &iNetStatus);
    if ( !pHttpResponse ) {
        if ( iNetStatus == XRT_NET_TIMEOUT ) {
            xllm__error_set(pError, XLLM_ERROR_TIMEOUT, "openai-compatible stream request timed out");
            iStatus = XRT_NET_TIMEOUT;
        } else if ( iNetStatus == XRT_NET_CANCELLED ) {
            xllm__error_set(pError, XLLM_ERROR_CANCELLED, "openai-compatible stream request cancelled");
            iStatus = XRT_NET_CANCELLED;
        } else {
            xllm__error_set(pError, XLLM_ERROR_NETWORK, "openai-compatible stream request failed");
        }
        goto fail;
    }

    sRequestId = xrtHttpResponseHeader(pHttpResponse, "x-request-id");
    if ( !sRequestId ) {
        sRequestId = xrtHttpResponseHeader(pHttpResponse, "request-id");
    }

    if ( pHttpResponse->iStatusCode >= 400u ) {
        if ( pHttpResponse->pBody && pHttpResponse->iBodyLen > 0u ) {
            tRoot = xrtParseJSON((str)pHttpResponse->pBody, pHttpResponse->iBodyLen);
        }
        xllm__openai_fill_error_from_http(pError, pHttpResponse, tRoot, sRequestId);
        goto fail;
    }

    if ( !pHttpResponse->pBody || pHttpResponse->iBodyLen == 0u ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "openai-compatible stream response body is empty");
        goto fail;
    }

    sContentType = xrtHttpResponseHeader(pHttpResponse, "content-type");
    bTreatAsSse = xllm__buffer_starts_with_sse_data(pHttpResponse->pBody, pHttpResponse->iBodyLen);
    if ( !bTreatAsSse && sContentType ) {
        bTreatAsSse = xllm__text_contains_ci(sContentType, "text/event-stream");
    }

    if ( bTreatAsSse ) {
        if ( xllm__openai_stream_process_buffer(&tStream, pHttpResponse->pBody, pHttpResponse->iBodyLen) != XRT_NET_OK ) {
            if ( pError && pError->eCode == XLLM_ERROR_NONE && tStream.bCancelled ) {
                xllm__error_set(pError, XLLM_ERROR_CANCELLED, "openai-compatible stream cancelled");
            }
            iStatus = tStream.bCancelled ? XRT_NET_CANCELLED : XRT_NET_ERROR;
            goto fail;
        }
        if ( tStream.iParsedBytes < pHttpResponse->iBodyLen ) {
            size_t iRemain = pHttpResponse->iBodyLen - tStream.iParsedBytes;
            if ( xllm__openai_stream_process_event_block(&tStream, pHttpResponse->pBody + tStream.iParsedBytes, iRemain) != XRT_NET_OK ) {
                if ( pError && pError->eCode == XLLM_ERROR_NONE && tStream.bCancelled ) {
                    xllm__error_set(pError, XLLM_ERROR_CANCELLED, "openai-compatible stream cancelled");
                }
                iStatus = tStream.bCancelled ? XRT_NET_CANCELLED : XRT_NET_ERROR;
                goto fail;
            }
            tStream.iParsedBytes = pHttpResponse->iBodyLen;
        }

        bParsedSse = tStream.iParsedBytes > 0u || tStream.bDone || tStream.pResponse != NULL;
    }

    if ( bParsedSse ) {
        if ( xllm__openai_stream_finalize_response(&tStream) != XRT_NET_OK ) {
            if ( pError && pError->eCode == XLLM_ERROR_NONE && tStream.bCancelled ) {
                xllm__error_set(pError, XLLM_ERROR_CANCELLED, "openai-compatible stream cancelled");
            }
            iStatus = tStream.bCancelled ? XRT_NET_CANCELLED : XRT_NET_ERROR;
            goto fail;
        }

        pResponse = tStream.pResponse;
        tStream.pResponse = NULL;
        if ( !pResponse ) {
            xllm__error_set(pError, XLLM_ERROR_PARSE, "openai-compatible stream did not produce a response");
            goto fail;
        }

        *ppResponse = pResponse;
        pResponse = NULL;
        iStatus = XRT_NET_OK;
        goto fail;
    }

    if ( pOptions && pOptions->eStreamMode == XLLM_STREAM_REQUIRE ) {
        xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_CAPABILITY, "openai-compatible upstream did not return an SSE stream");
        goto fail;
    }

    tRoot = xrtParseJSON((str)pHttpResponse->pBody, pHttpResponse->iBodyLen);
    if ( !tRoot ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "failed to parse openai-compatible streaming fallback response");
        goto fail;
    }
    if ( xllm__openai_build_response(pProfile, pRequest, pOptions, tRoot, &pResponse, pError) != XRT_NET_OK ) {
        goto fail;
    }
    tRoot = NULL;
    if ( xllm__openai_emit_synthetic_events(pResponse, pOptions) != XRT_NET_OK ) {
        if ( pError && pError->eCode == XLLM_ERROR_NONE ) {
            xllm__error_set(pError, XLLM_ERROR_CANCELLED, "openai-compatible stream cancelled");
        }
        iStatus = XRT_NET_CANCELLED;
        goto fail;
    }

    *ppResponse = pResponse;
    pResponse = NULL;
    iStatus = XRT_NET_OK;

fail:
    if ( tStream.pResponse ) {
        xllm_response_free(tStream.pResponse);
    }
    if ( pResponse ) {
        xllm_response_free(pResponse);
    }
    if ( tStream.pToolOutputIndices ) {
        xrtFree(tStream.pToolOutputIndices);
    }
    if ( tRoot ) {
        xvoUnref(tRoot);
    }
    if ( pHttpResponse ) {
        xrtHttpResponseDestroy(pHttpResponse);
    }
    if ( sBody ) {
        xrtFree(sBody);
    }
    if ( sUrl ) {
        xrtFree(sUrl);
    }
    xllm__json_builder_reset(&tBody);
    xrtHttpRequestUnit(&tHttpRequest);
    return iStatus;
}

static int32 xllm__openai_compat_chat(
    void *pCtx,
    const xllm_profile *pProfile,
    const xllm_request *pRequest,
    const xllm_call_options *pOptions,
    xllm_response **ppResponse,
    xllm_error *pError
)
{
    xllm_runtime *pRuntime = (xllm_runtime *)pCtx;
    xllm__json_builder tBody;
    xhttprequest tHttpRequest;
    xhttpresponse *pHttpResponse = NULL;
    xllm_response *pResponse = NULL;
    char *sBody = NULL;
    char *sUrl = NULL;
    const char *sModel;
    const char *sRequestId = NULL;
    xnet_result iNetStatus = XRT_NET_ERROR;
    bool bMultimodal = false;
    int iStatus = XRT_NET_ERROR;
    xvalue tRoot = NULL;

    if ( !pProfile || !pRequest || !ppResponse ) {
        return XRT_NET_ERROR;
    }

    *ppResponse = NULL;
    memset(&tBody, 0, sizeof(tBody));
    xrtHttpRequestInit(&tHttpRequest);

    if ( pOptions &&
         (pOptions->eStreamMode == XLLM_STREAM_PREFER || pOptions->eStreamMode == XLLM_STREAM_REQUIRE) ) {
        return xllm__openai_compat_chat_stream(pCtx, pProfile, pRequest, pOptions, ppResponse, pError);
    }

    sModel = xllm__openai_select_model(pProfile, pRequest, &bMultimodal);
    if ( !sModel || !sModel[0] ) {
        xllm__error_set(pError, XLLM_ERROR_MODEL_NOT_FOUND, "no model bound for openai-compatible request");
        return XRT_NET_ERROR;
    }
    if ( bMultimodal ) {
        xllm__error_set(pError, XLLM_ERROR_UNSUPPORTED_CAPABILITY, "openai-compatible adapter multimodal input is not implemented yet");
        return XRT_NET_ERROR;
    }

    if ( xllm__openai_build_chat_body(&tBody, pRequest, sModel, false, pError) != XRT_NET_OK ) goto fail;

    sBody = xllm__json_builder_detach(&tBody);
    if ( !sBody ) goto fail;

    sUrl = xllm__openai_build_url(pProfile->sBaseUrl);
    if ( !sUrl ) {
        xllm__error_set(pError, XLLM_ERROR_INVALID_REQUEST, "openai-compatible profile missing base url");
        goto fail;
    }

    if ( !xrtHttpRequestSetMethod(&tHttpRequest, "POST") ) goto fail;
    if ( !xrtHttpRequestSetURL(&tHttpRequest, sUrl) ) goto fail;
    if ( !xrtHttpRequestSetBodyCopy(&tHttpRequest, sBody, strlen(sBody), "application/json") ) goto fail;
    if ( xllm__openai_fill_request_headers(&tHttpRequest, pProfile) != XRT_NET_OK ) goto fail;
    xllm__openai_apply_transport(&tHttpRequest, pRuntime, pProfile, pOptions);

    pHttpResponse = xrtHttpExecuteSync(NULL, &tHttpRequest, &iNetStatus);
    if ( !pHttpResponse ) {
        if ( iNetStatus == XRT_NET_TIMEOUT ) {
            xllm__error_set(pError, XLLM_ERROR_TIMEOUT, "openai-compatible request timed out");
            iStatus = XRT_NET_TIMEOUT;
        } else if ( iNetStatus == XRT_NET_CANCELLED ) {
            xllm__error_set(pError, XLLM_ERROR_CANCELLED, "openai-compatible request cancelled");
            iStatus = XRT_NET_CANCELLED;
        } else {
            xllm__error_set(pError, XLLM_ERROR_NETWORK, "openai-compatible request failed");
            iStatus = XRT_NET_ERROR;
        }
        goto fail;
    }

    sRequestId = xrtHttpResponseHeader(pHttpResponse, "x-request-id");
    if ( !sRequestId ) {
        sRequestId = xrtHttpResponseHeader(pHttpResponse, "request-id");
    }

    if ( pHttpResponse->iStatusCode >= 400u ) {
        if ( pHttpResponse->pBody && pHttpResponse->iBodyLen > 0u ) {
            tRoot = xrtParseJSON((str)pHttpResponse->pBody, pHttpResponse->iBodyLen);
        }
        xllm__openai_fill_error_from_http(pError, pHttpResponse, tRoot, sRequestId);
        goto fail;
    }

    if ( !pHttpResponse->pBody || pHttpResponse->iBodyLen == 0u ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "openai-compatible response body is empty");
        goto fail;
    }

    tRoot = xrtParseJSON((str)pHttpResponse->pBody, pHttpResponse->iBodyLen);
    if ( !tRoot ) {
        xllm__error_set(pError, XLLM_ERROR_PARSE, "failed to parse openai-compatible response json");
        goto fail;
    }
    if ( xllm__openai_build_response(pProfile, pRequest, pOptions, tRoot, &pResponse, pError) != XRT_NET_OK ) {
        goto fail;
    }
    tRoot = NULL;

    if ( xllm__openai_emit_synthetic_events(pResponse, pOptions) != XRT_NET_OK ) {
        iStatus = XRT_NET_CANCELLED;
        goto fail;
    }

    *ppResponse = pResponse;
    pResponse = NULL;
    iStatus = XRT_NET_OK;

fail:
    if ( tRoot ) {
        xvoUnref(tRoot);
    }
    if ( pResponse ) {
        xllm_response_free(pResponse);
    }
    if ( pHttpResponse ) {
        xrtHttpResponseDestroy(pHttpResponse);
    }
    if ( sBody ) {
        xrtFree(sBody);
    }
    if ( sUrl ) {
        xrtFree(sUrl);
    }
    xllm__json_builder_reset(&tBody);
    xrtHttpRequestUnit(&tHttpRequest);
    return iStatus;
}

XLLM_API int xllm_register_openai_compat_adapter(xllm_runtime *pRuntime)
{
    xllm_adapter tAdapter;

    if ( !pRuntime ) {
        return XRT_NET_ERROR;
    }

    memset(&tAdapter, 0, sizeof(tAdapter));
    tAdapter.sName = XLLM_ADAPTER_OPENAI_COMPAT;
    tAdapter.pCtx = pRuntime;
    tAdapter.pfnChat = xllm__openai_compat_chat;
    return xllm_register_adapter(pRuntime, &tAdapter);
}

/* ===== end: D:/Git/xllm/src/xllm_adapter/xllm_adapter.c ===== */

/* ===== end: D:/Git/xllm/src/xllm_all.c ===== */
#endif

#endif

/* ===== end: D:/Git/xllm/xllm.h ===== */
