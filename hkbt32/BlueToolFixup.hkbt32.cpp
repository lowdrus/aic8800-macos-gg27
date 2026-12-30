// BlueToolFixup experiment for AIC 8800D80 / 26B131.
// Plugin scaffolding derived from BrcmPatchRAM (Dhinak G, Acidanthera).
#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#include <Headers/kern_version.hpp>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <kern/task.h>
#include <sys/types.h>
#include <sys/proc.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSIterator.h>
#include <kern/thread_call.h>
#include <kern/clock.h>
#include <stddef.h>

#define MODULE_SHORT "btlfx"
class EXPORT BlueToolFixup : public IOService {
    OSDeclareDefaultStructors(BlueToolFixup)
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
};
OSDefineMetaClassAndStructors(BlueToolFixup, IOService)

#if defined(__x86_64__)
// Layout checked against the scalar and structure offsets in the exact 26B131
// _ControlRequest and copyMemoryDescriptorFromArguments disassembly.
static_assert(offsetof(IOExternalMethodArguments, scalarInput)==0x20,"scalar ABI");
static_assert(offsetof(IOExternalMethodArguments, scalarInputCount)==0x28,"count ABI");
static_assert(offsetof(IOExternalMethodArguments, structureInput)==0x30,"inline ABI");
static_assert(offsetof(IOExternalMethodArguments, structureInputSize)==0x38,"size ABI");
static_assert(offsetof(IOExternalMethodArguments, structureInputDescriptor)==0x40,"descriptor ABI");
static_assert(offsetof(IOExternalMethodArguments, structureOutputDescriptor)==0x68,"output descriptor ABI");
static constexpr bool hkbt32Allowed(uint16_t op, uint8_t len) {
    // Only zero-parameter opcodes already tested on this exact controller.
    return len==0 && (op==0x0c03 || op==0x1001 || op==0x1002 ||
          op==0x1003 || op==0x1009 || op==0x2002 || op==0x2003);
}
static constexpr bool hkbt32Header(uint64_t pipe,uint64_t type,uint64_t req,
                                    uint64_t value,uint64_t index,uint64_t length) {
    return pipe==0 && type==0x21 && req==0 && value==0 && index==0 &&
           length>=3 && length<=258;
}
static constexpr bool hkbt32Identity(uint32_t vendor,uint32_t product,uint32_t location,
                                     uint32_t cls,uint32_t sub,uint32_t proto) {
    return vendor==0xa69c && product==0x8d81 && location==0x14a00000 &&
           cls==0xef && sub==2 && proto==1;
}
enum : uint32_t { START=1, GUARD=2, REGISTERED=4, CALLBACK=8, INDEX=16,
                   SOLVED=32, PREFIX=64, ROUTE_OK=128, ROUTE_FAIL=256, REWRITE=512, TASK_SOLVED=1024, TASK_PREFIX=2048 };
// Native-only, bounded metadata telemetry. No transfer payload is read or changed.
static uint32_t rxRoutes=0, irqSubmit=0, irqSubmitOK=0, irqSubmitFail=0, irqOther=0,
                bulkSubmit=0, bulkSubmitOK=0, bulkSubmitFail=0, irqComplete=0,
                irqCompleteOK=0, irqCompleteError=0, irqCompleteZero=0, irqLastBytes=0,
                irqLastStatus=0, bulkComplete=0, bulkCompleteOK=0, bulkCompleteError=0,
                bulkLastBytes=0, bulkLastStatus=0, devComplete=0, devCompleteOK=0,
                devCompleteError=0, devLastBytes=0, devLastStatus=0,
                irqLastPipe=0, bulkLastPipe=0, irqLastDirection=0, bulkLastDirection=0,
                irqSubmitStatus=0, bulkSubmitStatus=0;
static uint32_t nativeOpenCalls=0, nativeOpenConverted=0, nativeOpenOK=0, nativeConfigCalls=0, nativeConfigAlready=0, nativeConfigDenied=0, configMatchingTrue=0, configMatchingFalse=0, configRejectValue=0, configRejectOpen=0, configRejectRegistry=0, configRejectQuery=0, configRejectChildren=0, nativeControlReturnOK=0, nativeControlReturnFail=0, lifecycleRoutes=0;
static uint32_t flags=0, registration=0xffffffff, calls=0, headers=0, clients=0,
                targets=0, inlineInputs=0, noInline=0, denied=0, allowed=0,
                rewrites=0, resetRewrites=0, budgetDenied=0, type20=0, type21=0, typeOther=0,
                shapeOther=0, deviceTargets=0, interfaceTargets=0, selectorReject=0,
                ownerReject=0, copyReject=0, copied=0, snapshotReject=0, descriptorShape=0;
