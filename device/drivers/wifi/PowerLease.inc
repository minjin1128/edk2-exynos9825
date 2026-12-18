// SPDX-License-Identifier: MIT
// A zero integer returned by DENT is a completed AML refusal. Query DGEN
// before the normal DEXT cancellation can itself burn the requested cookie.
// A lost or failed DENT transport never delays the existing fence.
static NTSTATUS BindEvaluate(void *object,PORT_METHOD method,ULONG cookie,ULONG *reply)
{
    WDFDEVICE device=(WDFDEVICE)object;
    BIND_POWER *r=&PortContext(device)->BindPower;
    NTSTATUS status=Evaluate(object,method,cookie,reply);
    if (!r->Nonce || r->FirstFailed) return status;
    if (method==PortGeneration && status==STATUS_SUCCESS) {
        r->HighValid=1; r->HighBefore=*reply;
    }
    if (method==PortEnter) {
        r->EnterCalled=1; r->Token=cookie; r->EnterIoStatus=(unsigned)status;
        if (status==STATUS_SUCCESS) {
            r->EnterReply=*reply;
            if (!*reply) {
                ULONG after=0;
                r->CheckRequested=1;
                r->CheckStatus=(unsigned)Evaluate(object,PortGeneration,0,&after);
                if (r->CheckStatus==0) r->HighAfter=after;
            }
        }
    }
    return status;
}
