#include "xllm_adapter.h"

#include <stdio.h>
#include <stdlib.h>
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

typedef struct {
    xmutex pMutex;
    xcond pCond;
    xnetstream *pStream;
    xnetengine *pEngine;
    xllm__json_builder tIncoming;
    char *pRequestBytes;
    size_t iRequestLen;
    int iSysErr;
    xnet_result iCloseReason;
    bool bClosed;
} xllm__openai_live_transport;

typedef enum {
    XLLM__HTTP_BODY_MODE_UNSET = 0,
    XLLM__HTTP_BODY_MODE_CONTENT_LENGTH,
    XLLM__HTTP_BODY_MODE_CHUNKED,
    XLLM__HTTP_BODY_MODE_UNTIL_CLOSE
} xllm__http_body_mode;

typedef enum {
    XLLM__HTTP_CHUNK_STATE_SIZE = 0,
    XLLM__HTTP_CHUNK_STATE_DATA,
    XLLM__HTTP_CHUNK_STATE_DATA_CRLF,
    XLLM__HTTP_CHUNK_STATE_TRAILERS,
    XLLM__HTTP_CHUNK_STATE_DONE
} xllm__http_chunk_state;

typedef struct {
    xllm__json_builder tWire;
    xllm__json_builder tBody;
    size_t iParseOffset;
    size_t iHeaderBytes;
    size_t iChunkBytesRemaining;
    uint32 uStatusCode;
    int64_t iContentLength;
    xllm__http_body_mode eBodyMode;
    xllm__http_chunk_state eChunkState;
    bool bHeadersParsed;
    bool bBodyComplete;
    bool bTreatAsSse;
    char sContentType[128];
    char sRequestId[128];
} xllm__openai_live_decoder;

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

static bool xllm__header_name_eq_ci(const char *sLeft, const char *sRight)
{
    size_t i = 0u;

    if ( !sLeft || !sRight ) {
        return false;
    }

    while ( sLeft[i] && sRight[i] ) {
        if ( xllm__ascii_lower(sLeft[i]) != xllm__ascii_lower(sRight[i]) ) {
            return false;
        }
        ++i;
    }

    return sLeft[i] == '\0' && sRight[i] == '\0';
}

static bool xllm__http_request_has_header(const xhttprequest *pRequest, const char *sName)
{
    uint32 i;

    if ( !pRequest || !sName ) {
        return false;
    }

    for ( i = 0; i < pRequest->iHeaderCount; ++i ) {
        if ( xllm__header_name_eq_ci(pRequest->arrHeaders[i].sName, sName) ) {
            return true;
        }
    }

    return false;
}

static bool xllm__http_make_host_header(const xhttprequest *pRequest, char *sOut, size_t iOutCap)
{
    bool bDefaultPort;
    int iLen;

    if ( !pRequest || !sOut || iOutCap == 0u || !pRequest->tURL.sHost[0] ) {
        return false;
    }

    bDefaultPort = (pRequest->tURL.bHttps && pRequest->tURL.iPort == 443u) ||
                   (!pRequest->tURL.bHttps && pRequest->tURL.iPort == 80u);

    if ( bDefaultPort || pRequest->tURL.iPort == 0u ) {
        iLen = snprintf(sOut, iOutCap, "%s", pRequest->tURL.sHost);
    } else {
        iLen = snprintf(sOut, iOutCap, "%s:%u", pRequest->tURL.sHost, (unsigned)pRequest->tURL.iPort);
    }

    return iLen > 0 && (size_t)iLen < iOutCap;
}

