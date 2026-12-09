/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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
#define private public
#define protected public

#include "activating.h"
#include "active.h"
#include "apn_manager.h"
#include "cellular_data_state_machine.h"
#include "data_connection_manager.h"
#include "data_disconnect_params.h"
#include "default.h"
#include "disconnecting.h"
#include "gtest/gtest.h"
#include "inactive.h"
#include "incall_data_state_machine.h"
#include "tel_event_handler.h"
#include "telephony_types.h"
#include "utils/test_async_utils.h"

namespace OHOS {
namespace Telephony {
using namespace testing::ext;

static const int32_t SLEEP_TIME = 3;

/*
 * connectId_ 竞态说明：每个用例经 fixture 成员 cellularMachine 重建状态机并 Init()，
 * Init() 末尾 StateMachine::Start() 异步投递 MSG_STATE_MACHINE_INIT，FFRT 线程延迟处理时
 * TransitionTo(inactiveState_) → Inactive::StateBegin 的 connectId_.fetch_add(1) 会在
 * 用例已执行 connectId_ = 1 之后并发把它改成 2，击穿 RilActivatePdpContextDone 的
 * "connectId != flag 早退"弧（b8 DT 轮 RilActivatePdpContextDone_002 失败根因）。
 * 故所有 connectId_ 赋值前统一 DrainTelEventHandler 排空机器事件队列，消除窗口。
 */
class CellularStateMachineTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
    std::shared_ptr<CellularDataStateMachine> cellularMachine;
};
void CellularStateMachineTest::SetUpTestCase() {}

void CellularStateMachineTest::TearDownTestCase()
{
    sleep(SLEEP_TIME);
}

void CellularStateMachineTest::SetUp() {}

void CellularStateMachineTest::TearDown() {}

class CellularMachineTest : public TelEventHandler {
public:
    CellularMachineTest() : TelEventHandler("CellularDataStateMachineTest") {}
    ~CellularMachineTest()
    {
        // 用例结束先停机排空 FFRT 队列再析构，规避 TelEventQueue 生命周期竞态（DT Signal 6）
        if (cellularDataStateMachine_ != nullptr) {
            if (cellularDataStateMachine_->cdConnectionManager_ != nullptr) {
                TestAsyncUtils::DrainStateMachine(cellularDataStateMachine_->cdConnectionManager_.get());
            }
            TestAsyncUtils::DrainStateMachine(cellularDataStateMachine_.get());
            cellularDataStateMachine_ = nullptr;
        }
        TestAsyncUtils::DrainTelEventHandler(this);
    }
    std::shared_ptr<CellularDataStateMachine> CreateCellularDataConnect(int32_t slotId);

public:
    std::shared_ptr<CellularDataStateMachine> cellularDataStateMachine_ = nullptr;
};

std::shared_ptr<CellularDataStateMachine> CellularMachineTest::CreateCellularDataConnect(int32_t slotId)
{
    if (cellularDataStateMachine_ != nullptr) {
        return cellularDataStateMachine_;
    }
    auto connectionManager = std::make_shared<DataConnectionManager>(slotId);
    if (connectionManager == nullptr) {
        return nullptr;
    }
    connectionManager->Init();
    cellularDataStateMachine_ = std::make_shared<CellularDataStateMachine>(
        connectionManager, std::static_pointer_cast<TelEventHandler>(shared_from_this()));
    return cellularDataStateMachine_;
}

/**
 * @tc.number   Active_RefreshTcpBufferSizes_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Active_RefreshTcpBufferSizes_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto active = std::static_pointer_cast<Active>(cellularMachine->activeState_);
    active->stateMachine_ = cellularMachine;
    active->RefreshTcpBufferSizes();
    ASSERT_TRUE(cellularMachine != nullptr);
}

/**
 * @tc.number   Activating_StateBegin_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_StateBegin_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    activating->StateBegin();
    EXPECT_EQ(activating->isActive_, true);
}

/**
 * @tc.number   Activating_StateProcess_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_StateProcess_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DRS_OR_RAT_CHANGED);
    bool result = activating->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_CONNECT);
    result = activating->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(RadioEvent::RADIO_RIL_SETUP_DATA_CALL);
    result = activating->StateProcess(event);
    EXPECT_EQ(result, false);
    event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_GET_LAST_FAIL_DONE);
    result = activating->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_GET_RIL_BANDWIDTH);
    result = activating->StateProcess(event);
    EXPECT_EQ(result, false);
    event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_CONNECT_TIMEOUT_CHECK);
    result = activating->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(0);
    result = activating->StateProcess(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_ProcessConnectTimeout_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessConnectTimeout_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_CONNECT, 1);
    activating->ProcessConnectTimeout(event);
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->inActiveState_);
}

/**
 * @tc.number   Activating_ProcessConnectTimeout_002
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessConnectTimeout_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    cellularMachine->TransitionTo(cellularMachine->disconnectingState_);
    cellularMachine = nullptr;
    activating->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(1);
    activating->ProcessConnectTimeout(event);
    EXPECT_EQ(cellularMachine == nullptr, true);
}

/**
 * @tc.number   Activating_ProcessConnectTimeout_003
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessConnectTimeout_003, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        EXPECT_NE(machine, nullptr);
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    cellularMachine->TransitionTo(cellularMachine->disconnectingState_);
    activating->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(0);
    activating->ProcessConnectTimeout(event);
    cellularMachine->IsInactiveState();
}

/**
 * @tc.number   Activating_CellularDataStateMachine_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_CellularDataStateMachine_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    cellularMachine = nullptr;
    activating->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(0);
    activating->StateBegin();
    EXPECT_EQ(activating->isActive_, false);
    auto result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, false);
    result = activating->StateProcess(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Disconnecting_StateBegin_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_StateBegin_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    disconnecting->stateMachine_ = cellularMachine;
    disconnecting->StateBegin();
    EXPECT_EQ(disconnecting->isActive_, true);
}

/**
 * @tc.number   Disconnecting_ProcessConnectTimeout_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessConnectTimeout_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT);
    auto destBefore = cellularMachine->stateMachineEventHandler_->destState_;
    cellularMachine->ProcessConnectionLostTimeout(event);
    // GetParam(0) != connectId(1) → "过期超时"早退不转移。改断同步语义 destState_ 调用前后不变
    // （原 IsInactiveState() 断言在异步 init 落地时恒真，天然竞态，b9 轮实证翻车）
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, destBefore);
}

/**
 * @tc.number   Disconnecting_ProcessConnectTimeout_002
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessConnectTimeout_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT);
    auto destBefore = cellularMachine->stateMachineEventHandler_->destState_;
    cellularMachine->ProcessConnectionLostTimeout(event);
    // 同 _001：早退不转移，断言 destState_ 不变（同步语义，时序无关）
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, destBefore);
}

/**
 * @tc.number   Disconnecting_ProcessRilAdapterHostDied_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessRilAdapterHostDied_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT);
    disconnecting->ProcessRilAdapterHostDied(event);
    // 尾路径必 TransitionTo(inactive)：断同步语义 destState_（原 IsInactiveState() 断言依赖
    // 异步转移尚未落地，init 落地即恒真，天然竞态）
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->inActiveState_);
}

/**
 * @tc.number   Disconnecting_ProcessRilDeactivateDataCall_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessRilDeactivateDataCall_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        EXPECT_NE(machine, nullptr);
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT);
    disconnecting->ProcessRilDeactivateDataCall(event);
    cellularMachine->IsInactiveState();
}

/**
 * @tc.number   Disconnecting_ProcessRilDeactivateDataCall_002
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessRilDeactivateDataCall_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        EXPECT_NE(machine, nullptr);
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    cellularMachine->TransitionTo(cellularMachine->defaultState_);
    cellularMachine->stateMachineEventHandler_ = nullptr;
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT);
    disconnecting->ProcessRilDeactivateDataCall(event);
    cellularMachine->IsInactiveState();
}

/**
 * @tc.number   Disconnecting_ProcessRilDeactivateDataCall_003
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessRilDeactivateDataCall_003, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        EXPECT_NE(machine, nullptr);
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    cellularMachine->TransitionTo(cellularMachine->defaultState_);
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT);
    event = nullptr;
    disconnecting->ProcessRilDeactivateDataCall(event);
    cellularMachine->IsInactiveState();
}

/**
 * @tc.number   Disconnecting_ProcessRilDeactivateDataCall_004
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessRilDeactivateDataCall_004, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    disconnecting->stateMachine_ = cellularMachine;
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::ERR_GENERIC_FAILURE;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, radioResponseInfo);
    disconnecting->ProcessRilDeactivateDataCall(event);
    // connectId==flag 尾路径必 TransitionTo(inactive)：断同步语义 destState_（原 IsInactiveState()
    // 断言依赖异步转移尚未落地，天然竞态，b9 轮实证翻车）
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->inActiveState_);
}

/**
 * @tc.number   Disconnecting_StateProcess_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_StateProcess_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    auto event = AppExecFwk::InnerEvent::Get(RadioEvent::RADIO_RIL_DEACTIVATE_DATA_CALL);
    bool result = disconnecting->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_CONNECTION_LOST_TIMEOUT_CHECK);
    result = disconnecting->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_RIL_ADAPTER_HOST_DIED);
    result = disconnecting->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_CONNECT);
    result = disconnecting->StateProcess(event);
    EXPECT_EQ(result, true);
    event = AppExecFwk::InnerEvent::Get(0);
    result = disconnecting->StateProcess(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Disconnecting_StateProcess_002
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_StateProcess_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    cellularMachine = nullptr;
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(RadioEvent::RADIO_RIL_DEACTIVATE_DATA_CALL);
    bool result = disconnecting->StateProcess(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   InactiveStateProcess_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, InactiveStateProcess_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto inactive = std::static_pointer_cast<Inactive>(cellularMachine->inActiveState_);
    inactive->stateMachine_ = cellularMachine;
    sptr<ApnHolder> apnHolder;
    int32_t profileId = 0;
    int32_t radioTechnology = 0;
    bool nonTrafficUseOnly = false;
    bool roamingState = false;
    bool userDataRoaming = false;
    std::shared_ptr<DataConnectionParams> dataConnectionParams = std::make_shared<DataConnectionParams>(apnHolder,
        profileId, radioTechnology, nonTrafficUseOnly, roamingState, userDataRoaming);
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, dataConnectionParams);
    bool result = inactive->StateProcess(event);
    EXPECT_EQ(result, true);
}

/**
 * @tc.number   Disconnecting_ProcessConnectionLostTimeout_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessConnectionLostTimeout_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, 0);
    cellularMachine->ProcessConnectionLostTimeout(event);
    disconnecting->StateEnd();
    EXPECT_EQ(disconnecting->isActive_, false);
}

/**
 * @tc.number   Disconnecting_ProcessRilAdapterHostDied_002
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Disconnecting_ProcessRilAdapterHostDied_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto disconnecting = std::static_pointer_cast<Disconnecting>(cellularMachine->disconnectingState_);
    cellularMachine->inActiveState_ = nullptr;
    disconnecting->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, 0);
    disconnecting->ProcessRilAdapterHostDied(event);
    EXPECT_EQ(cellularMachine->IsDisconnectingState(), false);
}

/**
 * @tc.number   Activating_RilActivatePdpContextDone_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilActivatePdpContextDone_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    cellularMachine = nullptr;
    activating->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(0);
    bool result = activating->RilActivatePdpContextDone(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_RilActivatePdpContextDone_002
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilActivatePdpContextDone_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<SetupDataCallResultInfo> setupDataCallResultInfo = std::make_shared<SetupDataCallResultInfo>();
    setupDataCallResultInfo->flag = 2;
    auto event = AppExecFwk::InnerEvent::Get(0, setupDataCallResultInfo);
    bool result = activating->RilActivatePdpContextDone(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_RilActivatePdpContextDone_003
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilActivatePdpContextDone_003, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        EXPECT_NE(machine, nullptr);
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<SetupDataCallResultInfo> setupDataCallResultInfo = std::make_shared<SetupDataCallResultInfo>();
    setupDataCallResultInfo->flag = 1;
    setupDataCallResultInfo->reason = 1;
    auto event = AppExecFwk::InnerEvent::Get(0, setupDataCallResultInfo);
    activating->RilActivatePdpContextDone(event);
}

/**
 * @tc.number   Activating_RilActivatePdpContextDone_004
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilActivatePdpContextDone_004, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        EXPECT_NE(machine, nullptr);
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<SetupDataCallResultInfo> setupDataCallResultInfo = std::make_shared<SetupDataCallResultInfo>();
    setupDataCallResultInfo->flag = 1;
    setupDataCallResultInfo->reason = 0;
    setupDataCallResultInfo->active = 0;
    auto event = AppExecFwk::InnerEvent::Get(0, setupDataCallResultInfo);
    activating->RilActivatePdpContextDone(event);
}

/**
 * @tc.number   Activating_RilActivatePdpContextDone_005
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilActivatePdpContextDone_005, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<SetupDataCallResultInfo> setupDataCallResultInfo = std::make_shared<SetupDataCallResultInfo>();
    setupDataCallResultInfo->flag = 1;
    setupDataCallResultInfo->reason = 0;
    setupDataCallResultInfo->active = 1;
    setupDataCallResultInfo->cid = 99;
    auto event = AppExecFwk::InnerEvent::Get(0, setupDataCallResultInfo);
    bool result = activating->RilActivatePdpContextDone(event);
    EXPECT_EQ(result, true);
}

/**
 * @tc.number   Activating_RilErrorResponse_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 12;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_RilErrorResponse_002
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::ERR_GENERIC_FAILURE;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, true);
}

/**
 * @tc.number   Activating_RilErrorResponse_003
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_003, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::ERR_INVALID_RESPONSE;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, true);
}

/**
 * @tc.number   Activating_RilErrorResponse_004
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_004, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::NONE;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, true);
}

/**
 * @tc.number   Activating_RilErrorResponse_005
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_005, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    cellularMachine = nullptr;
    activating->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(0);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Active_CellularDataStateMachine_001
 * @tc.name     test function branch
 * @tc.desc     Function test
 */
HWTEST_F(CellularStateMachineTest, Active_CellularDataStateMachine_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto active = std::static_pointer_cast<Active>(cellularMachine->activeState_);
    cellularMachine = nullptr;
    active->stateMachine_ = cellularMachine;
    active->StateBegin();
    auto event = AppExecFwk::InnerEvent::Get(0);
    bool result = active->ProcessDisconnectDone(event);
    EXPECT_EQ(result, false);
    result = active->ProcessDisconnectAllDone(event);
    EXPECT_EQ(result, false);
    result = active->ProcessLostConnection(event);
    EXPECT_EQ(result, false);
    result = active->ProcessLinkCapabilityChanged(event);
    EXPECT_EQ(result, false);
    result = active->ProcessDataConnectionRoamOn(event);
    EXPECT_EQ(result, false);
    active->RefreshConnectionBandwidths();
    result = active->ProcessDataConnectionRoamOff(event);
    EXPECT_EQ(result, false);
    active->RefreshTcpBufferSizes();
    result = active->ProcessDataConnectionVoiceCallStartedOrEnded(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_RilErrorResponse_006
 * @tc.name     test rilSetChdataErrCnt_ branch to trigger RestartRadio
 * @tc.desc     Function test - test RestartRadio is called when rilSetChdataErrCnt_ reaches 5 with error = 100
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_006, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    activating->rilSetChdataErrCnt_ = 4;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::ERR_SET_CHDATA_FAIL;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->rilSetChdataErrCnt_, 0);
}
 
/**
 * @tc.number   Activating_RilErrorResponse_007
 * @tc.name     test rilSetChdataErrCnt_ does not trigger RestartRadio when less than 5
 * @tc.desc     Function test - test RestartRadio is not called when rilSetChdataErrCnt_ is less than 5 with error=100
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_007, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    activating->rilSetChdataErrCnt_ = 3;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::ERR_SET_CHDATA_FAIL;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->rilSetChdataErrCnt_, 4);
}
 
/**
 * @tc.number   Activating_RilErrorResponse_008
 * @tc.name     test non-RIL_ERR_SET_CHDATA error goes to else branch
 * @tc.desc     Function test - test non-100 error does not increment rilSetChdataErrCnt_
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_008, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->stateMachine_ = cellularMachine;
    activating->rilSetChdataErrCnt_ = 3;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::ERR_GENERIC_FAILURE;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->rilSetChdataErrCnt_, 3);
}

/**
 * @tc.number   Activating_ProcessDisconnectDone_001
 * @tc.name     test stateMachine null branch
 * @tc.desc     Function test - ProcessDisconnectDone returns false when stateMachine is null
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessDisconnectDone_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    cellularMachine = nullptr;
    activating->stateMachine_ = cellularMachine;
    auto params = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_CHANGE_CONNECTION);
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, std::move(params));
    bool result = activating->ProcessDisconnectDone(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_ProcessDisconnectDone_002
 * @tc.name     test null event branch
 * @tc.desc     Function test - ProcessDisconnectDone returns false when event is null
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessDisconnectDone_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    AppExecFwk::InnerEvent::Pointer event(nullptr, nullptr);
    bool result = activating->ProcessDisconnectDone(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_ProcessDisconnectDone_003
 * @tc.name     test null object branch
 * @tc.desc     Function test - ProcessDisconnectDone returns false when the disconnect params are null
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessDisconnectDone_003, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT);
    bool result = activating->ProcessDisconnectDone(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_ProcessDisconnectDone_004
 * @tc.name     test disconnect deferred while cid unknown
 * @tc.desc     Function test - a teardown during setup is deferred until the cid is known
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessDisconnectDone_004, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    cellularMachine->SetCid(0);
    auto params = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_CHANGE_CONNECTION);
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, std::move(params));
    bool result = activating->ProcessDisconnectDone(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->disconnectPending_, true);
    EXPECT_EQ(activating->pendingApnType_, "default");
    EXPECT_EQ(activating->pendingReason_, DisConnectionReason::REASON_CHANGE_CONNECTION);
}

/**
 * @tc.number   Activating_ProcessDisconnectDone_005
 * @tc.name     test disconnect handled immediately when cid is known
 * @tc.desc     Function test - teardown with a known cid frees the connection and goes disconnecting
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessDisconnectDone_005, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    cellularMachine->SetCid(1);
    auto params = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_NORMAL);
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, std::move(params));
    bool result = activating->ProcessDisconnectDone(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->disconnectPending_, false);
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->disconnectingState_);
}

/**
 * @tc.number   Activating_ProcessDisconnectDone_006
 * @tc.name     test null inactive branch
 * @tc.desc     Function test - ProcessDisconnectDone returns false when the inactive state is null
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessDisconnectDone_006, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    cellularMachine->SetCid(1);
    cellularMachine->inActiveState_ = nullptr;
    auto params = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_NORMAL);
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, std::move(params));
    bool result = activating->ProcessDisconnectDone(event);
    EXPECT_EQ(result, false);
}

/**
 * @tc.number   Activating_StateProcess_002
 * @tc.name     test disconnect events are routed to ProcessDisconnectDone
 * @tc.desc     Function test - MSG_SM_DISCONNECT and MSG_SM_DISCONNECT_ALL defer while setup runs
 */
HWTEST_F(CellularStateMachineTest, Activating_StateProcess_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    cellularMachine->SetCid(0);
    auto params = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_NORMAL);
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT, std::move(params));
    EXPECT_EQ(activating->StateProcess(event), true);
    EXPECT_EQ(activating->disconnectPending_, true);
    auto paramsAll = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_CLEAR_CONNECTION);
    auto eventAll = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_SM_DISCONNECT_ALL, std::move(paramsAll));
    EXPECT_EQ(activating->StateProcess(eventAll), true);
}

