/*
 * AIC8800D80 cold-boot bring-up. GPL-2.0.
 *
 * The dongle enumerates in three personalities (AIC8800-macOS/docs/PROTOCOL.md):
 *   a69c:5721  fake CD-ROM (mass storage)  -> SCSI START STOP UNIT (eject) switches it to the bootloader
 *   1111:1111  "Pandora" 88M80 clone CD    -> vendor CDBs FD..F3 then FD..F2 (usb_modeswitch, shenmintao/aic8800d80)
 *   a69c:8d80  ROM bootloader              -> upload firmware (replay of Linux aic_load_fw, AICLoaderSeq.h)
 *   368b:8d81  firmware running            -> AicUSBDeviceWrapper / ItlAic take over
 * AicLoader matches the first two; each step makes the device re-enumerate, which ends this instance.
 */
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/usb/IOUSBHostInterface.h>
#include <IOKit/usb/IOUSBHostDevice.h>
#include <IOKit/usb/IOUSBHostPipe.h>
#include <kern/thread.h>
#include <libkern/OSAtomic.h>
#include "AICLoaderSeq.h"

#define LDLOG(fmt, ...) IOLog("AIC8800 loader: " fmt "\n", ##__VA_ARGS__)

class AicLoader : public IOService {
    OSDeclareDefaultStructors(AicLoader)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    bool didTerminate(IOService *provider, IOOptionBits options, bool *defer) override;

private:
    IOUSBHostInterface *fIntf = nullptr;
    IOUSBHostPipe *fOut = nullptr, *fIn = nullptr;
    IOBufferMemoryDescriptor *fTx = nullptr, *fRx = nullptr;
    bool fMassStorage = false;
    bool fPandora = false;
    volatile SInt32 fStop = 0, fRunning = 0;

    static void threadEntry(void *arg, wait_result_t);
    void eject();
    void vendorEject();
    static bool isPandoraProduct(IOUSBHostDevice *dev);
    void findBulkPipes(uint8_t &outAddr, uint8_t &inAddr);
    void upload();
    bool write(const void *data, uint32_t len);
    void releaseAll();
    void shutdown();
};

OSDefineMetaClassAndStructors(AicLoader, IOService)

static const uint32_t kBuf = 4096;

bool AicLoader::start(IOService *provider)
{
    if (!IOService::start(provider))
        return false;
    fIntf = OSDynamicCast(IOUSBHostInterface, provider);
    if (!fIntf || !fIntf->open(this)) {
        LDLOG("cannot open interface");
        fIntf = nullptr;
        return false;
    }
    fIntf->retain();
    // UGREEN uses 5724 for its driver disc (vendor Linux tools/aic.rules).
    // Treat it as storage, not as a bootloader eligible for firmware upload.
    const uint16_t vendor = fIntf->getDevice()->getDeviceDescriptor()->idVendor;
    const uint16_t product = fIntf->getDevice()->getDeviceDescriptor()->idProduct;
    if (vendor == 0x1111 && product == 0x1111) {
        // 1111:1111 is a placeholder ID that unrelated flash disks also use: only touch the AIC clone.
        if (!isPandoraProduct(fIntf->getDevice())) {
            LDLOG("1111:1111 is not an AIC 88M80 clone, leaving it alone");
            fIntf->close(this);
            OSSafeReleaseNULL(fIntf);
            return false;
        }
        fPandora = true;
        fMassStorage = true;
    } else {
        fMassStorage = product == 0x5721 || product == 0x5724;
    }
    // mass storage: bulk 0x02 OUT / 0x82 IN; bootloader: bulk 0x01 OUT / 0x82 IN.
    // The Pandora clone's endpoint numbers vary between batches: read them from the descriptors.
    uint8_t outAddr = fMassStorage ? 0x02 : 0x01, inAddr = 0x82;
    if (fPandora)
        findBulkPipes(outAddr, inAddr);
    fOut = fIntf->copyPipe(outAddr);
    fIn = fIntf->copyPipe(inAddr);
    fTx = fIntf->createIOBuffer(kIODirectionOut, kBuf);
    fRx = fIntf->createIOBuffer(kIODirectionIn, kBuf);
    thread_t th;
    OSIncrementAtomic(&fRunning);
    retain();
    if (!fOut || !fIn || !fTx || !fRx || kernel_thread_start(threadEntry, this, &th) != KERN_SUCCESS) {
        LDLOG("pipe/buffer/thread setup failed");
        OSDecrementAtomic(&fRunning);
        release();
        releaseAll();
        return false;
    }
    thread_deallocate(th);
    LDLOG("%s mode, starting (vid %04x pid %04x, ep out %02x in %02x)",
          fPandora ? "vendor mass-storage" : (fMassStorage ? "mass-storage" : "bootloader"),
          vendor, product, outAddr, inAddr);
    return true;
}