static bool xllm__openai_build_http_request_bytes(const xhttprequest *pRequest, char **ppOut, size_t *pOutLen)
{
    xllm__json_builder tBuilder;
    char sLine[512];
    char sHostHeader[384];
    bool bChunked;
    uint32 i;
    int iLen;

    if ( !pRequest || !ppOut || !pOutLen || !pRequest->tURL.sHost[0] || !pRequest->sMethod[0] ) {
        return false;
    }

    *ppOut = NULL;
    *pOutLen = 0u;
    memset(&tBuilder, 0, sizeof(tBuilder));
    bChunked = false;
    for ( i = 0; i < pRequest->iHeaderCount; ++i ) {
        if ( xllm__header_name_eq_ci(pRequest->arrHeaders[i].sName, "Transfer-Encoding") &&
             xllm__text_contains_ci(pRequest->arrHeaders[i].sValue, "chunked") ) {
            bChunked = true;
            break;
        }
    }

    iLen = snprintf(
        sLine,
        sizeof(sLine),
        "%s %s HTTP/1.1\r\n",
        pRequest->sMethod,
        pRequest->tURL.sPath[0] ? pRequest->tURL.sPath : "/"
    );
    if ( iLen <= 0 || !xllm__json_builder_append_bytes(&tBuilder, sLine, (size_t)iLen) ) {
        goto fail;
    }

    if ( !xllm__http_request_has_header(pRequest, "Host") ) {
        if ( !xllm__http_make_host_header(pRequest, sHostHeader, sizeof(sHostHeader)) ) {
            goto fail;
        }
        iLen = snprintf(sLine, sizeof(sLine), "Host: %s\r\n", sHostHeader);
        if ( iLen <= 0 || !xllm__json_builder_append_bytes(&tBuilder, sLine, (size_t)iLen) ) {
            goto fail;
        }
    }

    if ( !xllm__http_request_has_header(pRequest, "Connection") ) {
        if ( !xllm__json_builder_append_cstr(&tBuilder, "Connection: close\r\n") ) {
            goto fail;
        }
    }

    if ( !bChunked &&
         pRequest->iBodyLen > 0u &&
         !xllm__http_request_has_header(pRequest, "Content-Length") ) {
        iLen = snprintf(sLine, sizeof(sLine), "Content-Length: %llu\r\n", (unsigned long long)pRequest->iBodyLen);
        if ( iLen <= 0 || !xllm__json_builder_append_bytes(&tBuilder, sLine, (size_t)iLen) ) {
            goto fail;
        }
    }

    for ( i = 0; i < pRequest->iHeaderCount; ++i ) {
        if ( bChunked && xllm__header_name_eq_ci(pRequest->arrHeaders[i].sName, "Content-Length") ) {
            continue;
        }
        iLen = snprintf(
            sLine,
            sizeof(sLine),
            "%s: %s\r\n",
            pRequest->arrHeaders[i].sName,
            pRequest->arrHeaders[i].sValue
        );
        if ( iLen <= 0 || !xllm__json_builder_append_bytes(&tBuilder, sLine, (size_t)iLen) ) {
            goto fail;
        }
    }

    if ( !xllm__json_builder_append_cstr(&tBuilder, "\r\n") ) {
        goto fail;
    }

    if ( bChunked ) {
        iLen = snprintf(sLine, sizeof(sLine), "%llX\r\n", (unsigned long long)pRequest->iBodyLen);
        if ( iLen <= 0 || !xllm__json_builder_append_bytes(&tBuilder, sLine, (size_t)iLen) ) {
            goto fail;
        }
        if ( pRequest->pBody && pRequest->iBodyLen > 0u &&
             !xllm__json_builder_append_bytes(&tBuilder, pRequest->pBody, pRequest->iBodyLen) ) {
            goto fail;
        }
        if ( !xllm__json_builder_append_cstr(&tBuilder, "\r\n0\r\n\r\n") ) {
            goto fail;
        }
    } else if ( pRequest->pBody && pRequest->iBodyLen > 0u ) {
        if ( !xllm__json_builder_append_bytes(&tBuilder, pRequest->pBody, pRequest->iBodyLen) ) {
            goto fail;
        }
    }

    *pOutLen = tBuilder.iLen;
    *ppOut = xllm__json_builder_detach(&tBuilder);
    if ( !*ppOut ) {
        goto fail;
    }
    return true;

fail:
    xllm__json_builder_reset(&tBuilder);
    return false;
}

