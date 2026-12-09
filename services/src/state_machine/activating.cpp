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

#include "activating.h"

#include <map>

#include "cellular_data_hisysevent.h"
#include "inactive.h"
#include "radio_event.h"
#include "apn_manager.h"

namespace OHOS {
namespace Telephony {
static const int32_t MAX_ERR_SET_CHDATA_CNT = 5;
static std::map<DisConnectionReason, PdpErrorReason> disconnReasonPdpErrorMap_ = {
    { DisConnectionReason::REASON_NORMAL, PdpErrorReason::PDP_ERR_TO_NORMAL },
    { DisConnectionReason::REASON_GSM_AND_CALLING_ONLY, PdpErrorReason::PDP_ERR_TO_GSM_AND_CALLING_ONLY },
    { DisConnectionReason::REASON_RETRY_CONNECTION, PdpErrorReason::PDP_ERR_RETRY },
    { DisConnectionReason::REASON_CLEAR_CONNECTION, PdpErrorReason::PDP_ERR_TO_CLEAR_CONNECTION },
    { DisConnectionReason::REASON_CHANGE_CONNECTION, PdpErrorReason::PDP_ERR_TO_CHANGE_CONNECTION },
    { DisConnectionReason::REASON_PERMANENT_REJECT, PdpErrorReason::PDP_ERR_TO_PERMANENT_REJECT },
    { DisConnectionReason::REASON_HANDOVER_CONNECTION, PdpErrorReason::PDP_ERR_NONE },
};

void Activating::StateBegin()
{
    TELEPHONY_LOGI("Enter activating state");
    std::shared_ptr<CellularDataStateMachine> stateMachine = stateMachine_.lock();
    if (stateMachine == nullptr) {
        TELEPHONY_LOGE("stateMachine is null");
        return;
    }
    isActive_ = true;
    // cid_ is kept after a teardown; clear it so that GetCid() reliably reports whether the
    // setup of the current activation has completed (see ProcessDisconnectDone).
    stateMachine->SetCid(0);
    disconnectPending_ = false;
    stateMachine->SetCurrentState(shared_from_this());
}

void Activating::StateEnd()
{
    TELEPHONY_LOGI("Exit activating state");
    isActive_ = false;
}

bool Activating::RilActivatePdpContextDone(const AppExecFwk::InnerEvent::Pointer &event)
{
    if (event == nullptr) {
        TELEPHONY_LOGE("event is null");
        return false;
    }
    std::shared_ptr<CellularDataStateMachine> stateMachine = stateMachine_.lock();
    if (stateMachine == nullptr) {
        TELEPHONY_LOGE("stateMachine is null");
        return false;
    }
    std::shared_ptr<SetupDataCallResultInfo> resultInfo = event->GetSharedObject<SetupDataCallResultInfo>();
    if (resultInfo == nullptr) {
        TELEPHONY_LOGI("resultInfo null, goto RilErrorResponse");
        return RilErrorResponse(event);
    }
    rilSetChdataErrCnt_ = 0;
    TELEPHONY_LOGI("callDone active: %{public}d flag: %{public}d, cid: %{public}d, reason: %{public}d",
        resultInfo->active, resultInfo->flag, resultInfo->cid, resultInfo->reason);
    if (stateMachine->connectId_.load() != resultInfo->flag) {
        TELEPHONY_LOGE("connectId is %{public}d, flag is %{public}d",
            stateMachine->connectId_.load(), resultInfo->flag);
        return false;
    }
    auto inActive = std::static_pointer_cast<Inactive>(stateMachine->inActiveState_);
    if (inActive == nullptr) {
        TELEPHONY_LOGE("Inactive is null");
        return false;
    }
    stateMachine->SetCid(resultInfo->cid);
    if (disconnectPending_) {
        return HandlePendingDisconnect(stateMachine, resultInfo);
    }
    if (resultInfo->reason != 0 || resultInfo->active == 0) {
        resultInfo->retryScene = static_cast<int32_t>(RetryScene::RETRY_SCENE_SETUP_DATA);
        inActive->SetDataCallResultInfo(resultInfo);
        inActive->SetDeActiveApnTypeId(stateMachine->apnId_);
        stateMachine->TransitionTo(stateMachine->inActiveState_);
        return true;
    }
    if (stateMachine->cdConnectionManager_ != nullptr) {
        stateMachine->cdConnectionManager_->AddActiveConnectionByCid(stateMachine_.lock());
    } else {
        TELEPHONY_LOGE("cdConnectionManager is null");
    }
    stateMachine->DeferEvent(std::move(event));
    stateMachine->TransitionTo(stateMachine->activeState_);
    return true;
}

bool Activating::RilErrorResponse(const AppExecFwk::InnerEvent::Pointer &event)
{
    std::shared_ptr<CellularDataStateMachine> stateMachine = stateMachine_.lock();
    if (stateMachine == nullptr) {
        TELEPHONY_LOGE("stateMachine is null");
        return false;
    }
    std::shared_ptr<RadioResponseInfo> rilInfo = event->GetSharedObject<RadioResponseInfo>();
    if (rilInfo == nullptr) {
        TELEPHONY_LOGE("SetupDataCallResultInfo and RadioResponseInfo is null");
        return false;
    }
    if (stateMachine->connectId_.load() != rilInfo->flag) {
        TELEPHONY_LOGE("connectId is %{public}d, flag is %{public}d", stateMachine->connectId_.load(), rilInfo->flag);
        return false;
    }
    bool disconnectPending = disconnectPending_;
    if (disconnectPending) {
        disconnectPending_ = false;
        TELEPHONY_LOGI("activation failed while disconnect pending, complete teardown");
    }
    TELEPHONY_LOGI("RadioResponseInfo flag:%{public}d error:%{public}d", rilInfo->flag, rilInfo->error);
    auto inActive = std::static_pointer_cast<Inactive>(stateMachine->inActiveState_);
    if (inActive == nullptr) {
        TELEPHONY_LOGE("Inactive is null");
        return false;
    }
    if (rilInfo->error == ErrType::ERR_SET_CHDATA_FAIL) {
        ++rilSetChdataErrCnt_;
        if (rilSetChdataErrCnt_ >= MAX_ERR_SET_CHDATA_CNT) {
            rilSetChdataErrCnt_ = 0;
            stateMachine->RestartRadio();
        }
    }
    inActive->SetPdpErrorReason(
        disconnectPending ? disconnReasonPdpErrorMap_[pendingReason_] : PdpErrorReason::PDP_ERR_RETRY);
    CellularDataHiSysEvent::WriteDataActivateFaultEvent(INVALID_PARAMETER, SWITCH_ON,
        CellularDataErrorCode::DATA_ERROR_RADIO_RESPONSEINFO_ERROR,
        "ErrType " + std::to_string(static_cast<int32_t>(rilInfo->error)));
    inActive->SetDeActiveApnTypeId(stateMachine->apnId_);
    stateMachine->TransitionTo(stateMachine->inActiveState_);
    return true;
}

bool Activating::ProcessDisconnectDone(const AppExecFwk::InnerEvent::Pointer &event)
{
    std::shared_ptr<CellularDataStateMachine> stateMachine = stateMachine_.lock();
    if (stateMachine == nullptr) {
        TELEPHONY_LOGE("stateMachine is null");
        return false;
    }
    if (event == nullptr) {
        TELEPHONY_LOGE("event is null");
        return false;
    }
    std::unique_ptr<DataDisconnectParams> object = event->GetUniqueObject<DataDisconnectParams>();
    if (object == nullptr) {
        TELEPHONY_LOGE("object is null");
        return false;
    }
    // A teardown request must not be dropped while a setup is still in flight (e.g. a default
    // data slot switch hitting the activating window). If the PDP already has a cid, deactivate
    // it now; otherwise defer the teardown until the setup result arrives so the real cid is known.
    DisConnectionReason reason = object->GetReason();
    if (stateMachine->GetCid() <= 0) {
        disconnectPending_ = true;
        pendingApnType_ = object->GetApnType();
        pendingReason_ = reason;
        TELEPHONY_LOGI("defer disconnect until activation completes, apnType:%{public}s",
            pendingApnType_.c_str());
        return PROCESSED;
    }
    auto inActive = std::static_pointer_cast<Inactive>(stateMachine->inActiveState_);
    if (inActive == nullptr) {
        TELEPHONY_LOGE("inActive is null");
        return false;
    }
    inActive->SetPdpErrorReason(disconnReasonPdpErrorMap_[reason]);
    if (stateMachine->stateMachineEventHandler_ != nullptr) {
        stateMachine->stateMachineEventHandler_->RemoveEvent(CellularDataEventCode::MSG_CONNECT_TIMEOUT_CHECK);
    }
    stateMachine->FreeConnection(*object);
    stateMachine->TransitionTo(stateMachine->disconnectingState_);
    return PROCESSED;
}

bool Activating::HandlePendingDisconnect(const std::shared_ptr<CellularDataStateMachine> &stateMachine,
    const std::shared_ptr<SetupDataCallResultInfo> &resultInfo)
{
    disconnectPending_ = false;
    auto inActive = std::static_pointer_cast<Inactive>(stateMachine->inActiveState_);
    if (resultInfo->reason != 0 || resultInfo->active == 0) {
        // The PDP was never established, so there is nothing to deactivate. Complete the pending
        // teardown by reporting the activation failure instead of leaving it unanswered.
        resultInfo->retryScene = static_cast<int32_t>(RetryScene::RETRY_SCENE_SETUP_DATA);
        inActive->SetDataCallResultInfo(resultInfo);
        inActive->SetDeActiveApnTypeId(stateMachine->apnId_);
        stateMachine->TransitionTo(stateMachine->inActiveState_);
        return true;
    }
    inActive->SetPdpErrorReason(disconnReasonPdpErrorMap_[pendingReason_]);
    if (stateMachine->stateMachineEventHandler_ != nullptr) {
        stateMachine->stateMachineEventHandler_->RemoveEvent(CellularDataEventCode::MSG_CONNECT_TIMEOUT_CHECK);
    }
    DataDisconnectParams params(pendingApnType_, pendingReason_);
    stateMachine->FreeConnection(params);
    stateMachine->TransitionTo(stateMachine->disconnectingState_);
    TELEPHONY_LOGI("activation succeeded while disconnect pending, deactivate cid:%{public}d",
        stateMachine->GetCid());
    return true;
}

void Activating::ProcessConnectTimeout(const AppExecFwk::InnerEvent::Pointer &event)
{
    if (event == nullptr) {
        TELEPHONY_LOGE("event is null");
        return;
    }
    int32_t connectId = event->GetParam();
    std::shared_ptr<CellularDataStateMachine> stateMachine = stateMachine_.lock();
    if (stateMachine == nullptr) {
        TELEPHONY_LOGE("stateMachine is null");
        return;
    }
    if (connectId != stateMachine->connectId_.load()) {
        return;
    }
    int64_t currentTime =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    if ((currentTime - stateMachine->startTimeConnectTimeoutTask_) < CONNECTION_TASK_TIME) {
        TELEPHONY_LOGE("ProcessConnectTimeout error, delay: %{public}lld",
            static_cast<long long>(currentTime - stateMachine->startTimeConnectTimeoutTask_));
        return;
    }
    auto inActive = std::static_pointer_cast<Inactive>(stateMachine->inActiveState_);
    if (inActive == nullptr) {
        TELEPHONY_LOGE("Inactive is null");
        return;
    }
    bool disconnectPending = disconnectPending_;
    if (disconnectPending) {
        disconnectPending_ = false;
        TELEPHONY_LOGI("activation timeout while disconnect pending, complete teardown");
    }
    inActive->SetDeActiveApnTypeId(stateMachine->apnId_);
    inActive->SetPdpErrorReason(
        disconnectPending ? disconnReasonPdpErrorMap_[pendingReason_] : PdpErrorReason::PDP_ERR_RETRY);
    stateMachine->TransitionTo(stateMachine->inActiveState_);
    std::string apnType = ApnManager::FindApnNameByApnId(stateMachine->apnId_);
    CellularDataHiSysEvent::WriteDataActivateFaultEvent(stateMachine->GetSlotId(), SWITCH_ON,
        CellularDataErrorCode::DATA_ERROR_DATA_ACTIVATE_TIME_OUT, apnType + " activate time out.");
    TELEPHONY_LOGI("ProcessConnectTimeout");
}

bool Activating::StateProcess(const AppExecFwk::InnerEvent::Pointer &event)
{
    if (event == nullptr) {
        TELEPHONY_LOGE("event is null");
        return false;
    }
    std::shared_ptr<CellularDataStateMachine> stateMachine = stateMachine_.lock();
    if (stateMachine == nullptr) {
        TELEPHONY_LOGE("stateMachine is null");
        return false;
    }
    bool retVal = false;
    uint32_t eventCode = event->GetInnerEventId();
    switch (eventCode) {
        case CellularDataEventCode::MSG_SM_DRS_OR_RAT_CHANGED:
            [[fallthrough]];
        case CellularDataEventCode::MSG_SM_CONNECT:
            TELEPHONY_LOGI("Activating::MSG_SM_CONNECT");
            stateMachine->DeferEvent(std::move(event));
            retVal = PROCESSED;
            break;
        case RadioEvent::RADIO_RIL_SETUP_DATA_CALL: {
            retVal = RilActivatePdpContextDone(event);
            break;
        }
        case CellularDataEventCode::MSG_SM_DISCONNECT:
            [[fallthrough]];
        case CellularDataEventCode::MSG_SM_DISCONNECT_ALL:
            retVal = ProcessDisconnectDone(event);
            break;
        case CellularDataEventCode::MSG_SM_GET_LAST_FAIL_DONE:
            stateMachine->TransitionTo(stateMachine->inActiveState_);
            retVal = PROCESSED;
            break;
        case CellularDataEventCode::MSG_GET_RIL_BANDWIDTH:
            stateMachine->DeferEvent(std::move(event));
            break;
        case CellularDataEventCode::MSG_CONNECT_TIMEOUT_CHECK:
            ProcessConnectTimeout(event);
            retVal = PROCESSED;
            break;
        default:
            TELEPHONY_LOGE("eventCode:%{public}d goto default", eventCode);
            break;
    }
    return retVal;
}
} // namespace Telephony
} // namespace OHOS