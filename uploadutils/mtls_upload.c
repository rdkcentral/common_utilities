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
 * @file mtls_upload.c
 * @brief mTLS-enabled upload with certificate rotation implementation
 */

#include "mtls_upload.h"
#include "downloadUtil.h"
#include <string.h>
#include <stdio.h>
#include "upload_status.h"

#include "rdkv_cdl_log_wrapper.h"

#include <unistd.h>
#ifdef CURL_DEBUG
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#endif

/* External declarations for utility functions */
extern void __uploadutil_set_status(long http_code, int curl_code);
extern bool __uploadutil_get_ocsp(void);
extern const char* __uploadutil_get_md5(void);

#ifdef LIBRDKCERTSELECTOR
#include "rdkcertselector.h"
#endif

#if defined(DEVICE_EXTENDER) && defined(LIBRDKCONFIG_BUILD)
#include <stdint.h>
#include "rdkconfig.h"
#endif

#define FILESCHEME "file://"
#define URL_MAX 512
#define PATHNAME_MAX 256
#define S3_URL_BUF 1024

#if defined(DEVICE_EXTENDER) && defined(LIBRDKCONFIG_BUILD)
#define EXTENDER_DYNAMIC_CERT "/mnt/data/pstore/certs/devicecert_1.pk12"
#define EXTENDER_STATIC_CERT  "/usr/opensync/certs/cert.p12"
#define EXTENDER_DYNAMIC_CFG  "/tmp/.cfgDynamicxpki"
#define EXTENDER_STATIC_CFG   "/tmp/.cfgStaticxpki"

static int fill_extender_p12_auth(MtlsAuth_t *sec)
{
    const char *cert = NULL;
    const char *cfgref = NULL;
    uint8_t *mtls_buf = NULL;
    size_t mtls_size = 0;
    size_t n;

    if (!sec)
    {
        return -1;
    }
    memset(sec, 0, sizeof(*sec));

    if (access(EXTENDER_DYNAMIC_CERT, F_OK) == 0)
    {
        cert = EXTENDER_DYNAMIC_CERT;
        cfgref = EXTENDER_DYNAMIC_CFG;
    }
    else if (access(EXTENDER_STATIC_CERT, F_OK) == 0)
    {
        cert = EXTENDER_STATIC_CERT;
        cfgref = EXTENDER_STATIC_CFG;
    }
    else
    {
        COMMONUTILITIES_ERROR("%s: Extender mTLS certs not found\n", __FUNCTION__);
        return -1;
    }

    if (rdkconfig_get(&mtls_buf, &mtls_size, cfgref) == RDKCONFIG_FAIL || mtls_buf == NULL || mtls_size == 0)
    {
        COMMONUTILITIES_ERROR("%s: rdkconfig_get failed for extender mTLS\n", __FUNCTION__);
        if (mtls_buf)
        {
            (void)rdkconfig_free(&mtls_buf, mtls_size);
        }
        return -1;
    }

    n = mtls_size;
    if (n >= sizeof(sec->key_pas))
    {
        n = sizeof(sec->key_pas) - 1;
    }
    memcpy(sec->key_pas, mtls_buf, n);
    sec->key_pas[n] = '\0';
    {
        char *nl = strchr(sec->key_pas, '\n');
        if (nl)
        {
            *nl = '\0';
        }
    }
    (void)rdkconfig_free(&mtls_buf, mtls_size);

    snprintf(sec->cert_name, sizeof(sec->cert_name), "%s", cert);
    snprintf(sec->cert_type, sizeof(sec->cert_type), "%s", "P12");
    COMMONUTILITIES_INFO("%s: Using extender P12 cert=%s type=%s\n",
                         __FUNCTION__, sec->cert_name, sec->cert_type);
    return 0;
}
#endif

#ifdef CURL_DEBUG
#define RDKSSACLI_DEBUG_CMD  "rdkssacli \"{STOR=GET,SRC=kquhqtoczcbx,DST=/dev/stdout}\" 2>&1"
#define RDKSSACLI_DEBUG_FILE "/tmp/rdkssacli_debug.txt"