static void xllm__openai_live_transport_signal(xllm__openai_live_transport *pTransport)
{
    if ( pTransport && pTransport->pCond ) {
        xrtCondSignal(pTransport->pCond);
    }
}

static void xllm__openai_live_transport_fail(xllm__openai_live_transport *pTransport, int iSysErr)
{
    if ( !pTransport ) {
        return;
    }

    if ( pTransport->pMutex ) {
        xrtMutexLock(pTransport->pMutex);
    }
    if ( pTransport->iSysErr == 0 ) {
        pTransport->iSysErr = iSysErr ? iSysErr : -1;
    }
    xllm__openai_live_transport_signal(pTransport);
    if ( pTransport->pMutex ) {
        xrtMutexUnlock(pTransport->pMutex);
    }
}

static void xllm__openai_live_on_open(ptr pOwner, xnetstream *pStream)
{
    xllm__openai_live_transport *pTransport = (xllm__openai_live_transport *)pOwner;

    if ( !pTransport || !pStream ) {
        return;
    }

    if ( xrtNetStreamSend(pStream, pTransport->pRequestBytes, pTransport->iRequestLen) != XRT_NET_OK ) {
        xllm__openai_live_transport_fail(pTransport, -1);
        xrtNetStreamClose(pStream, XNET_CLOSE_F_ABORT);
        return;
    }

    if ( pTransport->pMutex ) {
        xrtMutexLock(pTransport->pMutex);
    }
    xllm__openai_live_transport_signal(pTransport);
    if ( pTransport->pMutex ) {
        xrtMutexUnlock(pTransport->pMutex);
    }
}

static void xllm__openai_live_on_recv(ptr pOwner, xnetstream *pStream, xnetchain *pChain)
{
    xllm__openai_live_transport *pTransport = (xllm__openai_live_transport *)pOwner;
    size_t iBytes;

    (void)pStream;

    if ( !pTransport || !pChain ) {
        return;
    }

    iBytes = xrtNetChainBytes(pChain);
    if ( iBytes == 0u ) {
        return;
    }

    if ( pTransport->pMutex ) {
        xrtMutexLock(pTransport->pMutex);
    }
    if ( !xllm__json_builder_reserve(&pTransport->tIncoming, iBytes) ) {
        if ( pTransport->iSysErr == 0 ) {
            pTransport->iSysErr = -1;
        }
        xllm__openai_live_transport_signal(pTransport);
        if ( pTransport->pMutex ) {
            xrtMutexUnlock(pTransport->pMutex);
        }
        xrtNetChainConsume(pChain, iBytes);
        xrtNetStreamClose(pTransport->pStream, XNET_CLOSE_F_ABORT);
        return;
    }

    if ( xrtNetChainPeek(pChain, pTransport->tIncoming.pData + pTransport->tIncoming.iLen, iBytes) != iBytes ) {
        if ( pTransport->iSysErr == 0 ) {
            pTransport->iSysErr = -1;
        }
        xllm__openai_live_transport_signal(pTransport);
        if ( pTransport->pMutex ) {
            xrtMutexUnlock(pTransport->pMutex);
        }
        xrtNetChainConsume(pChain, iBytes);
        xrtNetStreamClose(pTransport->pStream, XNET_CLOSE_F_ABORT);
        return;
    }

    pTransport->tIncoming.iLen += iBytes;
    pTransport->tIncoming.pData[pTransport->tIncoming.iLen] = '\0';
    xrtNetChainConsume(pChain, iBytes);
    xllm__openai_live_transport_signal(pTransport);
    if ( pTransport->pMutex ) {
        xrtMutexUnlock(pTransport->pMutex);
    }
}

