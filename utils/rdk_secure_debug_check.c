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

#include "common_device_api.h"
#include "rdkv_cdl_log_wrapper.h"
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parseNonNegativeJsonInteger(const char *value, uint64_t *result) {
    unsigned long long parsed;

    if (!value || value[0] == '\0' || !result) return false;

    for (const char *digit = value; *digit; ++digit)
    {
        if (*digit < '0' || *digit > '9')
            return false;
    }

    errno = 0;
    parsed = strtoull(value, NULL, 10);
    if (errno == ERANGE || parsed > UINT64_MAX) return false;

    *result = (uint64_t)parsed;
    return true;
}

/*
 * Checks whether secure debug services are unlocked.
 *
 * Exit status:
 * 0 - debug services are unlocked
 * 1 - debug services are locked
 */
int main(int argc, char *argv[]) {
    int result = 1;

    log_init();

    if (argc == 1) {
        result = RDK_isDbgSrvUnlocked() ? 0 : 1;
        log_exit();
        return result;
    }

    if (argc == 2 && strcmp(argv[1], "ssh") == 0)
    {
        char nbfBuffer[64] = {0};
        char expBuffer[64] = {0};
        uint64_t nbf = 0;
        uint64_t exp = 0;
        time_t currentTime;

        if (!getSecureDebugJsonValue("/nbf", nbfBuffer, sizeof(nbfBuffer))) {
            COMMONUTILITIES_INFO("Failed to retrieve SSH nbf timestamp\n");
            fprintf(stderr, "Failed to retrieve SSH nbf timestamp\n");
            log_exit();
            return 1;
        }
        if (!getSecureDebugJsonValue("/exp", expBuffer, sizeof(expBuffer))) {
            COMMONUTILITIES_INFO("Failed to retrieve SSH exp timestamp\n");
            fprintf(stderr, "Failed to retrieve SSH exp timestamp\n");
            log_exit();
            return 1;
        }
        if (!parseNonNegativeJsonInteger(nbfBuffer, &nbf) || !parseNonNegativeJsonInteger(expBuffer, &exp)) {
            COMMONUTILITIES_INFO("SSH timestamps are not valid non-negative integers\n");
            fprintf(stderr, "SSH timestamps are not valid non-negative integers\n");
            log_exit();
            return 1;
        }

        currentTime = getCurrentSysTimeSec();
        if (currentTime <= 0)
        {
            COMMONUTILITIES_INFO("Failed to retrieve the current system time\n");
            fprintf(stderr, "Failed to retrieve the current system time\n");
            log_exit();
            return 1;
        }

        COMMONUTILITIES_INFO("SSH Time Validation: nbf=%llu, currentTime=%lld, exp=%llu\n", (unsigned long long)nbf, (long long)currentTime, (unsigned long long)exp);
        fprintf(stdout, "SSH Time Validation: nbf=%llu, currentTime=%lld, exp=%llu\n", (unsigned long long)nbf, (long long)currentTime, (unsigned long long)exp);
        if ((uint64_t)currentTime >= nbf && (uint64_t)currentTime < exp) {
            COMMONUTILITIES_INFO("SSH Time Validation Result: VALID - Current time is within the permitted validity window\n");
            fprintf(stdout, "SSH Time Validation Result: VALID - Current time is within the permitted validity window\n");
            log_exit();
            return 0;
        }

        COMMONUTILITIES_INFO("SSH Time Validation Result: INVALID - Current time is outside the permitted validity window\n");
        fprintf(stdout, "SSH Time Validation Result: INVALID - Current time is outside the permitted validity window\n");
        log_exit();
        return 1;
    }

    fprintf(stderr, "Usage: rdk-secure-debug-check [ssh]\n");
    log_exit();
    return 1;
}
