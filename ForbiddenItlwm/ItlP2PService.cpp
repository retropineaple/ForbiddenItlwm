/*
 * ItlP2PService.cpp
 * IOKit IOService + IOUserClient for ForbiddenItlwm Wi-Fi Direct P2P / Miracast.
 * Strictly validates ABI version & struct sizes, requires root privilege, and
 * resets P2P back to Idle whenever the userspace client closes or crashes.
 */
#include "ItlP2PService.hpp"
#include <IOKit/IOLib.h>

#define super IOService
OSDefineMetaClassAndStructors(ItlP2PService, IOService)

bool ItlP2PService::initWithHal(ItlHalService *hal)
{
    if (!hal || !super::init())
        return false;
    fOwnerLock = IOLockAlloc();
    if (!fOwnerLock)
        return false;
    fOwner = nullptr;
    fHal = hal;
    fHal->retain();
    return true;
}

bool ItlP2PService::start(IOService *provider)
{
    if (!super::start(provider))
        return false;
    setName(ITL_P2P_SERVICE_NAME);
    setProperty("ItlP2PABIVersion", ITL_P2P_ABI_VERSION, 32);
    IOLog("ForbiddenItlwm: ItlP2PService started (Wi-Fi Direct / Miracast ready, 0%% idle overhead)\n");
    return true;
}

void ItlP2PService::stop(IOService *provider)
{
    if (fOwnerLock) {
        IOLockLock(fOwnerLock);
        fOwner = nullptr;
        IOLockUnlock(fOwnerLock);
    }
    if (fHal && !fHal->isShutDown()) {
        struct ItlP2PModeRequest idleReq;
        memset(&idleReq, 0, sizeof(idleReq));
        idleReq.abi_version = ITL_P2P_ABI_VERSION;
        idleReq.mode = kItlP2PModeIdle;
        struct ItlP2PStatus dummy;
        memset(&dummy, 0, sizeof(dummy));
        (void)fHal->p2pSetMode(&idleReq, &dummy);
    }
    super::stop(provider);
}

void ItlP2PService::free()
{
    if (fOwnerLock) {
        IOLockFree(fOwnerLock);
        fOwnerLock = nullptr;
    }
    OSSafeReleaseNULL(fHal);
    super::free();
}

bool ItlP2PService::claimOwner(ItlP2PUserClient *client)
{
    if (!client || !fOwnerLock)
        return false;
    IOLockLock(fOwnerLock);
    bool ok = false;
    if (fOwner == nullptr || fOwner == client) {
        fOwner = client;
        ok = true;
    }
    IOLockUnlock(fOwnerLock);
    return ok;
}

bool ItlP2PService::releaseOwner(ItlP2PUserClient *client)
{
    if (!client || !fOwnerLock)
        return false;
    IOLockLock(fOwnerLock);
    bool released = false;
    if (fOwner == client) {
        fOwner = nullptr;
        released = true;
    }
    IOLockUnlock(fOwnerLock);
    return released;
}

bool ItlP2PService::hasOtherOwner(ItlP2PUserClient *client) const
{
    if (!fOwnerLock)
        return false;
    IOLockLock(fOwnerLock);
    const bool other = (fOwner != nullptr && fOwner != client);
    IOLockUnlock(fOwnerLock);
    return other;
}

IOReturn ItlP2PService::newUserClient(task_t owningTask, void *securityID, UInt32 type,
                                      OSDictionary *properties, IOUserClient **handler)
{
    if (!handler || !fHal || fHal->isShutDown())
        return kIOReturnNotReady;

    // Require root privileges to access raw P2P radio control
    if (IOUserClient::clientHasPrivilege(owningTask, kIOClientPrivilegeAdministrator) != kIOReturnSuccess) {
        IOLog("ForbiddenItlwm: ItlP2PUserClient rejected non-root client\n");
        return kIOReturnNotPrivileged;
    }

    auto *uc = new ItlP2PUserClient;
    if (!uc)
        return kIOReturnNoMemory;
    if (!uc->initWithTask(owningTask, securityID, type, properties)) {
        uc->release();
        return kIOReturnBadArgument;
    }
    if (!uc->attach(this)) {
        uc->release();
        return kIOReturnError;
    }
    if (!uc->start(this)) {
        uc->detach(this);
        uc->release();
        return kIOReturnError;
    }
    *handler = uc;
    return kIOReturnSuccess;
}