/**
 * @tc.number   Activating_HandlePendingDisconnect_001
 * @tc.name     test pending disconnect completes on setup failure
 * @tc.desc     Function test - a pending teardown completes via Inactive when the setup fails
 */
HWTEST_F(CellularStateMachineTest, Activating_HandlePendingDisconnect_001, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    cellularMachine->SetCid(0);
    auto params = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_CHANGE_CONNECTION);
    auto disconnectEvent = AppExecFwk::InnerEvent::Get(
        CellularDataEventCode::MSG_SM_DISCONNECT, std::move(params));
    EXPECT_EQ(activating->ProcessDisconnectDone(disconnectEvent), true);
    std::shared_ptr<SetupDataCallResultInfo> resultInfo = std::make_shared<SetupDataCallResultInfo>();
    resultInfo->flag = 1;
    resultInfo->reason = 1;
    resultInfo->active = 0;
    resultInfo->cid = 1;
    auto event = AppExecFwk::InnerEvent::Get(0, resultInfo);
    bool result = activating->RilActivatePdpContextDone(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->disconnectPending_, false);
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->inActiveState_);
}

/**
 * @tc.number   Activating_HandlePendingDisconnect_002
 * @tc.name     test pending disconnect deactivates on setup success
 * @tc.desc     Function test - a pending teardown deactivates the real cid when the setup succeeds
 */