static inline void mark(uint32_t x) { __atomic_fetch_or(&flags,x,__ATOMIC_RELAXED); }
static inline void inc(uint32_t &x) { __atomic_fetch_add(&x,1,__ATOMIC_RELAXED); }
static inline uint32_t readCounter(uint32_t &x) { return __atomic_load_n(&x,__ATOMIC_RELAXED); }
static bool take(uint32_t &x, uint32_t limit) {
    uint32_t old=readCounter(x);
    while (old<limit) if (__atomic_compare_exchange_n(&x,&old,old+1,false,__ATOMIC_RELAXED,__ATOMIC_RELAXED)) return true;
    return false;
}
static thread_call_t timer=nullptr;
static IOService *telemetryService=nullptr;
static unsigned ticks=0;
static void publish(IOService *s) {
    s->setProperty("HKBT32-Flags", readCounter(flags),32);
    s->setProperty("HKBT32-RxRoutes",readCounter(rxRoutes),32);
    s->setProperty("HKBT32-IrqSubmit",readCounter(irqSubmit),32);
    s->setProperty("HKBT32-IrqSubmitOK",readCounter(irqSubmitOK),32);
    s->setProperty("HKBT32-IrqSubmitFail",readCounter(irqSubmitFail),32);
    s->setProperty("HKBT32-IrqOther",readCounter(irqOther),32);
    s->setProperty("HKBT32-BulkSubmit",readCounter(bulkSubmit),32);
    s->setProperty("HKBT32-BulkSubmitOK",readCounter(bulkSubmitOK),32);
    s->setProperty("HKBT32-BulkSubmitFail",readCounter(bulkSubmitFail),32);
    s->setProperty("HKBT32-IrqComplete",readCounter(irqComplete),32);
    s->setProperty("HKBT32-IrqCompleteOK",readCounter(irqCompleteOK),32);
    s->setProperty("HKBT32-IrqCompleteError",readCounter(irqCompleteError),32);
    s->setProperty("HKBT32-IrqCompleteZero",readCounter(irqCompleteZero),32);
    s->setProperty("HKBT32-IrqLastBytes",readCounter(irqLastBytes),32);
    s->setProperty("HKBT32-IrqLastStatus",readCounter(irqLastStatus),32);
    s->setProperty("HKBT32-BulkComplete",readCounter(bulkComplete),32);
    s->setProperty("HKBT32-BulkCompleteOK",readCounter(bulkCompleteOK),32);
    s->setProperty("HKBT32-BulkCompleteError",readCounter(bulkCompleteError),32);
    s->setProperty("HKBT32-BulkLastBytes",readCounter(bulkLastBytes),32);
    s->setProperty("HKBT32-BulkLastStatus",readCounter(bulkLastStatus),32);
    s->setProperty("HKBT32-DevComplete",readCounter(devComplete),32);
    s->setProperty("HKBT32-DevCompleteOK",readCounter(devCompleteOK),32);
    s->setProperty("HKBT32-DevCompleteError",readCounter(devCompleteError),32);
    s->setProperty("HKBT32-DevLastBytes",readCounter(devLastBytes),32);
    s->setProperty("HKBT32-DevLastStatus",readCounter(devLastStatus),32);
    s->setProperty("HKBT32-IrqLastPipe",readCounter(irqLastPipe),32);
    s->setProperty("HKBT32-BulkLastPipe",readCounter(bulkLastPipe),32);
    s->setProperty("HKBT32-IrqLastDirection",readCounter(irqLastDirection),32);
    s->setProperty("HKBT32-BulkLastDirection",readCounter(bulkLastDirection),32);
    s->setProperty("HKBT32-IrqSubmitStatus",readCounter(irqSubmitStatus),32);
    s->setProperty("HKBT32-BulkSubmitStatus",readCounter(bulkSubmitStatus),32);

    s->setProperty("HKBT32-NativeOpenCalls",readCounter(nativeOpenCalls),32);
    s->setProperty("HKBT32-NativeOpenConverted",readCounter(nativeOpenConverted),32);
    s->setProperty("HKBT32-NativeOpenOK",readCounter(nativeOpenOK),32);
    s->setProperty("HKBT32-NativeConfigCalls",readCounter(nativeConfigCalls),32);
    s->setProperty("HKBT32-NativeConfigAlready",readCounter(nativeConfigAlready),32);
    s->setProperty("HKBT32-NativeConfigDenied",readCounter(nativeConfigDenied),32);
    s->setProperty("HKBT32-MatchingTrue",readCounter(configMatchingTrue),32);
    s->setProperty("HKBT32-MatchingFalse",readCounter(configMatchingFalse),32);
    s->setProperty("HKBT32-ConfigRejectValue",readCounter(configRejectValue),32);
    s->setProperty("HKBT32-ConfigRejectOpen",readCounter(configRejectOpen),32);
    s->setProperty("HKBT32-ConfigRejectRegistry",readCounter(configRejectRegistry),32);
    s->setProperty("HKBT32-ConfigRejectQuery",readCounter(configRejectQuery),32);
    s->setProperty("HKBT32-ConfigRejectChildren",readCounter(configRejectChildren),32);

    s->setProperty("HKBT32-NativeControlReturnOK",readCounter(nativeControlReturnOK),32);
    s->setProperty("HKBT32-NativeControlReturnFail",readCounter(nativeControlReturnFail),32);
    s->setProperty("HKBT32-LifecycleRoutes",readCounter(lifecycleRoutes),32);
    s->setProperty("HKBT32-Registration",readCounter(registration),32);
    s->setProperty("HKBT32-Calls",readCounter(calls),32);
    s->setProperty("HKBT32-Headers",readCounter(headers),32);
    s->setProperty("HKBT32-Clients",readCounter(clients),32);
    s->setProperty("HKBT32-Targets",readCounter(targets),32);
    s->setProperty("HKBT32-Inline",readCounter(inlineInputs),32);
    s->setProperty("HKBT32-NoInline",readCounter(noInline),32);
    s->setProperty("HKBT32-Denied",readCounter(denied),32);
    s->setProperty("HKBT32-Allowed",readCounter(allowed),32);
    s->setProperty("HKBT32-Rewrites",readCounter(rewrites),32);
    s->setProperty("HKBT32-ResetRewrites",readCounter(resetRewrites),32);
    s->setProperty("HKBT32-BudgetDenied",readCounter(budgetDenied),32);
    s->setProperty("HKBT32-Type20",readCounter(type20),32);
    s->setProperty("HKBT32-Type21",readCounter(type21),32);
    s->setProperty("HKBT32-TypeOther",readCounter(typeOther),32);
    s->setProperty("HKBT32-ShapeOther",readCounter(shapeOther),32);
    s->setProperty("HKBT32-DeviceTargets",readCounter(deviceTargets),32);
    s->setProperty("HKBT32-InterfaceTargets",readCounter(interfaceTargets),32);
    s->setProperty("HKBT32-SelectorReject",readCounter(selectorReject),32);
    s->setProperty("HKBT32-OwnerReject",readCounter(ownerReject),32);
    s->setProperty("HKBT32-CopyReject",readCounter(copyReject),32);
    s->setProperty("HKBT32-Copied",readCounter(copied),32);
    s->setProperty("HKBT32-SnapshotReject",readCounter(snapshotReject),32);
    s->setProperty("HKBT32-DescriptorShape",readCounter(descriptorShape),32);
    s->setProperty("HKBT32-Ticks",ticks,32);
}
static void schedule() {
    uint64_t deadline=0;
    clock_interval_to_deadline(5,1000000000U,&deadline);
    thread_call_enter_delayed(timer,deadline);
}
static void tick(thread_call_param_t,thread_call_param_t) {
    if (!telemetryService) return;
    ++ticks; publish(telemetryService);
    if (ticks<240) schedule();
    else { telemetryService->release(); telemetryService=nullptr; }
}
static void startTelemetry(IOService *s) {
    if (timer) return;
    publish(s);
    timer=thread_call_allocate(tick,nullptr);
    s->setProperty("HKBT32-Timer",timer!=nullptr);
    if (timer) { s->retain(); telemetryService=s; schedule(); }
}
static uint32_t number(IOService *s,const char *key) {
    OSObject *v=s->copyProperty(key);
    auto n=OSDynamicCast(OSNumber,v);
    uint32_t result=n?n->unsigned32BitValue():UINT32_MAX;
    if(v) v->release();
    return result;
}
static unsigned targetController(IOService *client,bool countClient=true) {
    if (!client) return false;
    bool deviceClient=client->metaCast("AppleUSBHostDeviceUserClient")!=nullptr;
    bool interfaceClient=client->metaCast("AppleUSBHostInterfaceUserClient")!=nullptr;
    if (deviceClient==interfaceClient) return false;
    if(countClient) inc(clients);
    auto p=client->getProvider();
    if (!p) return false;
    if (interfaceClient) {
        if (!p->metaCast("IOUSBHostInterface") || number(p,"bInterfaceNumber")!=0 ||
            number(p,"bAlternateSetting")!=0 || number(p,"bInterfaceClass")!=0xe0 ||
            number(p,"bInterfaceSubClass")!=1 || number(p,"bInterfaceProtocol")!=1) return false;
        p=p->getProvider();
    }
    if (!p || !p->metaCast("IOUSBHostDevice") ||
        !hkbt32Identity(number(p,"idVendor"),number(p,"idProduct"),number(p,"locationID"),
        number(p,"bDeviceClass"),number(p,"bDeviceSubClass"),number(p,"bDeviceProtocol"))) return 0;
    return deviceClient?1:2;
}
using Original=IOReturn (*)(IOService *,void *,IOExternalMethodArguments *);
static Original original=nullptr;
// Getter is resolved only from the exact IOUSBHostFamily symbol and 13-byte body.
using GetTask=task_t (*)(IOService *);
static GetTask getOwner=nullptr;
static const char taskSymbol[]="__ZN22AppleUSBHostUserClient7getTaskEv";
static const uint8_t taskPrefix[]={0x55,0x48,0x89,0xe5,0x48,0x8b,0x87,0xe0,0x00,0x00,0x00,0x5d,0xc3};
static bool enabled=false;
static bool lifecycleEnabled=false;
static bool traceEnabled=false;
static Original originalPipe=nullptr;
using Completion=void (*)(IOService *,void *,IOReturn,uint32_t);
static Completion originalCompletion=nullptr;
static const char pipeSymbol[]="__ZN31AppleUSBHostInterfaceUserClient7_PipeIOEPS_PvP25IOExternalMethodArguments";
static const char completionSymbol[]="__ZN22AppleUSBHostUserClient17requestCompletionEP37AppleUSBHostUserClientAsyncParamBlockij";
// Full instructions, no relative instructions in either routed prefix.
static const uint8_t pipePrefix[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec,0x38};
static const uint8_t completionPrefix[]={0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x48,0x83,0xec,0x10,0x41,0x89,0xd6,0x48,0x89,0xf3};
static_assert(offsetof(IOExternalMethodArguments,asyncWakePort)==8,"async ABI");
struct NativeKey { uintptr_t client; uintptr_t task; uint32_t pipe; };
static NativeKey irqKey={},bulkKey={},deviceKey={};
static void put(uint32_t &x,uint32_t y) { __atomic_store_n(&x,y,__ATOMIC_RELAXED); }
static void remember(NativeKey &key,IOService *c,task_t t,uint32_t pipe) {
    // Never retain or dereference the saved pointers. Completion receives a live
    // client, whose owner must match this submission. Keys are observational.
    __atomic_store_n(&key.pipe,pipe,__ATOMIC_RELAXED);
    __atomic_store_n(&key.task,reinterpret_cast<uintptr_t>(t),__ATOMIC_RELAXED);
    __atomic_store_n(&key.client,reinterpret_cast<uintptr_t>(c),__ATOMIC_RELEASE);
}
static bool keyed(NativeKey &key,IOService *c) {
    return c && getOwner && __atomic_load_n(&key.client,__ATOMIC_ACQUIRE)==reinterpret_cast<uintptr_t>(c) &&
        __atomic_load_n(&key.task,__ATOMIC_RELAXED)==reinterpret_cast<uintptr_t>(getOwner(c));
}
static bool nativeOwner(IOService *c,unsigned target) {
    if(!__atomic_load_n(&traceEnabled,__ATOMIC_ACQUIRE)||!c||!getOwner||!current_task()) return false;
    char name[64]={};proc_selfname(name,sizeof(name));
    return !strcmp(name,"bluetoothd") && targetController(c,false)==target && getOwner(c)==current_task();
}
static IOReturn observePipe(IOService *c,void *ref,IOExternalMethodArguments *a) {
    if(!originalPipe) return kIOReturnNotReady;
    if(!nativeOwner(c,2)||!a||a->version!=kIOExternalMethodArgumentsCurrentVersion||
       a->scalarInputCount!=7||!a->scalarInput||!a->asyncWakePort)
        return originalPipe(c,ref,a);
    const auto v=a->scalarInput;
    if(v[0]>255 || (v[5]!=320 && v[5]!=2048)) {
        inc(irqOther);return originalPipe(c,ref,a);
    }
    bool irq=v[5]==320;
    auto &key=irq?irqKey:bulkKey;
    remember(key,c,current_task(),static_cast<uint32_t>(v[0]));
    put(irq?irqLastPipe:bulkLastPipe,static_cast<uint32_t>(v[0]));
    put(irq?irqLastDirection:bulkLastDirection,static_cast<uint32_t>(v[6]));
    inc(irq?irqSubmit:bulkSubmit);
    auto result=originalPipe(c,ref,a);
    put(irq?irqSubmitStatus:bulkSubmitStatus,static_cast<uint32_t>(result));
    if(result==kIOReturnSuccess) inc(irq?irqSubmitOK:bulkSubmitOK);
    else inc(irq?irqSubmitFail:bulkSubmitFail);
    return result;
}
static void observeCompletion(IOService *c,void *param,IOReturn status,uint32_t bytes) {
    if(!originalCompletion) return;
    // No IOKit calls that acquire gates, no memory descriptor reads, allocation,
    // user-memory access or logging in the completion path. Only exact per-client
    // metadata and the verified 0x48 byte of the interface AsyncParamBlock.
    if(__atomic_load_n(&traceEnabled,__ATOMIC_ACQUIRE)&&param) {
        if(keyed(deviceKey,c)) {
            inc(devComplete);put(devLastBytes,bytes);put(devLastStatus,static_cast<uint32_t>(status));
            inc(status==kIOReturnSuccess?devCompleteOK:devCompleteError);
        } else if(keyed(irqKey,c)||keyed(bulkKey,c)) {
            auto pipe=static_cast<const uint8_t *>(param)[0x48];
            auto irq=keyed(irqKey,c)&&pipe==__atomic_load_n(&irqKey.pipe,__ATOMIC_RELAXED);
            auto bulk=keyed(bulkKey,c)&&pipe==__atomic_load_n(&bulkKey.pipe,__ATOMIC_RELAXED);
            if(irq&&!bulk) {
                inc(irqComplete);put(irqLastBytes,bytes);put(irqLastStatus,static_cast<uint32_t>(status));
                inc(status==kIOReturnSuccess?irqCompleteOK:irqCompleteError);
                if(!bytes) inc(irqCompleteZero);
            } else if(bulk&&!irq) {
                inc(bulkComplete);put(bulkLastBytes,bytes);put(bulkLastStatus,static_cast<uint32_t>(status));
                inc(status==kIOReturnSuccess?bulkCompleteOK:bulkCompleteError);
            }
        }
    }
    originalCompletion(c,param,status,bytes);
}
using SetConfig=IOReturn (*)(IOService *,uint8_t,bool);
using GetConfig=IOReturn (*)(IOService *,uint64_t *);
static Original originalOpen=nullptr;
static SetConfig originalSet=nullptr;
static GetConfig getConfig=nullptr;
static const char openSymbol[]="__ZN22AppleUSBHostUserClient5_openEPS_PvP25IOExternalMethodArguments";
static const char setSymbol[]="__ZN28AppleUSBHostDeviceUserClient16SetConfigurationEhb";
static const char getSymbol[]="__ZN28AppleUSBHostDeviceUserClient16GetConfigurationEPy";
// Complete instruction prefixes, verified against current IOUSBHostFamily.
// _open prefix ends before the conditional branch; SetConfiguration before its call.
static const uint8_t openPrefix[]={0x48,0x8b,0x42,0x20,0x48,0x8b,0x10,0xb8,0xc2,0x02,0x00,0xe0,0x48,0x83,0xfa,0x01};
static const uint8_t setPrefix[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x54,0x53,0x41,0x89,0xd7,0x41,0x89,0xf4};
static const uint8_t getPrefix[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x54,0x53,0x48,0x83,0xec,0x10};
// Exact device parent and owning task, not any interface or other USB client.
// Only reduce the destructive behavior of bluetoothd on this controller.
static bool nativeParent(IOService *client) {
    if(!__atomic_load_n(&lifecycleEnabled,__ATOMIC_ACQUIRE) || targetController(client,false)!=1 || !getOwner ||
       !current_task() || getOwner(client)!=current_task()) return false;
    char name[64]={};
    proc_selfname(name,sizeof(name));
    return !strcmp(name,"bluetoothd");
}
static IOReturn openNormal(IOService *client,void *ref,IOExternalMethodArguments *a) {
    if(!originalOpen) return kIOReturnNotReady;
    if(!nativeParent(client) || !a || a->version!=kIOExternalMethodArgumentsCurrentVersion ||
       a->selector!=0 || a->scalarInputCount!=1 || !a->scalarInput ||
       a->structureInputSize || a->structureInputDescriptor || a->structureOutputDescriptor)
        return originalOpen(client,ref,a);
    inc(nativeOpenCalls);
    auto v=a->scalarInput;
    if(v[0]!=1) return originalOpen(client,ref,a);
    // Use the exact original synchronous open with options=0.
    // Never claim success if the normal open is refused.
    const uint64_t normal=0;
    a->scalarInput=&normal;
    IOReturn result=originalOpen(client,ref,a);
    a->scalarInput=v;
    inc(nativeOpenConverted);
    if(result==kIOReturnSuccess) inc(nativeOpenOK);
    return result;
}
// Verify already-published active nubs, including the Wi-Fi interface.
// The default IOUSBLib SetConfiguration call passes startInterfaceMatching=true.
// No new configuration, USB reset, or interface match is performed here.
static bool activeInterfaces(IOService *p) {
    if(!p || p->isInactive()) return false;
    auto it=p->getChildIterator(gIOServicePlane);
    if(!it) return false;
    unsigned mask=0;
    bool ok=true;
    while(auto o=it->getNextObject()) {
        auto n=OSDynamicCast(IOService,o);
        if(!n || !n->metaCast("IOUSBHostInterface")) continue;
        auto index=number(n,"bInterfaceNumber");
        if(index>2 || (mask&(1U<<index)) || n->isInactive() ||
           (n->getState()&(kIOServiceRegisteredState|kIOServiceMatchedState))!=(kIOServiceRegisteredState|kIOServiceMatchedState) || n->getProvider()!=p ||
           number(n,"idVendor")!=0xa69c || number(n,"idProduct")!=0x8d81 ||
           number(n,"bAlternateSetting")!=0) {ok=false;break;}
        auto cls=number(n,"bInterfaceClass"),sub=number(n,"bInterfaceSubClass"),proto=number(n,"bInterfaceProtocol");
        if(index<2 ? (cls!=0xe0 || sub!=1 || proto!=1) : (cls!=0xff || sub!=0xff || proto!=0xff)) {
            ok=false;break;
        }
        mask|=1U<<index;
    }
    it->release();
    return ok && mask==7;
}
static IOReturn setConfigSafe(IOService *client,uint8_t cfg,bool startInterfaceMatching) {
    if(!originalSet) return kIOReturnNotReady;
    if(!nativeParent(client)) return originalSet(client,cfg,startInterfaceMatching);
    inc(nativeConfigCalls);
    if(startInterfaceMatching) inc(configMatchingTrue); else inc(configMatchingFalse);
    // The legacy IOUSBLib request supplies 1 for startInterfaceMatching.
    // Never accept false (a different authorization path) or another config.
    if(!startInterfaceMatching || cfg!=1) {
        inc(configRejectValue);inc(nativeConfigDenied);return kIOReturnNotPermitted;
    }
    if(!client->isOpen()) {
        inc(configRejectOpen);inc(nativeConfigDenied);return kIOReturnNotOpen;
    }
    auto p=client->getProvider();
    if(!p || number(p,"kUSBCurrentConfiguration")!=1 || !getConfig) {
        inc(configRejectRegistry);inc(nativeConfigDenied);return kIOReturnNotReady;
    }
    if(!activeInterfaces(p)) {
        inc(configRejectChildren);inc(nativeConfigDenied);return kIOReturnNotReady;
    }
    uint64_t active=UINT64_MAX;
    IOReturn status=getConfig(client,&active);
    if(status!=kIOReturnSuccess || active!=1) {
        inc(configRejectQuery);inc(nativeConfigDenied);return status==kIOReturnSuccess?kIOReturnNotReady:status;
    }
    if(!client->isOpen() || client->getProvider()!=p ||
       number(p,"kUSBCurrentConfiguration")!=1 || !activeInterfaces(p)) {
        inc(configRejectChildren);inc(nativeConfigDenied);return kIOReturnNotReady;
    }
    // The requested device configuration and interface matching already exist.
    // Do not disturb the WLAN interface by reapplying the same configuration.
    inc(nativeConfigAlready);
    return kIOReturnSuccess;
}
static const char *paths[]={"/System/Library/Extensions/IOUSBHostFamily.kext/Contents/MacOS/IOUSBHostFamily"};
static KernelPatcher::KextInfo usb {"com.apple.iokit.IOUSBHostFamily",paths,arrsize(paths),{true},{}};
static const char symbol[]="__ZN22AppleUSBHostUserClient15_ControlRequestEPS_PvP25IOExternalMethodArguments";
// 17 complete bytes, no relative instructions.
static const uint8_t prologue[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec,0x48};
static IOReturn control(IOService *client,void *ref,IOExternalMethodArguments *a) {
    if (!original) return kIOReturnNotReady;
    inc(calls);
    if (!a || a->version!=kIOExternalMethodArgumentsCurrentVersion ||
        a->scalarInputCount!=8 || !a->scalarInput)
        return original(client,ref,a);
    const uint64_t *v=a->scalarInput;
    // Count the exact adapter's requests even when their headers differ.
    unsigned target=targetController(client);
    if (!target) return original(client,ref,a);
    inc(targets);
    if(target==1) inc(deviceTargets); else inc(interfaceTargets);
    if(v[1]==0x20) inc(type20); else if(v[1]==0x21) inc(type21); else inc(typeOther);
    if (!hkbt32Header(v[0],v[1],v[2],v[3],v[4],v[5])) { inc(shapeOther); return original(client,ref,a); }
    inc(headers);
    // Exact dispatch-table selectors; both have eight scalars and no structured input.
    if ((target==1 && a->selector!=6 && a->selector!=7) ||
        (target==2 && a->selector!=11 && a->selector!=12)) {
        inc(selectorReject); return original(client,ref,a);
    }
    if(a->structureInputSize || a->structureInputDescriptor || a->structureOutputDescriptor) {
        inc(descriptorShape); return original(client,ref,a);
    }
    inc(noInline);
    // Never dereference the user's scalar address. Snapshot exactly 3 bytes
    // from the owning task via copyin, only when the current task matches.
    if (v[5]!=3 || !v[6] || v[6]>0x00007ffffffffffdULL) {
        inc(denied); return original(client,ref,a);
    }
    if(!getOwner || !current_task() || getOwner(client)!=current_task()) {
        inc(ownerReject); return original(client,ref,a);
    }
    uint8_t data[3]={};
    if(copyin(static_cast<user_addr_t>(v[6]),data,sizeof(data))) {
        inc(copyReject); return original(client,ref,a);
    }
    inc(copied);
    uint16_t op=uint16_t(data[0])|(uint16_t(data[1])<<8);
    if (!hkbt32Allowed(op,data[2])) { inc(denied); return original(client,ref,a); }
    inc(allowed);
    if (!enabled || !__atomic_load_n(&lifecycleEnabled,__ATOMIC_ACQUIRE)) return original(client,ref,a);
    // Allocate an independent kernel-owned buffer. The originally validated
    // payload remains exactly the payload transmitted; no user-memory TOCTOU.
    auto snapshot=IOBufferMemoryDescriptor::withBytes(data,sizeof(data),kIODirectionOut,false);
    if(!snapshot) { inc(snapshotReject); return original(client,ref,a); }
    if(snapshot->getLength()!=sizeof(data)) { snapshot->release(); inc(snapshotReject); return original(client,ref,a); }
    if (op==0x0c03 && !take(resetRewrites,1)) {
        snapshot->release(); inc(budgetDenied); return original(client,ref,a);
    }
    if (!take(rewrites,64)) {
        snapshot->release(); inc(budgetDenied); return original(client,ref,a);
    }
    uint64_t local[8]; memcpy(local,v,sizeof(local));
    local[1]=0x20;
    local[6]=0; // interface override falls back to the base descriptor path
    // Base copyMemoryDescriptorFromArguments retains this input descriptor.
    // _ControlRequest transfers that retained reference into its async context
    // or releases it on synchronous completion/error. Our own reference is
    // released after the unchanged original returns. No stack payload lifetime.
    a->scalarInput=local;
    a->structureInputDescriptor=snapshot;
    if(target==1 && a->asyncWakePort && nativeOwner(client,1))
        remember(deviceKey,client,current_task(),0);
    IOReturn result=original(client,ref,a);
    if(result==kIOReturnSuccess) inc(nativeControlReturnOK);
    else inc(nativeControlReturnFail);
    a->structureInputDescriptor=nullptr;
    a->scalarInput=v;
    snapshot->release();
    return result;
}
static void loaded(void *,KernelPatcher &p,size_t id,mach_vm_address_t slide,size_t size) {
    mark(CALLBACK);
    if (id!=usb.loadIndex || original) return;
    mark(INDEX);
    auto addr=p.solveSymbol(id,symbol,slide,size);
    if (!addr) { p.clearError(); mark(ROUTE_FAIL); return; }
    mark(SOLVED);
    if (size<sizeof(prologue) || addr<slide || addr-slide>size-sizeof(prologue) ||
        memcmp(reinterpret_cast<const void *>(addr),prologue,sizeof(prologue))) {
        p.clearError(); mark(ROUTE_FAIL); return;
    }
    mark(PREFIX);
    auto owner=p.solveSymbol(id,taskSymbol,slide,size);
    if(!owner) { p.clearError(); mark(ROUTE_FAIL); return; }
    mark(TASK_SOLVED);
    if(size<sizeof(taskPrefix) || owner<slide || owner-slide>size-sizeof(taskPrefix) ||
       memcmp(reinterpret_cast<const void *>(owner),taskPrefix,sizeof(taskPrefix))) {
        p.clearError(); mark(ROUTE_FAIL); return;
    }
    mark(TASK_PREFIX);
    getOwner=reinterpret_cast<GetTask>(owner);
    KernelPatcher::RouteRequest route(symbol,control,original);
    if (!p.routeMultipleLong(id,&route,1,slide,size)) { p.clearError(); mark(ROUTE_FAIL); return; }
    mark(ROUTE_OK);
    // Verify all three additional symbol bodies before routing. The HCI
    // correction remains off if either lifecycle hook cannot be installed.
    auto oa=p.solveSymbol(id,openSymbol,slide,size);
    auto sa=p.solveSymbol(id,setSymbol,slide,size);
    auto ga=p.solveSymbol(id,getSymbol,slide,size);
    auto exact=[slide,size](mach_vm_address_t a,const uint8_t *bytes,size_t n) {
        return a && size>=n && a>=slide && a-slide<=size-n &&
            !memcmp(reinterpret_cast<const void *>(a),bytes,n);
    };
    if(!exact(oa,openPrefix,sizeof(openPrefix)) ||
       !exact(sa,setPrefix,sizeof(setPrefix)) ||
       !exact(ga,getPrefix,sizeof(getPrefix))) {p.clearError();return;}
    getConfig=reinterpret_cast<GetConfig>(ga);
    KernelPatcher::RouteRequest life[]={{openSymbol,openNormal,originalOpen},
                                      {setSymbol,setConfigSafe,originalSet}};
    if(!p.routeMultipleLong(id,life,arrsize(life),slide,size)) {p.clearError();return;}
    if(!originalOpen || !originalSet) return;
    __atomic_store_n(&lifecycleRoutes,2,__ATOMIC_RELAXED);
    auto pa=p.solveSymbol(id,pipeSymbol,slide,size);
    auto ca=p.solveSymbol(id,completionSymbol,slide,size);
    if(!exact(pa,pipePrefix,sizeof(pipePrefix)) ||
       !exact(ca,completionPrefix,sizeof(completionPrefix))) {p.clearError();return;}
    KernelPatcher::RouteRequest rx[]={{pipeSymbol,observePipe,originalPipe},
                                      {completionSymbol,observeCompletion,originalCompletion}};
    if(!p.routeMultipleLong(id,rx,arrsize(rx),slide,size)) {p.clearError();return;}
    if(!originalPipe || !originalCompletion) return;
    put(rxRoutes,2);
    __atomic_store_n(&traceEnabled,true,__ATOMIC_RELEASE);
    __atomic_store_n(&lifecycleEnabled,enabled,__ATOMIC_RELEASE);
}
#endif

