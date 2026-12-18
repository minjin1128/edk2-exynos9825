#include <thread>
#define NTAPI
using SIZE_T=size_t;
struct NET_ADAPTER_LINK_LAYER_ADDRESS { USHORT Length; UCHAR Address[32]; };
struct MockFilter { unsigned mask; size_t n=0; const NET_ADAPTER_LINK_LAYER_ADDRESS *list=nullptr; };
using NETRECEIVEFILTER=const MockFilter *;
using EVT_NET_ADAPTER_SET_RECEIVE_FILTER=void(NETADAPTER,NETRECEIVEFILTER);
enum NET_PACKET_FILTER_FLAGS : unsigned {
    NetPacketFilterFlagDirected=1,NetPacketFilterFlagMulticast=2,
    NetPacketFilterFlagAllMulticast=4,NetPacketFilterFlagBroadcast=8
};
struct NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES {
    NET_PACKET_FILTER_FLAGS SupportedPacketFilters;
    size_t MaximumMulticastAddresses;
    EVT_NET_ADAPTER_SET_RECEIVE_FILTER *cb;
};
static auto NetReceiveFilterGetPacketFilter(NETRECEIVEFILTER f){return f->mask;}
static auto NetReceiveFilterGetMulticastAddressCount(NETRECEIVEFILTER f){return f->n;}
static auto NetReceiveFilterGetMulticastAddressList(NETRECEIVEFILTER f){assert(f->n && f->n<=32);return f->list;}
static void NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES_INIT(NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES *c,EVT_NET_ADAPTER_SET_RECEIVE_FILTER *fn){c->cb=fn;}
static EVT_NET_ADAPTER_SET_RECEIVE_FILTER *live;
static void NetAdapterSetReceiveFilterCapabilities(NETADAPTER a,const NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES *c){
    assert(a && c->SupportedPacketFilters==15 && c->MaximumMulticastAddresses==32);live=c->cb;
}
static struct { WDFDEVICE Device; } ctx;
static auto AdapterLink(NETADAPTER){return &ctx;}
