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
extern "C" int copyin(user_addr_t, void *, vm_size_t);
#include <libkern/c++/OSNumber.h>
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
static constexpr bool hkbt23Allowed(uint16_t op, uint8_t len) {
    // Only zero-parameter opcodes already tested on this exact controller.
    return len==0 && (op==0x0c03 || op==0x1001 || op==0x1002 ||
          op==0x1003 || op==0x1009 || op==0x2002 || op==0x2003);
}
static constexpr bool hkbt23Header(uint64_t pipe,uint64_t type,uint64_t req,
                                    uint64_t value,uint64_t index,uint64_t length) {
    return pipe==0 && type==0x21 && req==0 && value==0 && index==0 &&
           length>=3 && length<=258;
}
static constexpr bool hkbt23Identity(uint32_t vendor,uint32_t product,uint32_t location,
                                     uint32_t cls,uint32_t sub,uint32_t proto) {
    return vendor==0xa69c && product==0x8d81 && location==0x14a00000 &&
           cls==0xef && sub==2 && proto==1;
}
enum : uint32_t { START=1, GUARD=2, REGISTERED=4, CALLBACK=8, INDEX=16,
                   SOLVED=32, PREFIX=64, ROUTE_OK=128, ROUTE_FAIL=256, REWRITE=512, TASK_SOLVED=1024, TASK_PREFIX=2048 };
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
    s->setProperty("HKBT23-Flags", readCounter(flags),32);
    s->setProperty("HKBT23-Registration",readCounter(registration),32);
    s->setProperty("HKBT23-Calls",readCounter(calls),32);
    s->setProperty("HKBT23-Headers",readCounter(headers),32);
    s->setProperty("HKBT23-Clients",readCounter(clients),32);
    s->setProperty("HKBT23-Targets",readCounter(targets),32);
    s->setProperty("HKBT23-Inline",readCounter(inlineInputs),32);
    s->setProperty("HKBT23-NoInline",readCounter(noInline),32);
    s->setProperty("HKBT23-Denied",readCounter(denied),32);
    s->setProperty("HKBT23-Allowed",readCounter(allowed),32);
    s->setProperty("HKBT23-Rewrites",readCounter(rewrites),32);
    s->setProperty("HKBT23-ResetRewrites",readCounter(resetRewrites),32);
    s->setProperty("HKBT23-BudgetDenied",readCounter(budgetDenied),32);
    s->setProperty("HKBT23-Type20",readCounter(type20),32);
    s->setProperty("HKBT23-Type21",readCounter(type21),32);
    s->setProperty("HKBT23-TypeOther",readCounter(typeOther),32);
    s->setProperty("HKBT23-ShapeOther",readCounter(shapeOther),32);
    s->setProperty("HKBT23-DeviceTargets",readCounter(deviceTargets),32);
    s->setProperty("HKBT23-InterfaceTargets",readCounter(interfaceTargets),32);
    s->setProperty("HKBT23-SelectorReject",readCounter(selectorReject),32);
    s->setProperty("HKBT23-OwnerReject",readCounter(ownerReject),32);
    s->setProperty("HKBT23-CopyReject",readCounter(copyReject),32);
    s->setProperty("HKBT23-Copied",readCounter(copied),32);
    s->setProperty("HKBT23-SnapshotReject",readCounter(snapshotReject),32);
    s->setProperty("HKBT23-DescriptorShape",readCounter(descriptorShape),32);
    s->setProperty("HKBT23-Ticks",ticks,32);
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
    s->setProperty("HKBT23-Timer",timer!=nullptr);
    if (timer) { s->retain(); telemetryService=s; schedule(); }
}
static uint32_t number(IOService *s,const char *key) {
    OSObject *v=s->copyProperty(key);
    auto n=OSDynamicCast(OSNumber,v);
    uint32_t result=n?n->unsigned32BitValue():UINT32_MAX;
    if(v) v->release();
    return result;
}
static unsigned targetController(IOService *client) {
    if (!client) return false;
    bool deviceClient=client->metaCast("AppleUSBHostDeviceUserClient")!=nullptr;
    bool interfaceClient=client->metaCast("AppleUSBHostInterfaceUserClient")!=nullptr;
    if (deviceClient==interfaceClient) return false;
    inc(clients);
    auto p=client->getProvider();
    if (!p) return false;
    if (interfaceClient) {
        if (!p->metaCast("IOUSBHostInterface") || number(p,"bInterfaceNumber")!=0 ||
            number(p,"bAlternateSetting")!=0 || number(p,"bInterfaceClass")!=0xe0 ||
            number(p,"bInterfaceSubClass")!=1 || number(p,"bInterfaceProtocol")!=1) return false;
        p=p->getProvider();
    }
    if (!p || !p->metaCast("IOUSBHostDevice") ||
        !hkbt23Identity(number(p,"idVendor"),number(p,"idProduct"),number(p,"locationID"),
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
    if (!hkbt23Header(v[0],v[1],v[2],v[3],v[4],v[5])) { inc(shapeOther); return original(client,ref,a); }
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
    if (!hkbt23Allowed(op,data[2])) { inc(denied); return original(client,ref,a); }
    inc(allowed);
    if (!enabled) return original(client,ref,a);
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
    IOReturn result=original(client,ref,a);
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
}
#endif

IOService *BlueToolFixup::probe(IOService *p,SInt32 *score) {
    return ADDPR(startSuccess)?IOService::probe(p,score):nullptr;
}
bool BlueToolFixup::start(IOService *p) {
    if (!IOService::start(p)) return false;
    setProperty("VersionInfo",kextVersion);
    setProperty("HKBT23-Build","owned-HCI-snapshot");
#if defined(__x86_64__)
    startTelemetry(this);
#endif
    registerService();
    return true;
}
static void pluginStart() {
#if defined(__x86_64__)
    mark(START);
    if (!checkKernelArgument("-btlfxhkbt23") ||
        getKernelVersion()!=static_cast<KernelVersion>(27) ||
        static_cast<int>(getKernelMinorVersion())!=2) return;
    mark(GUARD);
    enabled=checkKernelArgument("-btlfxhkbt23write");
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