IOService *BlueToolFixup::probe(IOService *p,SInt32 *score) {
    return ADDPR(startSuccess)?IOService::probe(p,score):nullptr;
}
bool BlueToolFixup::start(IOService *p) {
    if (!IOService::start(p)) return false;
    setProperty("VersionInfo",kextVersion);
    setProperty("HKBT32-Build","native-rx-completion-observe");
#if defined(__x86_64__)
    startTelemetry(this);
#endif
    registerService();
    return true;
}
static void pluginStart() {
#if defined(__x86_64__)
    mark(START);
    if (!checkKernelArgument("-btlfxhkbt32") ||
        getKernelVersion()!=static_cast<KernelVersion>(27) ||
        static_cast<int>(getKernelMinorVersion())!=2) return;
    mark(GUARD);
    enabled=checkKernelArgument("-btlfxhkbt32write");
    if (enabled) mark(REWRITE);
    auto e=lilu.onKextLoad(&usb,1,loaded);
    __atomic_store_n(&registration,static_cast<uint32_t>(e),__ATOMIC_RELAXED);
    if(e==LiluAPI::Error::NoError) mark(REGISTERED);
#endif
}
static const char *off[]={"-btlfxoff"};
static const char *debug[]={"-btlfxdbg"};
static const char *beta[]={"-btlfxbeta"};
PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME),parseModuleVersion(xStringify(MODULE_VERSION)),LiluAPI::AllowNormal,
    off,arrsize(off),debug,arrsize(debug),beta,arrsize(beta),
    KernelVersion::Monterey,static_cast<KernelVersion>(27),pluginStart
};
