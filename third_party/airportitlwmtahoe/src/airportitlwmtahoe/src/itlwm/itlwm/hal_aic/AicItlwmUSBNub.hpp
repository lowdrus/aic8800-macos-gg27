/*
 * USB nub for the AIC8800D80 HAL in the plain itlwm (IOEthernetController + HeliPort) build. GPL-2.0.
 *
 * Same job as AicUSBDeviceWrapper in AirportItlwm, without IO80211Family: it opens USB interface 2,
 * brings the firmware up on its own thread and only then registers, so the "itlwm-aic8800"
 * personality (IOProviderClass AicItlwmUSBNub) matches itlwm on it. itlwm makes its own IOWorkLoop.
 */
#ifndef AicItlwmUSBNub_hpp
#define AicItlwmUSBNub_hpp

#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/usb/IOUSBHostInterface.h>
#include <kern/thread.h>
#include <HAL/ItlHalService.hpp>

class ItlAic;

class AicItlwmUSBNub : public IOService {
    OSDeclareDefaultStructors(AicItlwmUSBNub)

public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    bool didTerminate(IOService *provider, IOOptionBits options, bool *defer) override;
    IOReturn setPowerState(unsigned long powerStateOrdinal, IOService *whatDevice) override;
    void free() override;

    ItlHalService *fHalService = nullptr;   // itlwm::probe() takes its own reference

private:
    static void bringUpThread(void *arg, wait_result_t);
    void bringUp();
    void cancelBringUp();

    IOUSBHostInterface *fIntf = nullptr;
    ItlAic *fHal = nullptr;
    IOLock *fLock = nullptr;
    bool fTerminating = false;              // under fLock
    bool fBringUpRunning = false;           // under fLock
};

#endif /* AicItlwmUSBNub_hpp */
