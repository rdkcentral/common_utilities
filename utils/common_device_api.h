/*
 * Copyright 2023 Comcast Cable Communications Management, LLC
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef DEVICE_UTILS_H_
#define DEVICE_UTILS_H_

#include "rdk_fwdl_utils.h"
#include "system_utils.h"
#include "json_parse.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <sys/file.h>
#include <fcntl.h>
#include <errno.h>

#ifndef GTEST_ENABLE
#define BOOTSTRAP_FILE          "/opt/secure/RFC/bootstrap.ini"
#define PARTNER_ID_FILE         "/opt/www/authService/partnerId3.dat"
#define DEVICE_PROPERTIES_FILE  "/etc/device.properties"
#define VERSION_FILE            "/version.txt"
#define ESTB_MAC_FILE           "/tmp/.estb_mac"
#define OUTPUT_JSON_FILE        "/opt/output.json"
#define OUTPUT_JSON_FILE_X86    "/tmp/output.json"
#define TIMEZONE_DST_FILE       "/opt/persistent/timeZoneDST"
#define TIMEZONE_OFFSET_MAP     "/etc/timeZone_offset_map"
#define SECURE_DEBUG_STATE_FILE "/opt/enable_secure_dbg"
#else
#define BOOTSTRAP_FILE          "/tmp/bootstrap.ini"
#define PARTNER_ID_FILE         "/tmp/partnerId3.dat"
#define DEVICE_PROPERTIES_FILE  "/tmp/device.properties"
#define VERSION_FILE            "/tmp/version.txt"
#define ESTB_MAC_FILE           "/tmp/estbmacfile"
#define OUTPUT_JSON_FILE        "/tmp/output.json"
#define OUTPUT_JSON_FILE_X86    "/tmp/output.json"
#define TIMEZONE_DST_FILE       "/tmp/timeZoneDST"
#define TIMEZONE_OFFSET_MAP     "/tmp/timeZone_offset_map"
#define SECURE_DEBUG_STATE_FILE "/tmp/enable_secure_dbg"

#endif

#define SECURE_DEBUG_CONFIG_FILE_PATH "/opt/secure/SecureDebugConfig.json"

/* function GetAccountID - gets the account ID of the device.

        Usage: size_t GetAccountID <char *pAccountID> <size_t szBufSize>

            pAccountID - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetAccountID(char *pAccountID, size_t szBufSize);

/* function GetModelNum - gets the model number of the device.

        Usage: size_t GetModelNum <char *pModelNum> <size_t szBufSize>

            pModelNum - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetModelNum(char *pModelNum, size_t szBufSize );

/* function GetMFRName - gets the manufacturer of the device.
        Usage: size_t GetMFRName <char *pMFRName> <size_t szBufSize>
            pMFRName - pointer to a char buffer to store the output string.
            szBufSize - the size of the character buffer in argument 1.
            RETURN - number of characters copied to the output buffer.
*/
size_t GetMFRName(char *pMFRName, size_t szBufSize );

/* function GetBuildType - gets the build type of the device in lowercase. Optionally, sets an enum
    indication the build type.
    Example: vbn or prod or qa or dev

        Usage: size_t GetBuildType <char *pBuildType> <size_t szBufSize> <BUILDTYPE *peBuildTypeOut>

            pBuildType - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            peBuildTypeOut - a pointer to a BUILDTYPE enum or NULL if not needed by the caller.
                Contains an enum indicating the buildtype if not NULL on function exit.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetBuildType(char *pBuildType, size_t szBufSize, BUILDTYPE *peBuildTypeOut);

/*
 * Determines whether debug services are enabled.
 *
 * Access is enabled based on build type and applicable runtime
 * configuration. SIGNEDLAB additionally requires the configured
 * secure debug enablement state.
 *
 * RETURN - true if debug services are unlocked, false otherwise.
 */
bool RDK_isDbgSrvUnlocked(void);

/* Retrieves a value from the installed secure debug JSON configuration.
 * jsonPath uses JSON Pointer syntax, for example "/data/0/value/data/ssh/expiry".
 * The serialized cJSON value is copied to responseBuf without truncation.
 */
