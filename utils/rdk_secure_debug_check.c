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
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parseNonNegativeJsonInteger(const char *value, uint64_t *result) {
    char *end = NULL;
    unsigned long long parsed;

    if (!value || value[0] == '\0' || value[0] == '-' || !result) return false;

    for (const char *digit = value; *digit; ++digit)
    {
        if (*digit < '0' || *digit > '9')
            return false;
    }

    errno = 0;
    parsed = strtoull(value, &end, 10);
    if (errno == ERANGE || !end || *end != '\0' || parsed > UINT64_MAX) return false;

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
    if (argc == 1) return RDK_isDbgSrvUnlocked() ? 0 : 1;

    if (argc == 2 && strcmp(argv[1], "ssh") == 0)
    {
        char iatBuffer[64] = {0};
        char expiryBuffer[64] = {0};
        uint64_t iat = 0;
        uint64_t expiry = 0;
        time_t currentTime;

        if (!getSecureDebugJsonValue("/iat", iatBuffer, sizeof(iatBuffer))) {
            fprintf(stderr, "Failed to retrieve SSH issued-at timestamp\n");
            return 1;
        }
        if (!getSecureDebugJsonValue("/data/0/value/data/ssh/expiry", expiryBuffer, sizeof(expiryBuffer))) {
            fprintf(stderr, "Failed to retrieve SSH expiry timestamp\n");
            return 1;
        }
        if (!parseNonNegativeJsonInteger(iatBuffer, &iat) || !parseNonNegativeJsonInteger(expiryBuffer, &expiry)) {
            fprintf(stderr, "SSH timestamps are not valid non-negative integers\n");
            return 1;
        }

        currentTime = getCurrentSysTimeSec();
        if (currentTime == (time_t)-1 || currentTime < 0 || currentTime == 0)
        {
            fprintf(stderr, "Failed to retrieve the current system time\n");
            return 1;
        }

        return ((uint64_t)currentTime >= iat && (uint64_t)currentTime < expiry) ? 0 : 1;
    }

    fprintf(stderr, "Usage: rdk-secure-debug-check [ssh]\n");
    return 1;
}
