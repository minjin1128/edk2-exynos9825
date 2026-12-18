// NetAdapterCx owns the adapter policy. WDI owns the privacy exemptions.
// Only the serial command/receive worker accesses WDI fields and flags.
struct CX_NET_RECEIVE {
    ULONGLONG Run;
    CX_RX_FILTER Policy;
    BOOLEAN Seen;
};