void AicLoader::shutdown()
{
    OSIncrementAtomic(&fStop);
    if (fIn)
        fIn->abort(IOUSBHostIOSource::kAbortSynchronous, kIOReturnAborted, nullptr);
    if (fOut)
        fOut->abort(IOUSBHostIOSource::kAbortSynchronous, kIOReturnAborted, nullptr);
    for (int i = 0; i < 300 && fRunning; i++)
        IOSleep(10);
    if (fRunning) {                                  // thread still inside io(): freeing its pipes would be a UAF
        LDLOG("loader thread did not exit, keeping pipes");
        return;
    }
    releaseAll();
}

// Every step of the loader ends with the device dropping off the bus. IOKit only calls stop() once all
// clients have closed the terminated provider, so closing the interface in stop() alone deadlocks: the
// loader stays "inactive, busy 1" forever, the old Aic MSC / AIC Wlan devices are never freed, and the
// registry never goes quiet ("busy timeout ... 'AicLoader'", and boot waiting on it with the dongle in).
bool AicLoader::didTerminate(IOService *provider, IOOptionBits options, bool *defer)
{
    shutdown();
    return IOService::didTerminate(provider, options, defer);
}

void AicLoader::stop(IOService *provider)
{
    shutdown();
    IOService::stop(provider);
}

void AicLoader::releaseAll()
{
    OSSafeReleaseNULL(fOut);
    OSSafeReleaseNULL(fIn);
    OSSafeReleaseNULL(fTx);
    OSSafeReleaseNULL(fRx);
    if (fIntf) {
        fIntf->close(this);
        OSSafeReleaseNULL(fIntf);
    }
}

void AicLoader::threadEntry(void *arg, wait_result_t)
{
    AicLoader *self = (AicLoader *)arg;
    if (self->fPandora)
        self->vendorEject();
    else if (self->fMassStorage)
        self->eject();
    else
        self->upload();
    OSDecrementAtomic(&self->fRunning);
    self->release();
    thread_terminate(current_thread());
}

bool AicLoader::write(const void *data, uint32_t len)
{
    if (len > kBuf)
        return false;
    memcpy(fTx->getBytesNoCopy(), data, len);
    uint32_t done = 0;
    return fOut->io(fTx, len, done, 2000) == kIOReturnSuccess && done == len;
}

// Like `eject /dev/sdX` (Linux udev rule): ALLOW MEDIUM REMOVAL, then START STOP UNIT with LoEj. Linux needed
// several rounds before the chip dropped off the bus, so repeat until the device goes away.
void AicLoader::eject()
{
    static const uint8_t cdbs[2][6] = {{0x1e, 0, 0, 0, 0, 0}, {0x1b, 0, 0, 0, 0x02, 0}};
    for (int round = 0; round < 30 && !fStop; round++) {
        for (int c = 0; c < 2 && !fStop; c++) {
            uint8_t cbw[31] = {'U', 'S', 'B', 'C'};
            cbw[4] = (uint8_t)(round * 2 + c + 1);   // tag
            cbw[14] = 6;                             // CB length; data length 0, flags 0, LUN 0
            memcpy(cbw + 15, cdbs[c], 6);
            if (!write(cbw, sizeof(cbw)))
                return;                              // gone: the chip is rebooting into its bootloader
            uint32_t got = 0;
            fIn->io(fRx, 13, got, 1000);             // CSW
        }
        if (round == 0)
            LDLOG("eject sent");
        IOSleep(200);
    }
    if (!fStop)
        LDLOG("device ignored eject");
}

static bool containsAt(const char *s, const char *k)
{
    const size_t kl = strlen(k);
    for (size_t i = 0; i < 64 && s[i]; i++)
        if (strncmp(s + i, k, kl) == 0)
            return true;
    return false;
}

// Product strings seen on AIC8800D80 clones that start as 1111:1111 (shenmintao/aic8800d80 aic.rules,
// olamellberg/AIC8800D80 README).
bool AicLoader::isPandoraProduct(IOUSBHostDevice *dev)
{
    static const char *const known[] = {"88M80", "8BM80", "AIC", "aic", "LGX WIFI6", "WIFI6", "WiFi6"};
    OSString *name = OSDynamicCast(OSString, dev->getProperty("USB Product Name"));
    if (!name) {
        LDLOG("1111:1111 without a product string");
        return false;
    }
    const char *s = name->getCStringNoCopy();
    LDLOG("1111:1111 product \"%s\"", s);
    for (const char *k : known)
        if (containsAt(s, k))
            return true;
    return false;
}