#undef super
#define super IOUserClient
OSDefineMetaClassAndStructors(ItlP2PUserClient, IOUserClient)

bool ItlP2PUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type,
                                    OSDictionary *properties)
{
    fTask = owningTask;
    fService = nullptr;
    return super::initWithTask(owningTask, securityID, type, properties);
}

bool ItlP2PUserClient::start(IOService *provider)
{
    if (!super::start(provider))
        return false;
    fService = OSDynamicCast(ItlP2PService, provider);
    return fService != nullptr;
}

void ItlP2PUserClient::resetP2PToIdle()
{
    if (fService && fService->releaseOwner(this) &&
        fService->getHal() && !fService->getHal()->isShutDown()) {
        struct ItlP2PModeRequest idleReq;
        memset(&idleReq, 0, sizeof(idleReq));
        idleReq.abi_version = ITL_P2P_ABI_VERSION;
        idleReq.mode = kItlP2PModeIdle;
        struct ItlP2PStatus dummy;
        memset(&dummy, 0, sizeof(dummy));
        (void)fService->getHal()->p2pSetMode(&idleReq, &dummy);
    }
}

void ItlP2PUserClient::stop(IOService *provider)
{
    resetP2PToIdle();
    fService = nullptr;
    super::stop(provider);
}

IOReturn ItlP2PUserClient::clientClose()
{
    resetP2PToIdle();
    if (!isInactive())
        terminate();
    return kIOReturnSuccess;
}

IOReturn ItlP2PUserClient::clientDied()
{
    resetP2PToIdle();
    return super::clientDied();
}