/* Debug only: run rdkssacli and save its output to a file while the cert is fetched.
 * The output may contain secrets, so the file is created owner-only (0600). */
static void dumpRdkssacliOutput(void)
{
    char buf[256];
    size_t n;
    int status;
    int fd = open(RDKSSACLI_DEBUG_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    FILE *out = (fd >= 0) ? fdopen(fd, "w") : NULL;
    FILE *pp = NULL;

    if (out == NULL) {
        COMMONUTILITIES_ERROR("%s: cannot open %s errno=%d (%s)\n", __FUNCTION__,
                              RDKSSACLI_DEBUG_FILE, errno, strerror(errno));
        if (fd >= 0) {
            close(fd);
        }
        return;
    }
    (void)fchmod(fd, 0600);

    pp = popen(RDKSSACLI_DEBUG_CMD, "r");
    if (pp == NULL) {
        COMMONUTILITIES_ERROR("%s: popen failed errno=%d (%s)\n", __FUNCTION__, errno, strerror(errno));
        fclose(out);
        return;
    }
    while ((n = fread(buf, 1, sizeof(buf), pp)) > 0) {
        fwrite(buf, 1, n, out);
    }
    status = pclose(pp);
    fprintf(out, "\n--- rdkssacli exit status=%d ---\n", status);
    fclose(out);
    COMMONUTILITIES_INFO("%s: rdkssacli output saved to %s (exit status=%d)\n", __FUNCTION__,
                         RDKSSACLI_DEBUG_FILE, status);
}
#endif

/**
 * @brief Retrieve mTLS certificate for upload operation
 */
#ifdef LIBRDKCERTSELECTOR

MtlsAuthStatus getCertificateForUpload(MtlsAuth_t *sec, rdkcertselector_h* pthisCertSel)
{
    char *certUri = NULL;
    char *certPass = NULL;
    char *engine = NULL;
    char *certFile = NULL;

    if (!sec || !pthisCertSel) {
        COMMONUTILITIES_ERROR("[%s:%d] Invalid parameters\n", __FUNCTION__, __LINE__);
        return MTLS_CERT_FETCH_FAILURE;
    }

#ifdef CURL_DEBUG
    dumpRdkssacliOutput();
#endif
    rdkcertselectorStatus_t certStat = rdkcertselector_getCert(*pthisCertSel, &certUri, &certPass);

#ifdef CURL_DEBUG
    /* DEBUG ONLY: prints the cert password in clear text */
    COMMONUTILITIES_INFO("[%s:%d] DEBUG getCert: status=%d certUri=%s certPass=%s engine=%s\n",
               __FUNCTION__, __LINE__, (int)certStat,
               certUri ? certUri : "(null)", certPass ? certPass : "(null)",
               rdkcertselector_getEngine(*pthisCertSel) ? rdkcertselector_getEngine(*pthisCertSel) : "(null)");
#endif
    if (certStat != certselectorOk || certUri == NULL || certPass == NULL) {
        COMMONUTILITIES_ERROR("[%s:%d] Failed to retrieve certificate for MTLS\n",
                   __FUNCTION__, __LINE__);

        rdkcertselector_free(pthisCertSel);

        if (*pthisCertSel == NULL) {
            COMMONUTILITIES_INFO("[%s:%d] Cert selector memory freed\n",
                       __FUNCTION__, __LINE__);
        } else {
            COMMONUTILITIES_ERROR("[%s:%d] Cert selector memory free failed\n",
                       __FUNCTION__, __LINE__);
        }

        return MTLS_CERT_FETCH_FAILURE;
    }

    /* Handle file:// URI scheme */
    certFile = certUri;
    if (strncmp(certFile, FILESCHEME, sizeof(FILESCHEME) - 1) == 0) {
        certFile += (sizeof(FILESCHEME) - 1);
    }

    /* Populate certificate name */
    strncpy(sec->cert_name, certFile, sizeof(sec->cert_name) - 1);
    sec->cert_name[sizeof(sec->cert_name) - 1] = '\0';

    /* Populate certificate password */
    strncpy(sec->key_pas, certPass, sizeof(sec->key_pas) - 1);
    sec->key_pas[sizeof(sec->key_pas) - 1] = '\0';

    /* Get engine (optional) */
    engine = rdkcertselector_getEngine(*pthisCertSel);
    if (engine == NULL) {
        sec->engine[0] = '\0';
    } else {
        strncpy(sec->engine, engine, sizeof(sec->engine) - 1);
        sec->engine[sizeof(sec->engine) - 1] = '\0';
    }

    /* Set certificate type to P12 */
    strncpy(sec->cert_type, "P12", sizeof(sec->cert_type) - 1);
    sec->cert_type[sizeof(sec->cert_type) - 1] = '\0';

    COMMONUTILITIES_INFO("[%s:%d] MTLS cert success. cert=%s, type=%s, engine=%s\n",
               __FUNCTION__, __LINE__, sec->cert_name, sec->cert_type, sec->engine);
#ifndef L2UPLOADENABLED
    rdkcertselector_free(pthisCertSel);
#endif
    return MTLS_CERT_FETCH_SUCCESS;

}

#endif

#ifdef LIBRDKCERTSELECTOR
/**
 * @brief Perform metadata POST with certificate rotation (Stage 1 - Public API)
 *
 * This function performs the Stage 1 metadata POST using mTLS and certificate
 * rotation support. On success, the S3 URL (or related response data) returned
 * by the server is written to the file specified by @p filepath_output.
 *
 * @param[in]  curl             Initialized CURL handle to use for the request.
 * @param[in]  upload_url       URL to which the metadata POST is sent.
 * @param[in]  filepath_output  Output file path where the S3 URL/response
 *                              from the metadata POST will be stored.
 * @param[in]  extra_fields     Additional POST fields to include in the request
 *                              (may be NULL if not needed).
 * @param[in]  pthisCertSel     Certificate selector handle used for mTLS
 *                              certificate rotation.
 * @param[out] sec_out          On success, receives the mTLS auth context that
 *                              should be reused for Stage 2.
 * @param[out] http_code_out    Receives the HTTP status code of the request.
 *
 * @return 0 on success, or -1 on failure.
 */
int performMetadataPostWithCertRotation(void *curl, const char *upload_url, const char *filepath_output,
                                        const char *extra_fields, rdkcertselector_h *pthisCertSel,
                                        MtlsAuth_t *sec_out, long *http_code_out)
{
    MtlsAuthStatus mtls_status;
    MtlsAuth_t sec;
    int curl_ret_code = -1;
    long http_code = 0;

    if (!curl || !upload_url || !filepath_output || !pthisCertSel || !sec_out || !http_code_out) {
        COMMONUTILITIES_ERROR("%s: Invalid parameters\n", __FUNCTION__);
        return -1;
    }

    *http_code_out = 0;

    /* Apply OCSP setting if enabled */
    if (__uploadutil_get_ocsp()) {
        CURLcode ret = curl_easy_setopt(curl, CURLOPT_SSL_VERIFYSTATUS, 1L);
        if (ret != CURLE_OK) {
            COMMONUTILITIES_ERROR("%s: CURLOPT_SSL_VERIFYSTATUS failed: %s\n",
                                __FUNCTION__, curl_easy_strerror(ret));
        }
    }

    /* Prepare FileUpload_t structure */
    FileUpload_t file_upload;
    memset(&file_upload, 0, sizeof(FileUpload_t));
    
    char urlbuf[URL_MAX];
    char pathbuf[PATHNAME_MAX];
    strncpy(urlbuf, upload_url, URL_MAX - 1);
    urlbuf[URL_MAX - 1] = '\0';
    strncpy(pathbuf, filepath_output, PATHNAME_MAX - 1);
    pathbuf[PATHNAME_MAX - 1] = '\0';
    
    file_upload.url = urlbuf;
    file_upload.pathname = pathbuf;
#ifdef L2UPLOADENABLED
    file_upload.sslverify = 0;
#else
    file_upload.sslverify = 1;
#endif
    file_upload.hashData = NULL;
    file_upload.pPostFields = (char*)extra_fields;

    do {
        memset(&sec, 0, sizeof(MtlsAuth_t));
        http_code = 0;

        /* Fetch certificate */
        mtls_status = getCertificateForUpload(&sec, pthisCertSel);
        if (mtls_status == MTLS_CERT_FETCH_FAILURE) {
            COMMONUTILITIES_ERROR("%s: Certificate fetch failed\n", __FUNCTION__);
            return -1;
        }

        /* Perform metadata POST with mTLS */
        curl_ret_code = performHttpMetadataPost(curl, &file_upload, &sec, &http_code);
        *http_code_out = http_code;

        if (curl_ret_code == 0 && http_code >= 200 && http_code < 300) {
            COMMONUTILITIES_INFO("%s: Metadata POST success (HTTP %ld)\n", __FUNCTION__, http_code);
            /* Save the successful certificate for Stage 2 */
            memcpy(sec_out, &sec, sizeof(MtlsAuth_t));
            __uploadutil_set_status(http_code, curl_ret_code);
            return 0;
        }

        COMMONUTILITIES_ERROR("%s: Metadata POST failed curl=%d http=%ld\n",
                   __FUNCTION__, curl_ret_code, http_code);

    } while (rdkcertselector_setCurlStatus(*pthisCertSel, curl_ret_code, upload_url) == TRY_ANOTHER);

    __uploadutil_set_status(http_code, curl_ret_code);
    return -1;
}
#endif

/**
 * @brief Perform S3 PUT with provided certificate (Stage 2 - Public API)
 */
int performS3PutWithCert(const char *s3_url, const char *src_file, MtlsAuth_t *sec)
{
    if (!s3_url || !src_file) {
        COMMONUTILITIES_ERROR("%s: Invalid parameters\n", __FUNCTION__);
        return -1;
    }

    int result = performS3PutUpload(s3_url, src_file, sec);
    
    if (result == 0) {
        COMMONUTILITIES_INFO("%s: S3 PUT success\n", __FUNCTION__);
    } else {
        COMMONUTILITIES_ERROR("%s: S3 PUT failed\n", __FUNCTION__);
    }
    
    return result;
}

/**
 * @brief Wrapper for metadata POST with certificate rotation - manages cert selector
 * @param upload_url Target URL for metadata POST
 * @param filepath_output Output (S3) URL stored inside this file.
 * @param extra_fields Extra POST fields (e.g., MD5), can be NULL
 * @param sec_out Output: successful certificate for Stage 2
 * @param http_code_out Output: HTTP response code
 * @return 0 on success, -1 on failure
 */
int performMetadataPostWithCertRotationEx(const char *upload_url, const char *filepath_output,
                                          const char *extra_fields, MtlsAuth_t *sec_out,
                                          long *http_code_out)
{
    if (!upload_url || !filepath_output || !sec_out || !http_code_out) {
        COMMONUTILITIES_ERROR("%s: Invalid parameters\n", __FUNCTION__);
        return -1;
    }

#if defined(DEVICE_EXTENDER) && defined(LIBRDKCONFIG_BUILD)
    {
        void *curl = NULL;
        MtlsAuth_t sec;
        FileUpload_t file_upload;
        char urlbuf[URL_MAX];
        char pathbuf[PATHNAME_MAX];
        int curl_ret_code = -1;
        long http_code = 0;
        int result = -1;

        if (fill_extender_p12_auth(&sec) != 0)
        {
            return -1;
        }

        curl = doCurlInit();
        if (!curl)
        {
            COMMONUTILITIES_ERROR("%s: Failed to initialize curl\n", __FUNCTION__);
            memset(sec.key_pas, 0, sizeof(sec.key_pas));
            return -1;
        }

        if (__uploadutil_get_ocsp())
        {
            CURLcode cret = curl_easy_setopt(curl, CURLOPT_SSL_VERIFYSTATUS, 1L);
            if (cret != CURLE_OK)
            {
                COMMONUTILITIES_ERROR("%s: CURLOPT_SSL_VERIFYSTATUS failed: %s\n",
                                      __FUNCTION__, curl_easy_strerror(cret));
            }
        }

        memset(&file_upload, 0, sizeof(file_upload));
        snprintf(urlbuf, sizeof(urlbuf), "%s", upload_url);
        snprintf(pathbuf, sizeof(pathbuf), "%s", filepath_output);
        file_upload.url = urlbuf;
        file_upload.pathname = pathbuf;
#ifdef L2UPLOADENABLED
        file_upload.sslverify = 0;
#else
        file_upload.sslverify = 1;
#endif
        file_upload.hashData = NULL;
        file_upload.pPostFields = (char *)extra_fields;

        curl_ret_code = performHttpMetadataPost(curl, &file_upload, &sec, &http_code);
        *http_code_out = http_code;
        if (curl_ret_code == 0 && http_code >= 200 && http_code < 300)
        {
            COMMONUTILITIES_INFO("%s: Extender metadata POST success (HTTP %ld)\n",
                                 __FUNCTION__, http_code);
            memcpy(sec_out, &sec, sizeof(sec));
            __uploadutil_set_status(http_code, curl_ret_code);
            result = 0;
        }
        else
        {
            COMMONUTILITIES_ERROR("%s: Extender metadata POST failed curl=%d http=%ld\n",
                                  __FUNCTION__, curl_ret_code, http_code);
            __uploadutil_set_status(http_code, curl_ret_code);
            result = -1;
        }
        memset(sec.key_pas, 0, sizeof(sec.key_pas));
        doStopUpload(curl);
        return result;
    }
#endif

#ifdef LIBRDKCERTSELECTOR
    void *curl = NULL;
    static rdkcertselector_h certSelector = NULL;
    int result = -1;

    /* Initialize certificate selector if not already done */
    if (!certSelector) {
        certSelector = rdkcertselector_new(NULL, NULL, "MTLS");
        if (!certSelector) {
            COMMONUTILITIES_ERROR("%s: Failed to initialize certificate selector\n", __FUNCTION__);
            return -1;
        }
    }

    /* Initialize curl */
    curl = doCurlInit();
    if (!curl) {
        COMMONUTILITIES_ERROR("%s: Failed to initialize curl\n", __FUNCTION__);
        return -1;
    }

    /* Apply OCSP setting if enabled */
    if (__uploadutil_get_ocsp()) {
        CURLcode ret = curl_easy_setopt(curl, CURLOPT_SSL_VERIFYSTATUS, 1L);
        if (ret != CURLE_OK) {
            COMMONUTILITIES_ERROR("%s: CURLOPT_SSL_VERIFYSTATUS failed: %s\n",
                                __FUNCTION__, curl_easy_strerror(ret));
        }
    }

    /* Call the actual rotation function */
    result = performMetadataPostWithCertRotation(curl, upload_url, filepath_output,
                                                 extra_fields, &certSelector,
                                                 sec_out, http_code_out);

    /* Cleanup curl */
    doStopUpload(curl);

    return result;
#else
    COMMONUTILITIES_ERROR("%s: Not supported without LIBRDKCERTSELECTOR\n", __FUNCTION__);
    return -1;
#endif
}

#ifdef _PLATFORM_BANANAPI_R4_
int performMetapostDataWithoutCert(const char *url, const char *filepath)
{
    CURLcode ret_code = CURLE_OK;
    long http_code = 0;
    char fileFullpath[1024] = {0};
    void *curl = NULL;
    curl_mime *mime = NULL;
    curl_mimepart *part = NULL;

    /* Initialize curl */
    curl = doCurlInit();
    if (!curl) {
        COMMONUTILITIES_ERROR("%s: Failed to initialize curl\n", __FUNCTION__);
        return -1;
    }

    snprintf(fileFullpath, sizeof(fileFullpath), "/minidumps/%s",filepath);
    COMMONUTILITIES_INFO("%s: fileFullpath = %s \n", __FUNCTION__, fileFullpath);

    /* Verify file exists */
    if(access(fileFullpath, F_OK)!= 0) {
        COMMONUTILITIES_ERROR("%s: File not found: %s\n", __FUNCTION__, fileFullpath);
        ret_code = CURLE_READ_ERROR;
        goto cleanup;
    }

    mime = curl_mime_init(curl);
    if (!mime) {
        COMMONUTILITIES_ERROR("%s: curl_mime_init failed\n", __FUNCTION__);
        ret_code = CURLE_OUT_OF_MEMORY;
        goto cleanup;
    }
    part = curl_mime_addpart(mime);
    if (!part) {
        COMMONUTILITIES_ERROR("%s: curl_mime_addpart failed\n", __FUNCTION__);
        ret_code = CURLE_OUT_OF_MEMORY;
        goto cleanup;
    }
    ret_code = curl_mime_name(part, "files");
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: curl_mime_name failed (%s)\n", __FUNCTION__, curl_easy_strerror(ret_code));
        goto cleanup;
    }
    ret_code = curl_mime_filedata(part, fileFullpath);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: curl_mime_filedata failed (%s)\n", __FUNCTION__, curl_easy_strerror(ret_code));
        goto cleanup;
    }
    /* Set URL */
    ret_code = curl_easy_setopt(curl, CURLOPT_URL, url);
    if(ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_URL failed (%s)\n", __FUNCTION__, curl_easy_strerror(ret_code));
        goto cleanup;
    }
    /* Set mime */
    ret_code = curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_MIMEPOST failed (%s)\n", __FUNCTION__, curl_easy_strerror(ret_code));
        goto cleanup;
    }
    ret_code = curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_VERBOSE failed (%s)\n", __FUNCTION__, curl_easy_strerror(ret_code));
        goto cleanup;
    }
    ret_code = curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_CONNECTTIMEOUT failed (%s)\n", __FUNCTION__, curl_easy_strerror(ret_code));
        goto cleanup;
    }
    ret_code = curl_easy_setopt(curl, CURLOPT_TIMEOUT, 600L);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: CURLOPT_TIMEOUT failed (%s)\n", __FUNCTION__, curl_easy_strerror(ret_code));
        goto cleanup;
    }
    /* Perform Request */
    ret_code = curl_easy_perform(curl);
    if (ret_code != CURLE_OK) {
        COMMONUTILITIES_ERROR("%s: curl_easy_perform failed: %s\n", __FUNCTION__, curl_easy_strerror(ret_code));
	goto cleanup;
    }

    /* Extract HTTP code */
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    COMMONUTILITIES_INFO( "%s: HTTP response code=%ld\n", __FUNCTION__, http_code);

    /* Report status for enhanced wrapper functions */
    __uploadutil_set_status(http_code, (int)ret_code);

cleanup:
    if (mime)
    {
        curl_mime_free(mime);
        mime = NULL;
    }
    if (curl)
    {
        /* Cleanup curl */
        doStopUpload(curl);
    }
    if (ret_code != CURLE_OK || http_code < 200 || http_code >= 300)
    {
        COMMONUTILITIES_ERROR("%s: upload failed (curl=%s, HTTP=%ld)\n", __FUNCTION__, curl_easy_strerror(ret_code), http_code);
        return -1;
    }

    COMMONUTILITIES_INFO("%s: upload successful\n", __FUNCTION__);
    return 0;
}
#endif
