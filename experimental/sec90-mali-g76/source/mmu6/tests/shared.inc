/* SPDX-License-Identifier: GPL-2.0
 * Minimal fixed-resource KMDF model for the real, unmodified ClockShare.c. */
#define CmResourceShareShared 3
#define STATUS_INVALID_PARAMETER (-6)
#define _Use_decl_annotations_
typedef unsigned short USHORT;
typedef void VOID;
typedef struct {
    unsigned Type, ShareDisposition, Flags, Option;
    ULONGLONG min,max,length;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR;
typedef struct {ULONG n; IO_RESOURCE_DESCRIPTOR slot[4];} List, *WDFIORESLIST;
typedef struct {ULONG n; List alt[2];} Reqs, *WDFIORESREQLIST;
typedef NTSTATUS EVT_WDF_DEVICE_FILTER_RESOURCE_REQUIREMENTS(WDFDEVICE,WDFIORESREQLIST);
typedef struct {EVT_WDF_DEVICE_FILTER_RESOURCE_REQUIREMENTS *EvtDeviceFilterRemoveResourceRequirements;}
    WDF_FDO_EVENT_CALLBACKS, *PWDFDEVICE_INIT;
#define WDF_FDO_EVENT_CALLBACKS_INIT(p) memset((p),0,sizeof(*(p)))
#define WdfFdoInitSetEventCallbacks(d,c) (*(d)=*(c))
#define WdfIoResourceRequirementsListGetCount(r) ((r)->n)
#define WdfIoResourceRequirementsListGetIoResList(r,i) (&(r)->alt[i])
#define WdfIoResourceListGetCount(l) ((l)->n)
#define WdfIoResourceListGetDescriptor(l,i) (&(l)->slot[i])
#define WdfIoResourceListUpdateDescriptor(l,p,i) ((l)->slot[i]=*(p))
static ULONGLONG RtlIoDecodeMemIoResource(PIO_RESOURCE_DESCRIPTOR d,void *a,ULONGLONG *min,ULONGLONG *max)
{assert(!a); *min=d->min; *max=d->max; return d->length;}
#include "../irq/ClockShare.c"
static unsigned clockTests(void)
{
    WDF_FDO_EVENT_CALLBACKS init={0};
    N976nClockShareRegister(&init);
    assert(init.EvtDeviceFilterRemoveResourceRequirements==N976nClockShareFilter);
    assert(N976nClockShareFilter(NULL,NULL)==STATUS_INVALID_PARAMETER);
    Reqs r={.n=2};
    for(unsigned k=0;k<2;k++){
        r.alt[k].n=4;
        for(unsigned i=0;i<4;i++)r.alt[k].slot[i]=(IO_RESOURCE_DESCRIPTOR){
            3,1,(i==3?k:i!=2),17,G76Pa[i],G76Pa[i]+G76Len[i]-1,G76Len[i]};
    }
    for(unsigned i=0;i<7;i++){
        Reqs trial=r;
        IO_RESOURCE_DESCRIPTOR *d=&trial.alt[1].slot[3];
        switch(i){
        case 0:d->Type=4;break;
        case 1:d->ShareDisposition=2;break;
        case 2:d->Flags=2;break;
        case 3:d->min++;break;
        case 4:d->max--;break;
        case 5:d->length=0x1000;break;
        default:trial.alt[1].n=3;
        }
        Reqs before=trial;
        assert(N976nClockShareFilter(NULL,&trial)==STATUS_DEVICE_CONFIGURATION_ERROR);
        assert(!memcmp(&trial,&before,sizeof(trial)));
    }
    Reqs golden=r;
    for(unsigned k=0;k<2;k++)golden.alt[k].slot[3].ShareDisposition=3;
    for(unsigned i=0;i<2;i++){
        assert(!init.EvtDeviceFilterRemoveResourceRequirements(NULL,&r));
        assert(!memcmp(&r,&golden,sizeof(r)));
    }
    return 10;
}