static void xllm__openai_live_on_close(ptr pOwner, xnetstream *pStream, xnet_result iReason)
{
    xllm__openai_live_transport *pTransport = (xllm__openai_live_transport *)pOwner;

    (void)pStream;

    if ( !pTransport ) {
        return;
    }

    if ( pTransport->pMutex ) {
        xrtMutexLock(pTransport->pMutex);
    }
    pTransport->bClosed = true;
    pTransport->iCloseReason = iReason;
    xllm__openai_live_transport_signal(pTransport);
    if ( pTransport->pMutex ) {
        xrtMutexUnlock(pTransport->pMutex);
    }
}

static void xllm__openai_live_on_error(ptr pOwner, xnetstream *pStream, int iSysErr)
{
    xllm__openai_live_transport *pTransport = (xllm__openai_live_transport *)pOwner;

    (void)pStream;
    xllm__openai_live_transport_fail(pTransport, iSysErr);
}

static const xnetstreamevents *xllm__openai_live_stream_events(void)
{
    static const xnetstreamevents tEvents = {
        xllm__openai_live_on_open,
        xllm__openai_live_on_recv,
        NULL,
        xllm__openai_live_on_close,
        xllm__openai_live_on_error,
        NULL,
        NULL
    };

    return &tEvents;
}

static void xllm__openai_live_transport_init(xllm__openai_live_transport *pTransport)
{
    if ( !pTransport ) {
        return;
    }

    memset(pTransport, 0, sizeof(*pTransport));
}

static void xllm__openai_live_transport_reset(xllm__openai_live_transport *pTransport)
{
    if ( !pTransport ) {
        return;
    }

    if ( pTransport->pStream ) {
        xrtNetStreamDestroy(pTransport->pStream);
    }
    if ( pTransport->pCond ) {
        xrtCondDestroy(pTransport->pCond);
    }
    if ( pTransport->pMutex ) {
        xrtMutexDestroy(pTransport->pMutex);
    }
    if ( pTransport->pRequestBytes ) {
        xrtFree(pTransport->pRequestBytes);
    }
    xllm__json_builder_reset(&pTransport->tIncoming);
    memset(pTransport, 0, sizeof(*pTransport));
}

static bool xllm__openai_live_transport_take_incoming(
    xllm__openai_live_transport *pTransport,
    char **ppChunk,
    size_t *pChunkLen,
    bool *pbClosed,
    xnet_result *pCloseReason,
    int *piSysErr
)
{
    bool bHasData = false;
    size_t iChunkLen = 0u;

    if ( ppChunk ) {
        *ppChunk = NULL;
    }
    if ( pChunkLen ) {
        *pChunkLen = 0u;
    }
    if ( pbClosed ) {
        *pbClosed = false;
    }
    if ( pCloseReason ) {
        *pCloseReason = XRT_NET_OK;
    }
    if ( piSysErr ) {
        *piSysErr = 0;
    }

    if ( !pTransport || !pTransport->pMutex ) {
        return false;
    }

    xrtMutexLock(pTransport->pMutex);
    if ( pTransport->tIncoming.iLen > 0u && ppChunk && pChunkLen ) {
        iChunkLen = pTransport->tIncoming.iLen;
        *ppChunk = xllm__json_builder_detach(&pTransport->tIncoming);
        *pChunkLen = iChunkLen;
        bHasData = (*ppChunk != NULL && iChunkLen > 0u);
    }
    if ( pbClosed ) {
        *pbClosed = pTransport->bClosed;
    }
    if ( pCloseReason ) {
        *pCloseReason = pTransport->iCloseReason;
    }
    if ( piSysErr ) {
        *piSysErr = pTransport->iSysErr;
    }
    xrtMutexUnlock(pTransport->pMutex);
    return bHasData;
}

static void xllm__openai_live_decoder_init(xllm__openai_live_decoder *pDecoder)
{
    if ( !pDecoder ) {
        return;
    }

    memset(pDecoder, 0, sizeof(*pDecoder));
    pDecoder->iContentLength = -1;
    pDecoder->eBodyMode = XLLM__HTTP_BODY_MODE_UNSET;
    pDecoder->eChunkState = XLLM__HTTP_CHUNK_STATE_SIZE;
}

