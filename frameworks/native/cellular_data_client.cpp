/*
 * Copyright (C) 2021 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "cellular_data_client.h"

#include "iservice_registry.h"
#include "system_ability_definition.h"
#include "telephony_errors.h"
#include "telephony_log_wrapper.h"
#include "telephony_types.h"

namespace OHOS {
namespace Telephony {
std::atomic<int32_t> CellularDataClient::defaultCellularDataSlotId_{INVALID_MAIN_CARD_SLOTID};
std::atomic<int32_t> CellularDataClient::defaultCellularDataSimId_{0};
std::atomic<CellularDataClient *> CellularDataClient::instancePtr_{nullptr};
CellularDataClient::CellularDataClient()
{
    if (callback_ == nullptr) {
        callback_ = new DataSimAccountCallback();
    }
    instancePtr_.store(this);
}

CellularDataClient::~CellularDataClient()
{
    // State cleanup only. The unregister and the death recipient removal are IPC calls and belong
    // to the so unload hook: on the dlclose path the hook has already done them, and during process
    // exit the binder state is undefined, so a second IPC based cleanup here would only add risk.
    // Clearing instancePtr_ keeps the hook from reaching a destroyed object if the singleton is
    // ever changed to a static instance, where the destructor runs before the .fini_array hook.
    CellularDataClient *expected = this;
    instancePtr_.compare_exchange_strong(expected, nullptr);
    defaultCellularDataSlotId_.store(INVALID_MAIN_CARD_SLOTID);
    defaultCellularDataSimId_.store(0);
}

void CellularDataClient::ReleaseInstanceOnSoUnload()
{
    // Take the pointer instead of just reading it, so that a second entry cannot reach an already
    // released instance: the hook is idempotent and the release below happens at most once.
    CellularDataClient *client = instancePtr_.exchange(nullptr);
    if (client == nullptr) {
        TELEPHONY_LOGI("cellular data client is not created or already released, no need to release");
        return;
    }
    client->ReleaseProxyOnSoUnload();
}

void CellularDataClient::ReleaseProxyOnSoUnload()
{
    std::lock_guard<std::mutex> lock(mutexProxy_);
    sptr<ICellularDataManager> proxy = proxy_;
    if (proxy != nullptr) {
        if (registerStatus_ && callback_ != nullptr) {
            int32_t ret = proxy->UnregisterSimAccountCallback(callback_);
            TELEPHONY_LOGI("unregister sim account callback before so unload, ret:%{public}d", ret);
        }
        if (deathRecipient_ != nullptr) {
            sptr<IRemoteObject> serviceRemote = proxy->AsObject();
            if (serviceRemote != nullptr) {
                serviceRemote->RemoveDeathRecipient(deathRecipient_);
                TELEPHONY_LOGI("remove death recipient before so unload");
            }
        }
    }
    registerStatus_ = false;
    deathRecipient_ = nullptr;
    proxy_ = nullptr;
    defaultCellularDataSlotId_.store(INVALID_MAIN_CARD_SLOTID);
    defaultCellularDataSimId_.store(0);
    // callback_ is kept on purpose: the service side sends the stub reference decrement
    // asynchronously, and deleting the stub after this so is unmapped would dispatch a virtual
    // destructor into unmapped code. One leaked stub per unload is cheaper than that crash.
    // The leak is bounded: callers load this so once per process and a dlopen/dlclose loop is not
    // a supported usage, so at most one stub is left behind in a process lifetime.
}

void CellularDataClient::RemoveDeathRecipient()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        return;
    }
    sptr<IRemoteObject> serviceRemote = proxy_->AsObject();
    if (serviceRemote != nullptr && deathRecipient_) {
        serviceRemote->RemoveDeathRecipient(deathRecipient_);
    }
}

bool CellularDataClient::IsValidSlotId(int32_t slotId)
{
    return ((slotId >= DEFAULT_SIM_SLOT_ID) && (slotId < SIM_SLOT_COUNT));
}

sptr<ICellularDataManager> CellularDataClient::GetProxy()
{
    std::lock_guard<std::mutex> lock(mutexProxy_);
    if (proxy_ != nullptr) {
        return proxy_;
    }

    sptr<IRemoteObject> obj;
    if (!IsCellularDataSysAbilityExist(obj)) {
        TELEPHONY_LOGE("Failed to get cellular data service");
        return nullptr;
    }
    std::unique_ptr<CellularDataDeathRecipient> recipient = std::make_unique<CellularDataDeathRecipient>(*this);
    if (recipient == nullptr) {
        TELEPHONY_LOGE("recipient is null");
        return nullptr;
    }
    sptr<IRemoteObject::DeathRecipient> dr(recipient.release());
    if ((obj->IsProxyObject()) && (!obj->AddDeathRecipient(dr))) {
        TELEPHONY_LOGE("Failed to add death recipient");
        return nullptr;
    }
    proxy_ = iface_cast<ICellularDataManager>(obj);
    deathRecipient_ = dr;
    TELEPHONY_LOGD("Succeed to connect cellular data service %{public}d", proxy_ == nullptr);
    return proxy_;
}

void CellularDataClient::OnRemoteDied(const wptr<IRemoteObject> &remote)
{
    if (remote == nullptr) {
        TELEPHONY_LOGE("remote is nullptr");
        return;
    }
    std::lock_guard<std::mutex> lock(mutexProxy_);
    if (proxy_ == nullptr) {
        TELEPHONY_LOGE("proxy_ is nullptr");
        return;
    }
    sptr<IRemoteObject> serviceRemote = proxy_->AsObject();
    if ((serviceRemote != nullptr) && (serviceRemote == remote.promote())) {
        serviceRemote->RemoveDeathRecipient(deathRecipient_);
        proxy_ = nullptr;
        defaultCellularDataSlotId_.store(INVALID_MAIN_CARD_SLOTID);
        defaultCellularDataSimId_.store(0);
        registerStatus_ = false;
        TELEPHONY_LOGE("on remote died");
    }
}

bool CellularDataClient::IsConnect()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    return (proxy != nullptr);
}

void CellularDataClient::RegisterSimAccountCallback()
{
    if (callback_ == nullptr) {
        TELEPHONY_LOGE("callback_ is nullptr");
        return;
    }
    if (registerStatus_) {
        return;
    }
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return;
    }
    int32_t ret = proxy->RegisterSimAccountCallback(callback_);
    TELEPHONY_LOGD("ret:%{public}d", ret);
    if (ret == TELEPHONY_ERR_SUCCESS) {
        registerStatus_ = true;
    }
}

void CellularDataClient::UnregisterSimAccountCallback()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return;
    }
    int32_t ret = proxy->UnregisterSimAccountCallback(callback_);
    TELEPHONY_LOGD("ret:%{public}d", ret);
}

int32_t CellularDataClient::GetDefaultCellularDataSlotId()
{
    RegisterSimAccountCallback();
    int32_t defaultSlotId = defaultCellularDataSlotId_.load();
    if (IsValidSlotId(defaultSlotId) && registerStatus_) {
        return defaultSlotId;
    }
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t slotId;
    int32_t ret = proxy->GetDefaultCellularDataSlotId(slotId);
    if (ret != TELEPHONY_ERR_SUCCESS) {
        TELEPHONY_LOGE("GetDefaultCellularDataSlotId IPC error, %{public}d", ret);
        return ret;
    }
    defaultCellularDataSlotId_.store(slotId);
    return slotId;
}

int32_t CellularDataClient::GetDefaultCellularDataSlotIdFromProxy()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    // LCOV_EXCL_START
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return -1;
    }
    // LCOV_EXCL_STOP
    int32_t slotId;
    int32_t ret = proxy->GetDefaultCellularDataSlotId(slotId);
    // LCOV_EXCL_START
    if (ret != TELEPHONY_ERR_SUCCESS) {
        TELEPHONY_LOGE("GetDefaultCellularDataSlotId IPC error, %{public}d", ret);
        return -1;
    }
    // LCOV_EXCL_STOP
    return slotId;
}

int32_t CellularDataClient::GetDefaultCellularDataSimId(int32_t &simId)
{
    RegisterSimAccountCallback();
    int32_t defaultSimId = defaultCellularDataSimId_.load();
    if (defaultSimId > 0) {
        simId = defaultSimId;
        return TELEPHONY_ERR_SUCCESS;
    }
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t result = proxy->GetDefaultCellularDataSimId(simId);
    if (result == TELEPHONY_ERR_SUCCESS) {
        defaultCellularDataSimId_.store(simId);
    }
    return result;
}

int32_t CellularDataClient::SetDefaultCellularDataSlotId(int32_t slotId)
{
    RegisterSimAccountCallback();
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t result = proxy->SetDefaultCellularDataSlotId(slotId);
    if (result == TELEPHONY_ERR_SUCCESS) {
        defaultCellularDataSlotId_.store(slotId);
        int32_t simId = 0;
        int32_t ret = proxy->GetDefaultCellularDataSimId(simId);
        if (ret == TELEPHONY_ERR_SUCCESS) {
            defaultCellularDataSimId_.store(simId);
        }
    }
    return result;
}

int32_t CellularDataClient::UpdateDefaultCellularDataSlotId()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t slotId = INVALID_MAIN_CARD_SLOTID;
    int32_t simId = 0;
    proxy->GetDefaultCellularDataSlotId(slotId);
    proxy->GetDefaultCellularDataSimId(simId);
    defaultCellularDataSlotId_.store(slotId);
    defaultCellularDataSimId_.store(simId);
    return slotId;
}

int32_t CellularDataClient::EnableCellularData(bool enable)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->EnableCellularData(enable);
}

int32_t CellularDataClient::EnableIntelligenceSwitch(bool enable)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->EnableIntelligenceSwitch(enable);
}

int32_t CellularDataClient::IsCellularDataEnabled(bool &dataEnabled)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->IsCellularDataEnabled(dataEnabled);
}

int32_t CellularDataClient::GetCellularDataState()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t state;
    int32_t ret = proxy->GetCellularDataState(state);
    if (ret != TELEPHONY_ERR_SUCCESS) {
        return ret;
    }
    return state;
}

int32_t CellularDataClient::GetApnState(int32_t slotId, const std::string &apnType)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t state;
    int32_t ret = proxy->GetApnState(slotId, apnType, state);
    if (ret != TELEPHONY_ERR_SUCCESS) {
        return ret;
    }
    return state;
}

int32_t CellularDataClient::GetDataRecoveryState()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t state;
    int32_t ret = proxy->GetDataRecoveryState(state);
    if (ret != TELEPHONY_ERR_SUCCESS) {
        return ret;
    }
    return state;
}

int32_t CellularDataClient::IsCellularDataRoamingEnabled(int32_t slotId, bool &dataRoamingEnabled)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->IsCellularDataRoamingEnabled(slotId, dataRoamingEnabled);
}

int32_t CellularDataClient::EnableCellularDataRoaming(int32_t slotId, bool enable)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->EnableCellularDataRoaming(slotId, enable);
}

int32_t CellularDataClient::GetCellularDataFlowType()
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t type;
    int32_t ret = proxy->GetCellularDataFlowType(type);
    if (ret != TELEPHONY_ERR_SUCCESS) {
        return ret;
    }
    return type;
}

int32_t CellularDataClient::HasInternetCapability(int32_t slotId, int32_t cid)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t capability;
    int32_t ret = proxy->HasInternetCapability(slotId, cid, capability);
    if (ret != TELEPHONY_ERR_SUCCESS) {
        return ret;
    }
    return capability;
}

int32_t CellularDataClient::ClearCellularDataConnections(int32_t slotId)
{
    return ClearAllConnections(slotId, DisConnectionReason::REASON_CLEAR_CONNECTION);
}

int32_t CellularDataClient::GetDataConnApnAttr(int32_t slotId, ApnItem::Attribute &apnAttr)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    ApnAttribute apnAfterTrans;
    ApnAttribute::TransferApnAttributeBeforeIpc(apnAttr, apnAfterTrans);
    int32_t ret = proxy->GetDataConnApnAttr(slotId, apnAfterTrans);
    ApnAttribute::TransferApnAttributeAfterIpc(apnAttr, apnAfterTrans);
    return ret;
}

int32_t CellularDataClient::GetDataConnIpType(int32_t slotId, std::string &ipType)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->GetDataConnIpType(slotId, ipType);
}

int32_t CellularDataClient::ClearAllConnections(int32_t slotId, DisConnectionReason reason)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t reasonIpc = static_cast<int32_t> (reason);
    return proxy->ClearAllConnections(slotId, reasonIpc);
}

int32_t CellularDataClient::HandleApnChanged(int32_t slotId)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->HandleApnChanged(slotId);
}

int32_t CellularDataClient::IsNeedDoRecovery(int32_t slotId, bool needDoRecovery)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->IsNeedDoRecovery(slotId, needDoRecovery);
}

int32_t CellularDataClient::InitCellularDataController(int32_t slotId)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->InitCellularDataController(slotId);
}

bool CellularDataClient::IsCellularDataSysAbilityExist(sptr<IRemoteObject> &object) __attribute__((no_sanitize("cfi")))
{
    sptr<ISystemAbilityManager> sm = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (sm == nullptr) {
        TELEPHONY_LOGE("IsCellularDataSysAbilityExist Get ISystemAbilityManager failed, no SystemAbilityManager");
        return false;
    }
    object = sm->CheckSystemAbility(TELEPHONY_CELLULAR_DATA_SYS_ABILITY_ID);
    if (object == nullptr) {
        TELEPHONY_LOGE("No CesServiceAbility");
        return false;
    }
    return true;
}

int32_t CellularDataClient::EstablishAllApnsIfConnectable(int32_t slotId)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->EstablishAllApnsIfConnectable(slotId);
}

int32_t CellularDataClient::GetCellularDataSupplierId(int32_t slotId, uint64_t capability, uint32_t &supplierId)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->GetCellularDataSupplierId(slotId, capability, supplierId);
}

int32_t CellularDataClient::CorrectNetSupplierNoAvailable(int32_t slotId)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->CorrectNetSupplierNoAvailable(slotId);
}

int32_t CellularDataClient::GetSupplierRegisterState(uint32_t supplierId, int32_t &regState)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->GetSupplierRegisterState(supplierId, regState);
}

int32_t CellularDataClient::GetIfSupportDunApn(bool &isSupportDun)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->GetIfSupportDunApn(isSupportDun);
}

int32_t CellularDataClient::GetDefaultActReportInfo(int32_t slotId, ApnActivateReportInfo &info)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    ApnActivateReportInfoIpc infoIpc = info;
    int32_t ret = proxy->GetDefaultActReportInfo(slotId, infoIpc);
    ApnActivateReportInfoIpc::transferToReportInfo(infoIpc, info);
    return ret;
}

int32_t CellularDataClient::GetInternalActReportInfo(int32_t slotId, ApnActivateReportInfo &info)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    ApnActivateReportInfoIpc infoIpc = info;
    int32_t ret = proxy->GetInternalActReportInfo(slotId, infoIpc);
    ApnActivateReportInfoIpc::transferToReportInfo(infoIpc, info);
    return ret;
}

int32_t CellularDataClient::QueryApnIds(ApnInfo apnInfo, std::vector<uint32_t> &apnIdList)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    TELEPHONY_LOGI("QueryApnIds apnInfo");
    return proxy->QueryApnIds(apnInfo, apnIdList);
}

int32_t CellularDataClient::SetPreferApn(int32_t apnId)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    TELEPHONY_LOGI("SetPreferApn");
    return proxy->SetPreferApn(apnId);
}

int32_t CellularDataClient::QueryAllApnInfo(std::vector<ApnInfo> &apnInfoList)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    TELEPHONY_LOGI("QueryAllApnInfo");
    return proxy->QueryAllApnInfo(apnInfoList);
}

int32_t CellularDataClient::SendUrspDecodeResult(int32_t slotId, std::vector<uint8_t> buffer)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t result = proxy->SendUrspDecodeResult(slotId, buffer);
    return result;
}
 
int32_t CellularDataClient::SendUePolicySectionIdentifier(int32_t slotId, std::vector<uint8_t> buffer)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t result = proxy->SendUePolicySectionIdentifier(slotId, buffer);
    return result;
}
 
int32_t CellularDataClient::SendImsRsdList(int32_t slotId, std::vector<uint8_t> buffer)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t result = proxy->SendImsRsdList(slotId, buffer);
    return result;
}
 
int32_t CellularDataClient::GetNetworkSliceAllowedNssai(int32_t slotId, std::vector<uint8_t> buffer)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t result = proxy->GetNetworkSliceAllowedNssai(slotId, buffer);
    return result;
}
 
int32_t CellularDataClient::GetNetworkSliceEhplmn(int32_t slotId)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    int32_t result = proxy->GetNetworkSliceEhplmn(slotId);
    return result;
}

int32_t CellularDataClient::GetActiveApnName(std::string &apnName)
{
    sptr<ICellularDataManager> proxy = GetProxy();
    if (proxy == nullptr) {
        TELEPHONY_LOGE("proxy is null");
        return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
    }
    return proxy->GetActiveApnName(apnName);
}

/*
 * Runs when this so is unloaded (dlclose of the so itself or of a so that depends on it).
 * The cellular data service keeps a reference to the sim account callback stub created here, and
 * this client keeps a death recipient registered on the service proxy. Both objects dispatch
 * through vtables that live in this so, so anything that reaches them after the unload crashes the
 * process. Unregister the callback and drop the proxy here, while the code is still mapped.
 *
 * Boundary of this protection, so nobody reads it as a full fix:
 * 1. unregister only stops new dispatches; a notification the service already queued still reaches
 *    the callback vtable after the unload;
 * 2. a service thread that was blocked inside the callback when the unload started resumes into
 *    unmapped code;
 * 3. a service restart after the unload still crashes this process, because the IPC layer releases
 *    its reference to the leaked stub through that stub's vtable.
 * Callers must not touch this client after unload, and items 1 to 3 are tracked as follow-up work.
 */
namespace {
__attribute__((destructor)) void CellularDataClientSoUnload()
{
    CellularDataClient::ReleaseInstanceOnSoUnload();
}
} // namespace
} // namespace Telephony
} // namespace OHOS
