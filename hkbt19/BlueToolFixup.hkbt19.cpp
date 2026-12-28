//
//  BlueToolFixup.cpp
//  BrcmPatchRAM
//
//  Created by Dhinak G on 6/11/21.
//


#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <IOKit/IOService.h>
#include <libkern/c++/OSNumber.h>
#include <Headers/kern_util.hpp>
#include <Headers/kern_version.hpp>



#define MODULE_SHORT "btlfx"


class EXPORT BlueToolFixup : public IOService {
    OSDeclareDefaultStructors(BlueToolFixup)
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
};

OSDefineMetaClassAndStructors(BlueToolFixup, IOService)


IOService *BlueToolFixup::probe(IOService *provider, SInt32 *score) {
    return ADDPR(startSuccess) ? IOService::probe(provider, score) : nullptr;
}

bool BlueToolFixup::start(IOService *provider) {
    if (!IOService::start(provider)) {
        SYSLOG("init", "failed to start the parent");
        return false;
    }
    setProperty("VersionInfo", kextVersion);
    setProperty("HKBT19-Build", "USB-header-experiment");
    registerService();
    
    return true;
}


// HKBT19: header policy; no firmware, pairing, device open, or daemon patch.
struct __attribute__((packed)) HKBT19Request {
    uint8_t bmRequestType, bRequest;
    uint16_t wValue, wIndex, wLength;
};
static_assert(sizeof(HKBT19Request) == 8, "USB setup ABI");

static bool hkbt19Header(const HKBT19Request &r) {
    return r.bmRequestType == 0x21 && r.bRequest == 0 &&
           r.wValue == 0 && r.wIndex == 0 && r.wLength >= 3 && r.wLength <= 258;
}
static bool hkbt19Identity(uint32_t vendor, uint32_t product, uint32_t location,
                           uint32_t cls, uint32_t sub, uint32_t proto) {
    return vendor == 0xa69c && product == 0x8d81 && location == 0x14a00000 &&
           cls == 0xef && sub == 2 && proto == 1;
}
static HKBT19Request hkbt19Normalize(const HKBT19Request &r, bool identity, bool enabled) {
    HKBT19Request out = r;
    if (identity && enabled && hkbt19Header(r))
        out.bmRequestType = 0x20;
    return out;
}

#if defined(__x86_64__)
// ABI verified against the exact 26B131 on-disk driver and SDK declaration.
// Use opaque pointers for public ABI types not needed in this wrapper.
using HKBT19Original = IOReturn (*)(IOService *, IOService *, HKBT19Request &,
                                    void *, void *, uint32_t &, void *, uint32_t);
static HKBT19Original hkbt19Original = nullptr;
static bool hkbt19Rewrite = false;
static const char *hkbt19USBPaths[] = {
    "/System/Library/Extensions/IOUSBHostFamily.kext/Contents/MacOS/IOUSBHostFamily"
};
static KernelPatcher::KextInfo hkbt19USB {
    "com.apple.iokit.IOUSBHostFamily", hkbt19USBPaths, arrsize(hkbt19USBPaths), {true}, {}
};
static const char hkbt19Symbol[] =
    "__ZN15IOUSBHostDevice21internalDeviceRequestEP9IOServiceRN11StandardUSB13DeviceRequestEPvP18IOMemoryDescriptorRjP19IOUSBHostCompletionj";