static void xllm__openai_live_decoder_reset(xllm__openai_live_decoder *pDecoder)
{
    if ( !pDecoder ) {
        return;
    }

    xllm__json_builder_reset(&pDecoder->tWire);
    xllm__json_builder_reset(&pDecoder->tBody);
    memset(pDecoder, 0, sizeof(*pDecoder));
}

static bool xllm__http_find_header_delimiter(const char *sBuffer, size_t iLen, size_t *piEnd, size_t *piDelimLen)
{
    size_t i;

    if ( piEnd ) {
        *piEnd = 0u;
    }
    if ( piDelimLen ) {
        *piDelimLen = 0u;
    }
    if ( !sBuffer ) {
        return false;
    }

    for ( i = 0u; i + 1u < iLen; ++i ) {
        if ( sBuffer[i] == '\n' && sBuffer[i + 1u] == '\n' ) {
            if ( piEnd ) {
                *piEnd = i;
            }
            if ( piDelimLen ) {
                *piDelimLen = 2u;
            }
            return true;
        }
        if ( i + 3u < iLen &&
             sBuffer[i] == '\r' &&
             sBuffer[i + 1u] == '\n' &&
             sBuffer[i + 2u] == '\r' &&
             sBuffer[i + 3u] == '\n' ) {
            if ( piEnd ) {
                *piEnd = i;
            }
            if ( piDelimLen ) {
                *piDelimLen = 4u;
            }
            return true;
        }
    }

    return false;
}

static void xllm__copy_trimmed_text(char *sOut, size_t iOutCap, const char *sText, size_t iLen)
{
    size_t iStart = 0u;

    if ( !sOut || iOutCap == 0u ) {
        return;
    }

    while ( iStart < iLen && (sText[iStart] == ' ' || sText[iStart] == '\t') ) {
        ++iStart;
    }
    while ( iLen > iStart && (sText[iLen - 1u] == ' ' || sText[iLen - 1u] == '\t' || sText[iLen - 1u] == '\r') ) {
        --iLen;
    }

    if ( iLen <= iStart ) {
        sOut[0] = '\0';
        return;
    }
    if ( iLen - iStart >= iOutCap ) {
        iLen = iStart + iOutCap - 1u;
    }
    memcpy(sOut, sText + iStart, iLen - iStart);
    sOut[iLen - iStart] = '\0';
}

static int xllm__parse_http_status_code(const char *sLine)
{
    const char *sSpace;

    if ( !sLine ) {
        return 0;
    }

    sSpace = strchr(sLine, ' ');
    if ( !sSpace ) {
        return 0;
    }

    return atoi(sSpace + 1);
}

static int xllm__parse_hex_size(const char *sText, size_t iLen, size_t *piOut)
{
    size_t i;
    size_t iValue = 0u;
    bool bSawDigit = false;

    if ( piOut ) {
        *piOut = 0u;
    }
    if ( !sText || !piOut ) {
        return XRT_NET_ERROR;
    }

    for ( i = 0u; i < iLen; ++i ) {
        unsigned char ch = (unsigned char)sText[i];
        unsigned char uHex;

        if ( ch == ';' || ch == ' ' || ch == '\t' || ch == '\r' ) {
            break;
        }

        if ( ch >= '0' && ch <= '9' ) {
            uHex = (unsigned char)(ch - '0');
        } else {
            ch = (unsigned char)xllm__ascii_lower((char)ch);
            if ( ch < 'a' || ch > 'f' ) {
                return XRT_NET_ERROR;
            }
            uHex = (unsigned char)(10u + (ch - 'a'));
        }

        bSawDigit = true;
        if ( iValue > (((size_t)-1) >> 4u) ) {
            return XRT_NET_ERROR;
        }
        iValue = (iValue << 4u) | (size_t)uHex;
    }

    if ( !bSawDigit ) {
        return XRT_NET_ERROR;
    }

    *piOut = iValue;
    return XRT_NET_OK;
}