HWTEST_F(CellularStateMachineTest, Activating_HandlePendingDisconnect_002, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    cellularMachine->SetCid(0);
    auto params = std::make_unique<DataDisconnectParams>("default", DisConnectionReason::REASON_CHANGE_CONNECTION);
    auto disconnectEvent = AppExecFwk::InnerEvent::Get(
        CellularDataEventCode::MSG_SM_DISCONNECT, std::move(params));
    EXPECT_EQ(activating->ProcessDisconnectDone(disconnectEvent), true);
    std::shared_ptr<SetupDataCallResultInfo> resultInfo = std::make_shared<SetupDataCallResultInfo>();
    resultInfo->flag = 1;
    resultInfo->reason = 0;
    resultInfo->active = 1;
    resultInfo->cid = 1;
    auto event = AppExecFwk::InnerEvent::Get(0, resultInfo);
    bool result = activating->RilActivatePdpContextDone(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->disconnectPending_, false);
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->disconnectingState_);
}

/**
 * @tc.number   Activating_RilErrorResponse_009
 * @tc.name     test error response while disconnect pending
 * @tc.desc     Function test - a setup error completes the pending teardown instead of retrying
 */
HWTEST_F(CellularStateMachineTest, Activating_RilErrorResponse_009, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->disconnectPending_ = true;
    activating->pendingReason_ = DisConnectionReason::REASON_CHANGE_CONNECTION;
    std::shared_ptr<RadioResponseInfo> radioResponseInfo = std::make_shared<RadioResponseInfo>();
    radioResponseInfo->flag = 1;
    radioResponseInfo->error = ErrType::NONE;
    auto event = AppExecFwk::InnerEvent::Get(0, radioResponseInfo);
    bool result = activating->RilErrorResponse(event);
    EXPECT_EQ(result, true);
    EXPECT_EQ(activating->disconnectPending_, false);
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->inActiveState_);
}

