/*
 * ItlP2PService.hpp
 * IOKit IOService + IOUserClient bridge for ForbiddenItlwm Wi-Fi Direct (P2P / Miracast).
 */
#ifndef ITL_P2P_SERVICE_HPP
#define ITL_P2P_SERVICE_HPP

#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLocks.h>
#include <HAL/ItlHalService.hpp>
#include <ItlP2PProtocol.h>

class ItlP2PUserClient;

class ItlP2PService : public IOService {
    OSDeclareDefaultStructors(ItlP2PService)

public:
    bool initWithHal(ItlHalService *hal);
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    void free() override;
    IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                           OSDictionary *properties, IOUserClient **handler) override;

    ItlHalService *getHal() const { return fHal; }
    bool claimOwner(ItlP2PUserClient *client);
    bool releaseOwner(ItlP2PUserClient *client);
    bool hasOtherOwner(ItlP2PUserClient *client) const;

private:
    ItlHalService *fHal;
    IOLock *fOwnerLock;
    ItlP2PUserClient *fOwner;
};

class ItlP2PUserClient : public IOUserClient {
    OSDeclareDefaultStructors(ItlP2PUserClient)

public:
    bool initWithTask(task_t owningTask, void *securityID, UInt32 type,
                      OSDictionary *properties) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn clientClose() override;
    IOReturn clientDied() override;
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
                            IOExternalMethodDispatch *dispatch, OSObject *target,
                            void *reference) override;

private:
    void resetP2PToIdle();
    ItlP2PService *fService;
    task_t fTask;
};

#endif /* ITL_P2P_SERVICE_HPP */