static int xllm__openai_live_try_parse_headers(xllm__openai_live_decoder *pDecoder, bool bStreamClosed)
{
    size_t iHeaderEnd = 0u;
    size_t iDelimiterLen = 0u;
    char *sHeaders = NULL;
    char *sCursor;
    char *sLine;

    if ( !pDecoder || pDecoder->bHeadersParsed ) {
        return XRT_NET_OK;
    }

    if ( !xllm__http_find_header_delimiter(pDecoder->tWire.pData, pDecoder->tWire.iLen, &iHeaderEnd, &iDelimiterLen) ) {
        return bStreamClosed ? XRT_NET_ERROR : XRT_NET_AGAIN;
    }

    sHeaders = (char *)xrtCalloc(iHeaderEnd + 1u, sizeof(char));
    if ( !sHeaders ) {
        return XRT_NET_ERROR;
    }

    memcpy(sHeaders, pDecoder->tWire.pData, iHeaderEnd);
    sCursor = sHeaders;
    sLine = sCursor;
    while ( sCursor && *sCursor ) {
        char *sNext = strchr(sCursor, '\n');
        size_t iLineLen;

        if ( sNext ) {
            *sNext = '\0';
        }
        iLineLen = strlen(sCursor);
        if ( iLineLen > 0u && sCursor[iLineLen - 1u] == '\r' ) {
            sCursor[iLineLen - 1u] = '\0';
        }

        if ( sCursor == sLine ) {
            pDecoder->uStatusCode = (uint32)xllm__parse_http_status_code(sCursor);
        } else if ( sCursor[0] ) {
            char *sColon = strchr(sCursor, ':');
            if ( sColon ) {
                char sName[64];
                char sValue[256];

                *sColon = '\0';
                xllm__copy_trimmed_text(sName, sizeof(sName), sCursor, strlen(sCursor));
                xllm__copy_trimmed_text(sValue, sizeof(sValue), sColon + 1, strlen(sColon + 1));

                if ( xllm__header_name_eq_ci(sName, "Content-Type") ) {
                    memcpy(pDecoder->sContentType, sValue, strlen(sValue) + 1u);
                } else if ( xllm__header_name_eq_ci(sName, "Content-Length") ) {
                    pDecoder->iContentLength = (int64_t)strtoll(sValue, NULL, 10);
                } else if ( xllm__header_name_eq_ci(sName, "Transfer-Encoding") &&
                            xllm__text_contains_ci(sValue, "chunked") ) {
                    pDecoder->eBodyMode = XLLM__HTTP_BODY_MODE_CHUNKED;
                } else if ( xllm__header_name_eq_ci(sName, "x-request-id") ||
                            xllm__header_name_eq_ci(sName, "request-id") ) {
                    memcpy(pDecoder->sRequestId, sValue, strlen(sValue) + 1u);
                }
            }
        }

        if ( !sNext ) {
            break;
        }
        sCursor = sNext + 1;
    }

    if ( pDecoder->eBodyMode == XLLM__HTTP_BODY_MODE_UNSET ) {
        if ( pDecoder->iContentLength >= 0 ) {
            pDecoder->eBodyMode = XLLM__HTTP_BODY_MODE_CONTENT_LENGTH;
        } else {
            pDecoder->eBodyMode = XLLM__HTTP_BODY_MODE_UNTIL_CLOSE;
        }
    }

    pDecoder->bHeadersParsed = true;
    pDecoder->iHeaderBytes = iHeaderEnd + iDelimiterLen;
    pDecoder->iParseOffset = pDecoder->iHeaderBytes;
    pDecoder->bTreatAsSse = xllm__text_contains_ci(pDecoder->sContentType, "text/event-stream");
    xrtFree(sHeaders);
    return XRT_NET_OK;
}