IOReturn ItlP2PUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
                                          IOExternalMethodDispatch *dispatch, OSObject *target,
                                          void *reference)
{
    if (!arguments || !fService || !fService->getHal() || fService->getHal()->isShutDown())
        return kIOReturnNotReady;

    ItlHalService *hal = fService->getHal();

    switch (selector) {
    case kItlP2PSelectorGetStatus: {
        if (!arguments->structureOutput || arguments->structureOutputSize < sizeof(ItlP2PStatus))
            return kIOReturnBadArgument;
        auto *out = static_cast<ItlP2PStatus *>(arguments->structureOutput);
        memset(out, 0, sizeof(*out));
        arguments->structureOutputSize = sizeof(ItlP2PStatus);
        return hal->p2pGetStatus(out);
    }
    case kItlP2PSelectorSetMode: {
        if (!arguments->structureInput || arguments->structureInputSize != sizeof(ItlP2PModeRequest) ||
            !arguments->structureOutput || arguments->structureOutputSize < sizeof(ItlP2PStatus))
            return kIOReturnBadArgument;
        const auto *req = static_cast<const ItlP2PModeRequest *>(arguments->structureInput);
        if (req->abi_version != ITL_P2P_ABI_VERSION)
            return kIOReturnBadArgument;
        if (req->mode == kItlP2PModeIdle) {
            if (fService->hasOtherOwner(this))
                return kIOReturnExclusiveAccess;
            (void)fService->releaseOwner(this);
        } else {
            if (!fService->claimOwner(this))
                return kIOReturnExclusiveAccess;
        }
        auto *out = static_cast<ItlP2PStatus *>(arguments->structureOutput);
        memset(out, 0, sizeof(*out));
        arguments->structureOutputSize = sizeof(ItlP2PStatus);
        IOReturn ret = hal->p2pSetMode(req, out);
        if (ret != kIOReturnSuccess && req->mode != kItlP2PModeIdle)
            (void)fService->releaseOwner(this);
        return ret;
    }
    case kItlP2PSelectorTxMgmt: {
        if (!fService->claimOwner(this))
            return kIOReturnExclusiveAccess;
        if (!arguments->structureInput || arguments->structureInputSize != sizeof(ItlP2PFrame))
            return kIOReturnBadArgument;
        const auto *frame = static_cast<const ItlP2PFrame *>(arguments->structureInput);
        if (frame->abi_version != ITL_P2P_ABI_VERSION || frame->length < 24 || frame->length > ITL_P2P_MAX_FRAME_LEN)
            return kIOReturnBadArgument;
        return hal->p2pTxMgmt(frame);
    }
    case kItlP2PSelectorRxMgmt: {
        if (!fService->claimOwner(this))
            return kIOReturnExclusiveAccess;
        if (!arguments->structureOutput || arguments->structureOutputSize < sizeof(ItlP2PFrame))
            return kIOReturnBadArgument;
        auto *out = static_cast<ItlP2PFrame *>(arguments->structureOutput);
        memset(out, 0, sizeof(*out));
        out->abi_version = ITL_P2P_ABI_VERSION;
        arguments->structureOutputSize = sizeof(ItlP2PFrame);
        return hal->p2pRxMgmt(out);
    }
    case kItlP2PSelectorConnectGO: {
        if (!fService->claimOwner(this))
            return kIOReturnExclusiveAccess;
        if (!arguments->structureInput || arguments->structureInputSize != sizeof(ItlP2PConnectGORequest))
            return kIOReturnBadArgument;
        const auto *req = static_cast<const ItlP2PConnectGORequest *>(arguments->structureInput);
        if (req->abi_version != ITL_P2P_ABI_VERSION || req->ssid_len > ITL_P2P_MAX_SSID_LEN)
            return kIOReturnBadArgument;
        IOReturn ret = hal->p2pConnectGO(req);
        if (ret != kIOReturnSuccess)
            (void)fService->releaseOwner(this);
        return ret;
    }
    case kItlP2PSelectorInstallKey: {
        if (!fService->claimOwner(this))
            return kIOReturnExclusiveAccess;
        if (!arguments->structureInput || arguments->structureInputSize != sizeof(ItlP2PKeyRequest))
            return kIOReturnBadArgument;
        const auto *req = static_cast<const ItlP2PKeyRequest *>(arguments->structureInput);
        if (req->abi_version != ITL_P2P_ABI_VERSION || req->key_len != 16)
            return kIOReturnBadArgument;
        return hal->p2pInstallKey(req);
    }
    case kItlP2PSelectorTxData: {
        if (!fService->claimOwner(this))
            return kIOReturnExclusiveAccess;
        if (!arguments->structureInput || arguments->structureInputSize != sizeof(ItlP2PFrame))
            return kIOReturnBadArgument;
        const auto *frame = static_cast<const ItlP2PFrame *>(arguments->structureInput);
        if (frame->abi_version != ITL_P2P_ABI_VERSION || frame->length < 14 || frame->length > 1536)
            return kIOReturnBadArgument;
        return hal->p2pTxData(frame);
    }
    case kItlP2PSelectorRxData: {
        if (!fService->claimOwner(this))
            return kIOReturnExclusiveAccess;
        if (!arguments->structureOutput || arguments->structureOutputSize < sizeof(ItlP2PFrame))
            return kIOReturnBadArgument;
        auto *out = static_cast<ItlP2PFrame *>(arguments->structureOutput);
        memset(out, 0, sizeof(*out));
        out->abi_version = ITL_P2P_ABI_VERSION;
        arguments->structureOutputSize = sizeof(ItlP2PFrame);
        return hal->p2pRxData(out);
    }
    default:
        return super::externalMethod(selector, arguments, dispatch, target, reference);
    }
}
