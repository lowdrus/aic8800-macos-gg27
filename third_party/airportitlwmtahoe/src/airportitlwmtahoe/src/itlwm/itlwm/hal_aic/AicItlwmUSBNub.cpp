/*
 * USB nub for the AIC8800D80 HAL in the plain itlwm build. GPL-2.0.
 * Matches IOUSBHostInterface 368b:8d81 / a69c:8d81 / 368b:8d88 interface 2 (itlwm/Info.plist).
 */
#include "AicItlwmUSBNub.hpp"
#include "ItlAic.hpp"

OSDefineMetaClassAndStructors(AicItlwmUSBNub, IOService)

static IOPMPowerState aicNubPowerStates[2] =
{
    {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {1, kIOPMDeviceUsable, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0}
};

static const uint32_t kAicNubCancelWaitMs = 10000;

IOService *AicItlwmUSBNub::probe(IOService *provider, SInt32 *score)
{
    IOUSBHostInterface *intf = OSDynamicCast(IOUSBHostInterface, provider);
    if (!intf || IOService::probe(provider, score) != this)
        return NULL;
    if (!fHal) {
        fHal = new ItlAic;
        if (!fHal)
            return NULL;
    }
    fHal->setUSBInterface(intf);
    fHalService = fHal;
    return this;
}

bool AicItlwmUSBNub::start(IOService *provider)
{
    if (!IOService::start(provider))
        return false;
    fIntf = OSDynamicCast(IOUSBHostInterface, provider);
    fLock = IOLockAlloc();
    if (!fHal || !fLock || !fIntf || !fIntf->open(this)) {
        IOLog("AIC8800: cannot open USB interface\n");
        fIntf = NULL;
        IOService::stop(provider);
        return false;
    }
    UInt8 builtIn = 0;
    setProperty("built-in", OSData::withBytes(&builtIn, sizeof(builtIn)));
    PMinit();
    registerPowerDriver(this, aicNubPowerStates, 2);
    provider->joinPMtree(this);

    thread_t th;
    fBringUpRunning = true;
    retain();
    if (kernel_thread_start(bringUpThread, this, &th) != KERN_SUCCESS) {
        fBringUpRunning = false;
        release();
        IOLog("AIC8800: cannot start bring-up thread\n");
        PMstop();
        fIntf->close(this);
        fIntf = NULL;
        IOService::stop(provider);
        return false;
    }
    thread_deallocate(th);
    IOLog("AIC8800: USB interface 2 open, bringing up firmware (itlwm mode)\n");
    return true;
}

void AicItlwmUSBNub::bringUpThread(void *arg, wait_result_t)
{
    AicItlwmUSBNub *self = static_cast<AicItlwmUSBNub *>(arg);
    self->bringUp();
    self->release();
    thread_terminate(current_thread());
}

void AicItlwmUSBNub::bringUp()
{
    bool ok = fHal->bringUp();
    IOLockLock(fLock);
    ok = ok && !fTerminating;
    fBringUpRunning = false;
    IOLockWakeup(fLock, &fBringUpRunning, false);
    IOLockUnlock(fLock);

    if (ok) {
        IOLog("AIC8800: firmware up, registering for itlwm\n");
        registerService();                  // itlwm matches and starts from here
    } else {
        IOLog("AIC8800: bring-up %s\n", fTerminating ? "cancelled, device going away" : "failed");
        fHal->shutdownTransport();
    }
}

void AicItlwmUSBNub::cancelBringUp()
{
    if (!fLock)
        return;
    IOLockLock(fLock);
    fTerminating = true;
    IOLockUnlock(fLock);
    if (fHal)
        fHal->abortTransport();
    uint64_t deadline;
    clock_interval_to_deadline(kAicNubCancelWaitMs, kMillisecondScale, &deadline);
    IOLockLock(fLock);
    while (fBringUpRunning) {
        if (IOLockSleepDeadline(fLock, &fBringUpRunning, deadline, THREAD_UNINT) == THREAD_TIMED_OUT)
            break;
    }
    if (fBringUpRunning)
        IOLog("AIC8800: bring-up thread did not stop in time\n");
    IOLockUnlock(fLock);
}

void AicItlwmUSBNub::stop(IOService *provider)
{
    cancelBringUp();
    if (fHal)
        fHal->shutdownTransport();          // no-op when itlwm::stop() already detached the HAL
    PMstop();
    if (fIntf) {
        fIntf->close(this);
        fIntf = NULL;
    }
    IOService::stop(provider);
}

bool AicItlwmUSBNub::didTerminate(IOService *provider, IOOptionBits options, bool *defer)
{
    cancelBringUp();
    if (fIntf) {
        fIntf->close(this);
        fIntf = NULL;
    }
    return IOService::didTerminate(provider, options, defer);
}

IOReturn AicItlwmUSBNub::setPowerState(unsigned long, IOService *)
{
    return IOPMAckImplied;
}

void AicItlwmUSBNub::free()
{
    OSSafeReleaseNULL(fHal);
    fHalService = NULL;
    if (fLock) {
        IOLockFree(fLock);
        fLock = nullptr;
    }
    IOService::free();
}
