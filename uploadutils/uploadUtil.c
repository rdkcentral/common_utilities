/*
 * Copyright 2025 RDK Management
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 */

/**
 * @file uploadUtil.c
 * @brief HTTP/S3 upload utilities implementation
 */

#include "uploadUtil.h"
#include "downloadUtil.h"
#include <stdio.h>
#include <string.h>
#include <curl/curl.h>
#include <strings.h>
#include "rdkv_cdl_log_wrapper.h"

/* External status tracking for enhanced wrapper functions */
extern void __uploadutil_set_status(long http_code, int curl_code);

void doStopUpload(void *curl)
{
    CURL *curl_dest;
    if (curl != NULL) {
        curl_dest = (CURL *)curl;
        COMMONUTILITIES_INFO("%s : CURL: free resources\n", __FUNCTION__);
        urlHelperDestroyCurl(curl_dest);
    }
}

int extractS3PresignedUrl(const char *result_file, char *out_url, size_t out_url_sz)
{
    if (!result_file || !out_url || out_url_sz == 0) {
        COMMONUTILITIES_ERROR("%s: Invalid parameters\n", __FUNCTION__);
        return -1;
    }
    
    FILE *fp = fopen(result_file, "rb");
    if (!fp) {
        COMMONUTILITIES_ERROR("%s: Unable to open result file %s\n", __FUNCTION__, result_file);
        return -1;
    }
    
    if (!fgets(out_url, (int)out_url_sz, fp)) {
        fclose(fp);
        COMMONUTILITIES_ERROR("%s: Failed to read S3 URL\n", __FUNCTION__);
        return -1;
    }

    size_t len = strcspn(out_url, "\r\n");
    out_url[len] = '\0';

    CURLU *url = NULL;
    char *scheme = NULL;
    int valid = 0;

    url = curl_url();

    if ((url != NULL) &&
        (curl_url_set(url, CURLUPART_URL, out_url, 0) == CURLUE_OK) &&
        (curl_url_get(url, CURLUPART_SCHEME, &scheme, 0) == CURLUE_OK) &&
        (strcasecmp(scheme, "https") == 0)){
	    valid = 1;
    }

    curl_free(scheme);
    curl_url_cleanup(url);

    if (!valid){
         fclose(fp);
         COMMONUTILITIES_ERROR("%s: Invalid S3 URL scheme\n",
                                __FUNCTION__);
         return -1;
    }

    fclose(fp);
    return 0;
}

int performS3PutUpload(const char *s3url, const char *localfile, MtlsAuth_t *auth)
{
    CURL *curl = NULL;
    CURLcode ret_code = CURLE_OK;
    FILE *fp = NULL;
    long http_code = 0;
    
    if (!s3url || s3url[0] == '\0' || !localfile || localfile[0] == '\0') {
        COMMONUTILITIES_ERROR("%s: Invalid parameters\n", __FUNCTION__);
        return -1;
    }
    
    curl = (CURL *)doCurlInit();
    if (!curl) {
        COMMONUTILITIES_ERROR("%s: CURL init failed\n", __FUNCTION__);
        return -1;
    }
    
    ret_code = curl_easy_setopt(curl,
                                CURLOPT_PROTOCOLS,
                                CURLPROTO_HTTPS);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: Failed to set protocol restriction: %s\n",
                              __FUNCTION__,
                              curl_easy_strerror(ret_code));
        __uploadutil_set_status(0, (int)ret_code);

        urlHelperDestroyCurl(curl);
        return -1;
    }

    ret_code = curl_easy_setopt(curl,
                                CURLOPT_REDIR_PROTOCOLS,
                                CURLPROTO_HTTPS);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: Failed to set redirect protocol restriction: %s\n",
                              __FUNCTION__,
                              curl_easy_strerror(ret_code));
        __uploadutil_set_status(0, (int)ret_code);

        urlHelperDestroyCurl(curl);
        return -1;
    }
    /* Set common curl options with NULL POST fields for PUT operation */
#ifdef L2UPLOADENABLED
    ret_code = setCommonCurlOpt(curl, s3url, NULL, false);
#else
    ret_code = setCommonCurlOpt(curl, s3url, NULL, true);
#endif
	
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: setCommonCurlOpt failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        urlHelperDestroyCurl(curl);
        return -1;
    }
    
    /* Keep redirects enabled by setCommonCurlOpt(), restricted to HTTPS above. */
    /* Apply mTLS if provided */
    if (auth) {
        ret_code = setMtlsHeaders(curl, auth);
        if (ret_code != CURLE_OK) {
            COMMONUTILITIES_ERROR("%s: setMtlsHeaders failed: %s\n",
                    __FUNCTION__, curl_easy_strerror(ret_code));
            urlHelperDestroyCurl(curl);
            return -1;
        }
    }
    
    fp = fopen(localfile, "rb");
    if (!fp) {
        COMMONUTILITIES_ERROR("%s: Failed to open %s\n", __FUNCTION__, localfile);
        urlHelperDestroyCurl(curl);
        return -1;
    }
    
    fseek(fp, 0, SEEK_END);
    curl_off_t filesize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    
    ret_code = curl_easy_setopt(curl, CURLOPT_PUT, 1L);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_PUT failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        fclose(fp);
        urlHelperDestroyCurl(curl);
        return -1;
    }
    ret_code = curl_easy_setopt(curl, CURLOPT_READDATA, fp);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_READDATA failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        fclose(fp);
        urlHelperDestroyCurl(curl);
        return -1;
    }
    ret_code = curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, filesize);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_INFILESIZE_LARGE failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        fclose(fp);
        urlHelperDestroyCurl(curl);
        return -1;
    }
#ifdef CURL_DEBUG
    ret_code = curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_VERBOSE failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        fclose(fp);
        urlHelperDestroyCurl(curl);
        return -1;
    }