bool getSecureDebugJsonValue(const char *jsonPath, char *responseBuf, size_t responseBufSize);

/* function GetFirmwareVersion - gets the firmware version of the device.

        Usage: size_t GetFirmwareVersion <char *pFWVersion> <size_t szBufSize>

            pFWVersion - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetFirmwareVersion(char *pFWVersion, size_t szBufSize);

/* function GetEstbMac - gets the eSTB MAC address of the device.

        Usage: size_t GetEstbMac <char *pEstbMac> <size_t szBufSize>

            pEstbMac - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetEstbMac(char *pEstbMac, size_t szBufSize );

/* function GetPartnerId - gets the partner ID of the device.

        Usage: size_t GetPartnerId <char *pPartnerId> <size_t szBufSize>

            pPartnerId - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetPartnerId( char *pPartnerId, size_t szBufSize );

/* function CurrentRunningInst - gets the running instance of binary

        Usage: const char *file File name of service lock file


         RETURN - return TRUE if the any instance already running otherwise false
*/
bool CurrentRunningInst(const char *file);

/* function GetUTCTime - gets a formatted UTC device time. Example:
    Tue Jul 12 21:56:06 UTC 2022 
        Usage: size_t GetUTCTime <char *pUTCTime> <size_t szBufSize>
 
            pUTCTime - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetUTCTime( char *pUTCTime, size_t szBufSize );

/* function GetCapabilities - gets the device capabilities.
 
        Usage: size_t GetCapabilities <char *pCapabilities> <size_t szBufSize>
 
            pCapabilities - pointer to a char buffer to store the output string.

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetCapabilities( char *pCapabilities, size_t szBufSize );



/* function GetTimezone - gets the timezone of the device.

        Usage: size_t GetTimezone <char *pTimezone> <const char *cpuArch> <size_t szBufSize>

            pTimezone - pointer to a char buffer to store the output string.

            cpuArch - the CPU architecture (can be NULL).

            szBufSize - the size of the character buffer in argument 1.

            RETURN - number of characters copied to the output buffer.
*/
size_t GetTimezone( char *pTimezone, const char *cpuArch, size_t szBufSize );

/* function GetFileContents - gets the contents of a file into a dynamically allocated buffer.

        Usage: size_t GetFileContents <char **pOut> <char *pFileName>

            pOut - the address of a char pointer (char **) where the dynamically allocated
                    character buffer will be located.

            pFileName - the name of the file to read.

            RETURN - number of characters copied to the output buffer.

            Notes - GetFileContents uses malloc to allocate the the buffer where the string is stored.
                    The caller must use free(*pOut) when done using the buffer to avoid memory leaks.
*/
size_t GetFileContents( char **pOut, char *pFileName );

/* function makeHttpHttps - converts http:// URLs to https:// in place.

        Usage: size_t makeHttpHttps <char *pIn> <size_t szpInSize>

            pIn - pointer to a char buffer containing the URL to modify.

            szpInSize - the size of the character buffer in argument 1.

            RETURN - new length of the string after modification.
*/
size_t makeHttpHttps( char *pIn, size_t szpInSize );

/* function get_system_uptime - gets the system uptime in seconds.

        Usage: bool get_system_uptime <double *uptime>

            uptime - pointer to a double to store the uptime value.

            RETURN - true if successful, false on error.
*/
bool get_system_uptime(double *uptime);



size_t stripinvalidchar( char *pIn, size_t szIn );

/**
 * @brief Retrieves secure debug capabilities for the specified application.
 *
 * Checks whether secure debug is unlocked and returns the matching application's
 * capabilities as a JSON string.
 *
 * @param appsDebugId Application ID for which capabilities are requested.
 * @param responseBuf Caller-provided output buffer for the JSON response.
 * @param responseBufSize Size of the output buffer in bytes.
 *
 * @return true if the configuration is retrieved successfully, false otherwise.
 */
bool getSecureDebugConfig(const char *appsDebugId, char *responseBuf, size_t responseBufSize);

#endif
