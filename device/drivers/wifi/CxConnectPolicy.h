// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once

// Optional RSNA lists narrow the legacy Windows profile. A cipher and an AKM
// must match in the same pair for the WPA2-Personal association we report.
static bool RsnaAllowsPskCcmp(const WDI_CONNECT_PARAMETERS_CONTAINER &params)
{
    if (params.Optional.RsnaAkmSuites_IsPresent) {
        const auto &akms = params.RsnaAkmSuites;
        if (!akms.pElements) return false;
        ULONG index = 0;
        while (index < akms.ElementCount && akms.pElements[index] != rsna_akm_psk)
            ++index;
        if (index == akms.ElementCount) return false;
    }
    if (!params.Optional.RsnaAkmCipherSuites_IsPresent) return true;

    const auto &pairs = params.RsnaAkmCipherSuites;
    if (!pairs.pElements) return false;
    for (ULONG index = 0; index < pairs.ElementCount; ++index) {
        const auto &pair = pairs.pElements[index];
        if (pair.akm == rsna_akm_psk && pair.cipher == rsna_cipher_ccmp_128)
            return true;
    }
    return false;
}