// 26B131 x86_64 driver: first 21 instruction bytes, no relative branch.
static const uint8_t hkbt19Prologue[] = {
    0x55,0x48,0x89,0xe5,0x53,0x48,0x83,0xec,0x38,
    0x44,0x8b,0x55,0x18,0x4c,0x8b,0x5d,0x10,0x48,0xbb
};
static uint32_t hkbt19Number(IOService *service, const char *key) {
    OSObject *value = service->copyProperty(key);
    OSNumber *number = OSDynamicCast(OSNumber, value);
    const uint32_t result = number ? number->unsigned32BitValue() : UINT32_MAX;
    if (value) value->release();
    return result;
}
static bool hkbt19Target(IOService *device, IOService *client) {
    if (!device || !client || !client->metaCast("AppleUSBHostDeviceUserClient"))
        return false;
    return hkbt19Identity(
        hkbt19Number(device, "idVendor"), hkbt19Number(device, "idProduct"),
        hkbt19Number(device, "locationID"), hkbt19Number(device, "bDeviceClass"),
        hkbt19Number(device, "bDeviceSubClass"), hkbt19Number(device, "bDeviceProtocol"));
}
static IOReturn hkbt19USBRequest(IOService *device, IOService *client,
                  HKBT19Request &request, void *raw, void *descriptor,
                  uint32_t &transferred, void *completion, uint32_t timeout) {
    // The original is routed only if Lilu can build its trampoline.
    if (!hkbt19Original) return kIOReturnNotReady;
    if (!hkbt19Header(request) || !hkbt19Target(device, client))
        return hkbt19Original(device, client, request, raw, descriptor, transferred, completion, timeout);

    SYSLOG(MODULE_SHORT, "[HKBT19] scoped 0x21 request length %u rewrite=%d", request.wLength, hkbt19Rewrite);
    if (!hkbt19Rewrite)
        return hkbt19Original(device, client, request, raw, descriptor, transferred, completion, timeout);

    // Experimental only; async lifetime audit is mandatory before install.
    HKBT19Request corrected = hkbt19Normalize(request, true, true);
    return hkbt19Original(device, client, corrected, raw, descriptor, transferred, completion, timeout);
}
static void hkbt19KextLoaded(void *, KernelPatcher &patcher, size_t id,
                             mach_vm_address_t slide, size_t size) {
    if (id != hkbt19USB.loadIndex || hkbt19Original) return;
    auto target = patcher.solveSymbol(id, hkbt19Symbol, slide, size);
    if (!target || size < sizeof(hkbt19Prologue) ||
        target - slide > size - sizeof(hkbt19Prologue) ||
        memcmp(reinterpret_cast<const void *>(target), hkbt19Prologue, sizeof(hkbt19Prologue))) {
        SYSLOG(MODULE_SHORT, "[HKBT19] exact USB ABI guard rejected; untouched");
        patcher.clearError();
        return;
    }
    KernelPatcher::RouteRequest route(hkbt19Symbol, hkbt19USBRequest, hkbt19Original);
    if (!patcher.routeMultipleLong(id, &route, 1, slide, size)) {
        SYSLOG(MODULE_SHORT, "[HKBT19] route rejected");
        patcher.clearError();
        return;
    }
    SYSLOG(MODULE_SHORT, "[HKBT19] USB route installed, rewrite=%d", hkbt19Rewrite);
}
#endif

static void pluginStart() {
#if defined(__x86_64__)
    if (!checkKernelArgument("-btlfxhkbt19") ||
        getKernelVersion() != static_cast<KernelVersion>(27) ||
        static_cast<int>(getKernelMinorVersion()) != 2) {
        SYSLOG(MODULE_SHORT, "[HKBT19] disabled (no routes)");
        return;
    }
    // Two explicit switches, disabled by default.
    hkbt19Rewrite = checkKernelArgument("-btlfxhkbt19write");
    auto err = lilu.onKextLoad(&hkbt19USB, 1, hkbt19KextLoaded);
    if (err != LiluAPI::Error::NoError)
        SYSLOG(MODULE_SHORT, "[HKBT19] registration failed: %d", static_cast<int>(err));
#endif
}

static const char *bootargOff[] {"-btlfxoff"};
static const char *bootargDebug[] {"-btlfxdbg"};
static const char *bootargBeta[] {"-btlfxbeta"};
PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME), parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal,
    bootargOff, arrsize(bootargOff),
    bootargDebug, arrsize(bootargDebug),
    bootargBeta, arrsize(bootargBeta),
    KernelVersion::Monterey, static_cast<KernelVersion>(27), pluginStart
};