void AicLoader::findBulkPipes(uint8_t &outAddr, uint8_t &inAddr)
{
    const StandardUSB::ConfigurationDescriptor *cd = fIntf->getConfigurationDescriptor();
    const StandardUSB::InterfaceDescriptor *id = fIntf->getInterfaceDescriptor();
    if (!cd || !id)
        return;
    const StandardUSB::EndpointDescriptor *ep = nullptr;
    bool haveOut = false, haveIn = false;
    while ((ep = StandardUSB::getNextEndpointDescriptor(cd, id, ep)) != nullptr) {
        if ((ep->bmAttributes & 0x03) != 0x02)       // bulk only
            continue;
        if ((ep->bEndpointAddress & 0x80) && !haveIn) {
            inAddr = ep->bEndpointAddress;
            haveIn = true;
        } else if (!(ep->bEndpointAddress & 0x80) && !haveOut) {
            outAddr = ep->bEndpointAddress;
            haveOut = true;
        }
    }
}

// Pandora 88M80 clone: two vendor CDBs (16 bytes, FD ... F3 then FD ... F2) in 31-byte CBWs, as
// usb_modeswitch MessageContent/MessageContent2 in shenmintao/aic8800d80 usb_modeswitch/1111_1111.
// If the device is still there afterwards, fall back to the standard SCSI eject.
void AicLoader::vendorEject()
{
    LDLOG("vendor eject (F3/F2) starting");
    for (int round = 0; round < 5 && !fStop; round++) {
        for (int c = 0; c < 2 && !fStop; c++) {
            uint8_t cbw[31] = {'U', 'S', 'B', 'C', 0x87, 0x65, 0x43, 0x21};
            cbw[14] = 0x10;                          // CB length 16; data length 0, flags 0, LUN 0
            cbw[15] = 0xfd;
            cbw[30] = c == 0 ? 0xf3 : 0xf2;
            if (!write(cbw, sizeof(cbw)))
                return;                              // gone: switching to a69c:8d80
            uint32_t got = 0;
            fIn->io(fRx, 13, got, 1000);             // CSW (NeedResponse=1)
        }
        IOSleep(500);
    }
    if (!fStop) {
        LDLOG("device ignored vendor eject, trying standard eject");
        eject();
    }
}

void AicLoader::upload()
{
    for (uint32_t i = 0; i < kAICLoaderSeqCount && !fStop; i++) {
        const AICLoaderFrame &f = kAICLoaderSeq[i];
        if (!write(kAICLoaderBlob + f.off, f.len)) {
            LDLOG("frame %u (0x%04x): write failed", i, f.id);
            return;
        }
        if (f.id == 0x040d) {                        // DBG_START_APP: the chip reboots into the firmware
            LDLOG("firmware uploaded (%u frames), starting it", kAICLoaderSeqCount);
            return;
        }
        // Wait for <id>+1. Messages: u16 len, u8 type 0x11, u8, then ipc_e2a_msg {id, dest, src, param_len, u32, params}
        bool ok = false;
        for (int tries = 0; tries < 4 && !ok && !fStop; tries++) {
            uint32_t got = 0;
            if (fIn->io(fRx, kBuf, got, 2000) != kIOReturnSuccess)
                continue;
            const uint8_t *b = (const uint8_t *)fRx->getBytesNoCopy();
            // block-write CFMs are 20 bytes, read CFMs 24
            if (got < 16 || (b[2] & 0x7f) != 0x11 || (uint16_t)(b[4] | (b[5] << 8)) != f.id + 1)
                continue;
            if (f.hasExpect && (got < 24 || memcmp(b + 16, f.expect, 8) != 0)) {
                // Only the chip ID (0x40500000) identifies the chip; other reads are state, e.g. 0x40100020
                // reads 3 instead of 2 when an earlier upload attempt already wrote it.
                bool chipId = f.expect[0] == 0x00 && f.expect[1] == 0x00 && f.expect[2] == 0x50 && f.expect[3] == 0x40;
                if (chipId) {
                    // memdata of 0x40500000: chip revision in bits 16..23 (Linux aicwf_usb.c). U02 (3) and
                    // U03 (7) load the same D80 firmware (aic_compat_8800d80.c); the H variant (rev & 0xC0)
                    // needs fmacfw_8800d80_h_u02, which this replay does not carry.
                    const uint8_t rev = b[22];
                    const bool h = (rev & 0xC0) == 0xC0, ok = !h && ((rev & 0x3F) == 0x03 || (rev & 0x3F) == 0x07);
                    LDLOG("frame %u: chip id %02x%02x%02x%02x, revision %02x (%s)%s", i, b[23], b[22], b[21], b[20], rev,
                          (rev & 0x3F) == 0x03 ? "U02" : (rev & 0x3F) == 0x07 ? "U03" : "unknown",
                          ok ? ", same firmware, continuing" : h ? ", H variant, not supported, stopping" : ", not this chip, stopping");
                    if (!ok)
                        return;
                } else {
                    LDLOG("frame %u: read %02x%02x%02x%02x = %02x%02x%02x%02x, capture differs", i,
                          b[19], b[18], b[17], b[16], b[23], b[22], b[21], b[20]);
                }
            }
            ok = true;
        }
        if (!ok) {
            LDLOG("frame %u (0x%04x): no confirmation", i, f.id);
            return;
        }
    }
}