/**
 * @tc.number   Activating_ProcessConnectTimeout_004
 * @tc.name     test connect timeout while disconnect pending
 * @tc.desc     Function test - an activation timeout clears the pending flag and goes inactive
 */
HWTEST_F(CellularStateMachineTest, Activating_ProcessConnectTimeout_004, Function | MediumTest | Level1)
{
    if (cellularMachine == nullptr) {
        std::shared_ptr<CellularMachineTest> machine = std::make_shared<CellularMachineTest>();
        cellularMachine = machine->CreateCellularDataConnect(0);
        cellularMachine->Init();
    }
    auto activating = std::static_pointer_cast<Activating>(cellularMachine->activatingState_);
    activating->stateMachine_ = cellularMachine;
    TestAsyncUtils::DrainTelEventHandler(cellularMachine->stateMachineEventHandler_.get());
    cellularMachine->connectId_ = 1;
    activating->disconnectPending_ = true;
    activating->pendingReason_ = DisConnectionReason::REASON_CHANGE_CONNECTION;
    auto event = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_CONNECT_TIMEOUT_CHECK, 1);
    activating->ProcessConnectTimeout(event);
    EXPECT_EQ(activating->disconnectPending_, false);
    EXPECT_EQ(cellularMachine->stateMachineEventHandler_->destState_, cellularMachine->inActiveState_);
}

} // namespace Telephony
} // namespace OHOS