static int xllm__openai_live_append_body(
    xllm__openai_live_decoder *pDecoder,
    xllm__openai_stream_context *pStream,
    const char *sData,
    size_t iLen
)
{
    if ( !pDecoder || !pStream || !sData || iLen == 0u ) {
        return XRT_NET_OK;
    }

    if ( !xllm__json_builder_append_bytes(&pDecoder->tBody, sData, iLen) ) {
        return XRT_NET_ERROR;
    }

    if ( !pDecoder->bTreatAsSse ) {
        pDecoder->bTreatAsSse = xllm__buffer_starts_with_sse_data(pDecoder->tBody.pData, pDecoder->tBody.iLen);
    }

    if ( pDecoder->bTreatAsSse ) {
        return xllm__openai_stream_process_buffer(pStream, pDecoder->tBody.pData, pDecoder->tBody.iLen);
    }

    return XRT_NET_OK;
}

static int xllm__openai_live_process_body(
    xllm__openai_live_decoder *pDecoder,
    xllm__openai_stream_context *pStream,
    bool bStreamClosed
)
{
    if ( !pDecoder || !pDecoder->bHeadersParsed ) {
        return XRT_NET_ERROR;
    }

    if ( pDecoder->eBodyMode == XLLM__HTTP_BODY_MODE_CONTENT_LENGTH ) {
        size_t iRemain;
        size_t iAvailable;
        size_t iCopy;

        if ( pDecoder->iContentLength < 0 ) {
            return XRT_NET_ERROR;
        }

        if ( pDecoder->tBody.iLen >= (size_t)pDecoder->iContentLength ) {
            pDecoder->bBodyComplete = true;
            return XRT_NET_OK;
        }

        iAvailable = pDecoder->tWire.iLen - pDecoder->iParseOffset;
        iRemain = (size_t)pDecoder->iContentLength - pDecoder->tBody.iLen;
        iCopy = (iAvailable < iRemain) ? iAvailable : iRemain;
        if ( iCopy > 0u ) {
            if ( xllm__openai_live_append_body(pDecoder, pStream, pDecoder->tWire.pData + pDecoder->iParseOffset, iCopy) != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
            pDecoder->iParseOffset += iCopy;
        }
        if ( pDecoder->tBody.iLen >= (size_t)pDecoder->iContentLength ) {
            pDecoder->bBodyComplete = true;
        } else if ( bStreamClosed ) {
            return XRT_NET_ERROR;
        }
        return XRT_NET_OK;
    }

    if ( pDecoder->eBodyMode == XLLM__HTTP_BODY_MODE_UNTIL_CLOSE ) {
        size_t iAvailable = pDecoder->tWire.iLen - pDecoder->iParseOffset;
        if ( iAvailable > 0u ) {
            if ( xllm__openai_live_append_body(pDecoder, pStream, pDecoder->tWire.pData + pDecoder->iParseOffset, iAvailable) != XRT_NET_OK ) {
                return XRT_NET_ERROR;
            }
            pDecoder->iParseOffset += iAvailable;
        }
        pDecoder->bBodyComplete = bStreamClosed;
        return XRT_NET_OK;
    }

    if ( pDecoder->eBodyMode == XLLM__HTTP_BODY_MODE_CHUNKED ) {
        while ( pDecoder->iParseOffset < pDecoder->tWire.iLen && !pDecoder->bBodyComplete ) {
            size_t iAvailable = pDecoder->tWire.iLen - pDecoder->iParseOffset;

            switch ( pDecoder->eChunkState ) {
                case XLLM__HTTP_CHUNK_STATE_SIZE: {
                    const char *sLineStart = pDecoder->tWire.pData + pDecoder->iParseOffset;
                    const char *sLineEnd = memchr(sLineStart, '\n', iAvailable);
                    size_t iChunkSize;
                    size_t iLineLen;

                    if ( !sLineEnd ) {
                        return bStreamClosed ? XRT_NET_ERROR : XRT_NET_OK;
                    }

                    iLineLen = (size_t)(sLineEnd - sLineStart);
                    if ( iLineLen > 0u && sLineStart[iLineLen - 1u] == '\r' ) {
                        --iLineLen;
                    }
                    if ( xllm__parse_hex_size(sLineStart, iLineLen, &iChunkSize) != XRT_NET_OK ) {
                        return XRT_NET_ERROR;
                    }

                    pDecoder->iParseOffset = (size_t)(sLineEnd - pDecoder->tWire.pData) + 1u;
                    pDecoder->iChunkBytesRemaining = iChunkSize;
                    pDecoder->eChunkState = (iChunkSize == 0u)
                        ? XLLM__HTTP_CHUNK_STATE_TRAILERS
                        : XLLM__HTTP_CHUNK_STATE_DATA;
                    break;
                }

                case XLLM__HTTP_CHUNK_STATE_DATA:
                    if ( iAvailable < pDecoder->iChunkBytesRemaining ) {
                        return bStreamClosed ? XRT_NET_ERROR : XRT_NET_OK;
                    }
                    if ( xllm__openai_live_append_body(
                             pDecoder,
                             pStream,
                             pDecoder->tWire.pData + pDecoder->iParseOffset,
                             pDecoder->iChunkBytesRemaining
                         ) != XRT_NET_OK ) {
                        return XRT_NET_ERROR;
                    }
                    pDecoder->iParseOffset += pDecoder->iChunkBytesRemaining;
                    pDecoder->iChunkBytesRemaining = 0u;
                    pDecoder->eChunkState = XLLM__HTTP_CHUNK_STATE_DATA_CRLF;
                    break;

                case XLLM__HTTP_CHUNK_STATE_DATA_CRLF:
                    if ( iAvailable == 0u ) {
                        return bStreamClosed ? XRT_NET_ERROR : XRT_NET_OK;
                    }
                    if ( pDecoder->tWire.pData[pDecoder->iParseOffset] == '\r' ) {
                        if ( iAvailable < 2u || pDecoder->tWire.pData[pDecoder->iParseOffset + 1u] != '\n' ) {
                            return bStreamClosed ? XRT_NET_ERROR : XRT_NET_OK;
                        }
                        pDecoder->iParseOffset += 2u;
                    } else if ( pDecoder->tWire.pData[pDecoder->iParseOffset] == '\n' ) {
                        pDecoder->iParseOffset += 1u;
                    } else {
                        return XRT_NET_ERROR;
                    }
                    pDecoder->eChunkState = XLLM__HTTP_CHUNK_STATE_SIZE;
                    break;

                case XLLM__HTTP_CHUNK_STATE_TRAILERS: {
                    const char *sLineStart = pDecoder->tWire.pData + pDecoder->iParseOffset;
                    const char *sLineEnd = memchr(sLineStart, '\n', iAvailable);
                    size_t iLineLen;

                    if ( !sLineEnd ) {
                        return bStreamClosed ? XRT_NET_ERROR : XRT_NET_OK;
                    }

                    iLineLen = (size_t)(sLineEnd - sLineStart);
                    if ( iLineLen > 0u && sLineStart[iLineLen - 1u] == '\r' ) {
                        --iLineLen;
                    }

                    pDecoder->iParseOffset = (size_t)(sLineEnd - pDecoder->tWire.pData) + 1u;
                    if ( iLineLen == 0u ) {
                        pDecoder->eChunkState = XLLM__HTTP_CHUNK_STATE_DONE;
                        pDecoder->bBodyComplete = true;
                    }
                    break;
                }

                case XLLM__HTTP_CHUNK_STATE_DONE:
                    pDecoder->bBodyComplete = true;
                    break;
            }
        }

        return XRT_NET_OK;
    }

    return XRT_NET_ERROR;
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

static int32 xllm__openai_compat_chat_stream_buffered(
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
