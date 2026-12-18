#pragma once
// Included after the kernel's ntddk.h; shared by C transport and C++ station.
// This immutable binding belongs to one retired/drained credit pool and peer.
// Its owner holds the adapter reference for the complete lifetime of the pool.
typedef struct {
    void *Adapter;
    ULONGLONG Run, Association;
    void (*Receive)(void *Adapter, ULONGLONG Run, ULONGLONG Association,
                    UCHAR IfId, USHORT Flags, const UCHAR *CpuBytes, USHORT Length);
} N976N_NET_RX_SINK;