#endif
    ret_code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    urlHelperLogCurlFailure(curl, ret_code);

    fclose(fp);
    doStopUpload(curl);

    /* Report status for enhanced wrapper functions */
    __uploadutil_set_status(http_code, (int)ret_code);

    if (ret_code == CURLE_OK && http_code >= 200 && http_code < 300) {
        COMMONUTILITIES_INFO("%s: S3 PUT success (HTTP %ld)\n", __FUNCTION__, http_code);
        return 0;
    }
    
    COMMONUTILITIES_ERROR("%s: S3 PUT failed: curl=%d, HTTP=%ld\n", __FUNCTION__, ret_code, http_code);
    return -1;
}

int performHttpMetadataPost(void *in_curl,
                            FileUpload_t *pfile_upload,
                            MtlsAuth_t *auth,
                            long *out_httpCode)
{
    CURL *curl;
    CURLcode ret_code = CURLE_OK;
    struct curl_slist *headers = NULL;
    FILE *resp_fp = NULL;

    if (out_httpCode) {
        *out_httpCode = 0;
    }

    if (!in_curl || !pfile_upload || !out_httpCode || 
        !pfile_upload->pathname || !pfile_upload->url) {
        COMMONUTILITIES_ERROR("%s: Parameter validation failed\n", __FUNCTION__);
        return (int)UPLOAD_FAIL;
    }

    curl = (CURL *)in_curl;

    /* Set common curl options */
    ret_code = setCommonCurlOpt(curl, pfile_upload->url, 
                                pfile_upload->pPostFields, pfile_upload->sslverify);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: setCommonCurlOpt failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        return (int)ret_code;
    }

    ret_code = curl_easy_setopt(curl,
                                CURLOPT_PROTOCOLS,
                                CURLPROTO_HTTPS);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: Failed to set protocol restriction: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        return (int)ret_code;
    }

    ret_code = curl_easy_setopt(curl,
                                CURLOPT_REDIR_PROTOCOLS,
                                CURLPROTO_HTTPS);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: Failed to set redirect protocol restriction: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        return (int)ret_code;
    }
	
    /* Apply mTLS if provided */
    if (auth) {
        ret_code = setMtlsHeaders(curl, auth);
        if (ret_code != CURLE_OK) {
            COMMONUTILITIES_ERROR("%s: setMtlsHeaders failed: %s\n",
                    __FUNCTION__, curl_easy_strerror(ret_code));
            return (int)ret_code;
        }
    }

    /* Build POST fields: include filename plus any extra fields */
    char postfields[512];
    postfields[0] = '\0';
    if (pfile_upload->pPostFields && pfile_upload->pPostFields[0] != '\0') {
        snprintf(postfields, sizeof(postfields), "%s", pfile_upload->pPostFields);
        ret_code = curl_easy_setopt(curl, CURLOPT_POSTFIELDS, postfields);
        if (ret_code != CURLE_OK) {
            COMMONUTILITIES_ERROR("%s: CURLOPT_POSTFIELDS failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
            return (int)ret_code;
        }
    } else {
        COMMONUTILITIES_ERROR("%s: CURLOPT_POSTFIELDS buffer empty\n", __FUNCTION__);
    }

    /* Additional headers (hash/time) */
    if (pfile_upload->hashData != NULL) {
        if (pfile_upload->hashData->hashvalue) {
            headers = curl_slist_append(headers, pfile_upload->hashData->hashvalue);
        }
        if (pfile_upload->hashData->hashtime) {
            headers = curl_slist_append(headers, pfile_upload->hashData->hashtime);
        }
        if (headers) {
            ret_code = curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
            if (ret_code != CURLE_OK) {
                COMMONUTILITIES_ERROR("%s: CURLOPT_HTTPHEADER failed: %s\n",
                        __FUNCTION__, curl_easy_strerror(ret_code));
                curl_slist_free_all(headers);
                return (int)ret_code;
            }
        }
    }

    /* Capture response body in the file specified by pfile_upload->pathname */
    resp_fp = fopen(pfile_upload->pathname, "wb");
    if (!resp_fp) {
        COMMONUTILITIES_ERROR("%s: Failed to open response file\n", __FUNCTION__);
        if (headers) curl_slist_free_all(headers);
        return (int)UPLOAD_FAIL;
    }
    COMMONUTILITIES_INFO("%s: Response File Open success:%s\n", __FUNCTION__, pfile_upload->pathname);
    ret_code = curl_easy_setopt(curl, CURLOPT_WRITEDATA, resp_fp);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_WRITEDATA failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        fclose(resp_fp);
        if (headers) curl_slist_free_all(headers);
        return (int)ret_code;
    }
#ifdef CURL_DEBUG
    ret_code = curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_VERBOSE failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        fclose(resp_fp);
        if (headers) curl_slist_free_all(headers);
        return (int)ret_code;
    }
#endif

    /* Perform request */
    ret_code = curl_easy_perform(curl);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: curl_easy_perform failed: %s\n",
                __FUNCTION__, curl_easy_strerror(ret_code));
        urlHelperLogCurlFailure(curl, ret_code);
    } else {
        COMMONUTILITIES_INFO("%s: curl_easy_perform success\n", __FUNCTION__);
    }

    /* Extract HTTP code */
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, out_httpCode);
    COMMONUTILITIES_INFO("%s: HTTP response code=%ld\n", __FUNCTION__, *out_httpCode);

    /* Report status for enhanced wrapper functions */
    __uploadutil_set_status(*out_httpCode, (int)ret_code);

    /* Cleanup */
    fclose(resp_fp);
    if (headers) {
        curl_slist_free_all(headers);
    }

    return (int)ret_code;
}

