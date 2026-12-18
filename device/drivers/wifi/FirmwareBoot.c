// SPDX-License-Identifier: MIT
#include "FirmwareBoot.h"

#define FW_TRANSFER 2048u       /* KOR12 dhd_pcie.c MEMBLOCK */
#define FW_SEED_BYTES 128u
#define FW_TIMEOUT_MS 2000u

static uint32_t Le32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int InRam(const struct FW_IMAGE *image, uint32_t addr, uint32_t bytes)
{
    return !(addr & 3u) && addr >= image->RamBase && bytes <= image->RamBytes &&
           addr - image->RamBase <= image->RamBytes - bytes;
}

static int Transfer(const struct FW_BOOT_PORT *port, uint32_t token, uint32_t addr,
                    const uint8_t *src, uint32_t bytes, uint32_t *verified)
{
    while (bytes) {
        uint32_t count = bytes < FW_TRANSFER ? bytes : FW_TRANSFER;
        if (port->Check(port->Context, token, 1) != 1 ||
            port->WriteVerify(port->Context, addr, src, count) != 1) return 0;
        src += count;
        addr += count;
        bytes -= count;
        if (verified) *verified += count;
    }
    return 1;
}

static int Read(const struct FW_BOOT_PORT *port, uint32_t token,
                uint32_t addr, uint32_t *value)
{
    return port->Check(port->Context, token, 0) == 1 &&
           port->Read32(port->Context, addr, value) == 1;
}

int N976nBootFirmware(const struct FW_BOOT_PORT *port, uint32_t token,
                      const struct FW_IMAGE *image, struct FW_RECEIPT *receipt)
{
    static const uint8_t zero[4] = {0};
    /* bcm_rand_metadata_t is count, signature, both little endian. */
    static const uint8_t metadata[8] = {128, 0, 0, 0, 0xde, 0xc0, 0xed, 0xfe};
    uint32_t end, varAddr, seedAddr, words, varToken, vector, shared = 0, queues, flow;
    unsigned long long start, now, previous;
    if (!receipt || receipt->Stage != FwCold) return 0;
    receipt->Stage = FwRefused;
    if (!port || !port->Check || !port->HaltCr4 || !port->StartCr4 ||
        !port->WriteVerify || !port->Read32 || !port->NowMs || !port->WaitSlice ||
        !image || !image->Program || !image->PackedVars || !image->RandomSeed || !token) return 0;
    /* The CPU alias for the reset vector must not overlap dongle RAM.
     * All remaining offset/length calculations are inside the exclusive BAR. */
    if (image->RamBase < 4 || image->RamBase > image->Bar2Bytes ||
        image->RamBytes > image->Bar2Bytes - image->RamBase ||
        (image->RamBase | image->ProgramBytes | image->PackedBytes | image->RamBytes) & 3u ||
        image->ProgramBytes < 4 || image->PackedBytes < 8 ||
        image->PackedBytes > image->RamBytes ||
        image->RamBytes - image->PackedBytes < sizeof(metadata) + FW_SEED_BYTES) return 0;
    end = image->RamBase + image->RamBytes;
    varAddr = end - image->PackedBytes;
    seedAddr = varAddr - (uint32_t)sizeof(metadata) - FW_SEED_BYTES;
    if (image->ProgramBytes > seedAddr - image->RamBase) return 0;
    words = (image->PackedBytes - 4u) / 4u;
    varToken = Le32(image->PackedVars + image->PackedBytes - 4u);
    if (words > 0xffffu || (varToken & 0xffffu) != words ||
        (varToken >> 16) != (words ^ 0xffffu)) return 0;
    if (port->Check(port->Context, token, 0) != 1) return 0;
    receipt->Token = token;
    receipt->Stage = FwHalting;
    if (port->HaltCr4(port->Context) != 1 ||
        !Transfer(port, token, end - 4u, zero, 4, NULL)) return 0;
    receipt->Stage = FwWriteImage;
    if (!Transfer(port, token, image->RamBase, image->Program, image->ProgramBytes,
                  &receipt->ImageVerified)) return 0;
    receipt->Stage = FwWriteVariables;
    if (!Transfer(port, token, varAddr, image->PackedVars, image->PackedBytes, NULL) ||
        !Transfer(port, token, varAddr - 8u, metadata, sizeof(metadata), NULL) ||
        !Transfer(port, token, seedAddr, image->RandomSeed, FW_SEED_BYTES, NULL)) return 0;
    receipt->Stage = FwResetVector;
    if (port->Check(port->Context, token, 1) != 1 ||
        port->Read32(port->Context, 0, &vector) != 1 || vector == 0xffffffffu ||
        !Transfer(port, token, 0, image->Program, 4, NULL)) return 0;
    receipt->Stage = FwStarting;
    if (port->Check(port->Context, token, 1) != 1) return 0;
    if (port->StartCr4(port->Context) != 1) return 0;
    start = previous = port->NowMs(port->Context);
    receipt->Stage = FwWaitShared;
    for (unsigned poll = 0; poll <= FW_TIMEOUT_MS; ++poll) {
        if (!Read(port, token, end - 4u, &shared)) return 0;
        now = port->NowMs(port->Context);
        receipt->Polls++;
        if (now < previous || now - start > FW_TIMEOUT_MS) return 0;
        receipt->WaitMs = (uint32_t)(now - start);
        if (shared && shared != varToken) break;
        if (now - start == FW_TIMEOUT_MS || poll == FW_TIMEOUT_MS) return 0;
        previous = now;
        port->WaitSlice(port->Context);
    }
    receipt->Shared = shared;
    receipt->Stage = FwReadShared;
    if (!InRam(image, shared, 0x34) || shared + 0x34 > end - 4u) return 0;
    receipt->SharedPublished = 1;
    if (!Read(port, token, shared, &receipt->Flags) ||
        receipt->Flags == 0xffffffffu || (receipt->Flags & 0x600u)) return 0;
    uint32_t abi = receipt->Flags & 0xffu;
    /* Do not decode an unrecognised layout. The publication receipt survives. */
    if (abi < 5 || abi > 7) return 0;
    if (!Read(port, token, shared + 0x1c, &receipt->Fwid) ||
        !Read(port, token, shared + 0x30, &receipt->RingInfo)) return 0;
    uint32_t ringBytes = abi == 5 ? 0x38u : 0x3cu;
    if (!InRam(image, receipt->RingInfo, ringBytes) ||
        receipt->RingInfo + ringBytes > end - 4u ||
        !Read(port, token, receipt->RingInfo + 0x34, &flow)) return 0;
    receipt->MaxFlowRings = flow & 0xffffu;
    if (abi == 5) {
        receipt->SubmissionQueues = receipt->MaxFlowRings;
        receipt->CompletionRings = 3; /* BCMPCIE_D2H_COMMON_MSGRINGS */
    } else {
        if (!Read(port, token, receipt->RingInfo + 0x38, &queues)) return 0;
        receipt->SubmissionQueues = flow >> 16;
        receipt->CompletionRings = queues & 0xffffu;
    }
    if (!receipt->MaxFlowRings || !receipt->SubmissionQueues || !receipt->CompletionRings ||
        receipt->MaxFlowRings > receipt->SubmissionQueues ||
        port->Check(port->Context, token, 0) != 1) return 0;
    receipt->Stage = FwReady;
    return 1;
}
