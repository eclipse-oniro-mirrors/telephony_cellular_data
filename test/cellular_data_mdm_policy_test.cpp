/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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

#include <string>

#include "cellular_data_constant.h"
#include "cellular_data_event_code.h"
#include "cellular_data_handler.h"
#include "core_manager_inner.h"
#include "gtest/gtest.h"
#include "mock/mock_network_search.h"
#include "mock/mock_sim_manager.h"
#include "parameters.h"
#include "telephony_ext_wrapper.h"
#include "utils/cellular_data_utils.h"
#include "utils/test_async_utils.h"

namespace OHOS {
namespace Telephony {
using namespace testing::ext;
using ::testing::_;
using ::testing::AtLeast;
using ::testing::DoAll;
using ::testing::Return;
using ::testing::SetArgReferee;

namespace {
const char *MDM_TEST_POLICY_PROP = "persist.edm.switch_datacard_disable";

std::string GetMdmPolicyProp()
{
    return system::GetParameter(MDM_TEST_POLICY_PROP, "false");
}

void SetMdmPolicyProp(const std::string &value)
{
    system::SetParameter(MDM_TEST_POLICY_PROP, value);
}

void TestVSimSlotIdHook(int32_t &slotId)
{
    slotId = 0; // 与被测 handler 的 slotId_ 一致，制造 VSIM 命中
}
} // namespace

class CellularDataMdmPolicyTest : public testing::Test {
public:
    CellularDataMdmPolicyTest() = default;
    ~CellularDataMdmPolicyTest() = default;
    static void TearDownTestCase()
    {
        UnmockManager();
    }

    void InitMockManager()
    {
        mockSimManager = new MockSimManager();
        std::shared_ptr<MockSimManager> mockSimManagerPtr(mockSimManager);
        CoreManagerInner::GetInstance().simManager_ = mockSimManagerPtr;

        mockNetworkSearchManager = new MockNetworkSearchManager();
        std::shared_ptr<MockNetworkSearchManager> mockNetworkSearchManagerPtr(mockNetworkSearchManager);
        CoreManagerInner::GetInstance().networkSearchManager_ = mockNetworkSearchManagerPtr;
    }

    static void UnmockManager()
    {
        if (CoreManagerInner::GetInstance().simManager_ != nullptr) {
            CoreManagerInner::GetInstance().simManager_ = nullptr;
            std::cout << "CellularDataMdmPolicyTest set simManager_ nullptr" << std::endl;
        }
        if (CoreManagerInner::GetInstance().networkSearchManager_ != nullptr) {
            CoreManagerInner::GetInstance().networkSearchManager_ = nullptr;
            std::cout << "CellularDataMdmPolicyTest set networkSearchManager_ nullptr" << std::endl;
        }
    }

    void InitCellularDataHandler()
    {
        cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
        cellularDataHandler_->Init();
    }

    std::shared_ptr<CellularDataHandler> cellularDataHandler_;
    MockSimManager *mockSimManager = nullptr;
    MockNetworkSearchManager *mockNetworkSearchManager = nullptr;
};

/**
 * @tc.number   MdmForbiddenApnType_001
 * @tc.name     test IsMdmForbiddenApnType for all apn types
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, MdmForbiddenApnType_001, Function | MediumTest | Level3)
{
    EXPECT_TRUE(CellularDataUtils::IsMdmForbiddenApnType(DATA_CONTEXT_ROLE_DEFAULT));
    EXPECT_TRUE(CellularDataUtils::IsMdmForbiddenApnType(DATA_CONTEXT_ROLE_INTERNAL_DEFAULT));
    EXPECT_TRUE(CellularDataUtils::IsMdmForbiddenApnType(DATA_CONTEXT_ROLE_MMS));
    EXPECT_FALSE(CellularDataUtils::IsMdmForbiddenApnType("dun"));
    EXPECT_FALSE(CellularDataUtils::IsMdmForbiddenApnType("bip"));
    EXPECT_FALSE(CellularDataUtils::IsMdmForbiddenApnType("ia"));
    EXPECT_FALSE(CellularDataUtils::IsMdmForbiddenApnType("supl"));
    EXPECT_FALSE(CellularDataUtils::IsMdmForbiddenApnType(""));
}

/**
 * @tc.number   MdmDualCardForbidden_001
 * @tc.name     test IsMdmDualCardForbidden with different prop values
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, MdmDualCardForbidden_001, Function | MediumTest | Level3)
{
    std::string origPolicy = GetMdmPolicyProp();
    SetMdmPolicyProp("true");
    EXPECT_TRUE(CellularDataUtils::IsMdmDualCardForbidden());
    SetMdmPolicyProp("false");
    EXPECT_FALSE(CellularDataUtils::IsMdmDualCardForbidden());
    SetMdmPolicyProp("unknown");
    EXPECT_FALSE(CellularDataUtils::IsMdmDualCardForbidden());
    SetMdmPolicyProp(origPolicy);
}

/**
 * @tc.number   MdmAnchorSlotId_001
 * @tc.name     test GetMdmAnchorSlotId primary slot and fallback
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, MdmAnchorSlotId_001, Function | MediumTest | Level3)
{
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillOnce(DoAll(SetArgReferee<0>(1), Return(0)));
    EXPECT_EQ(CellularDataUtils::GetMdmAnchorSlotId(), 1);
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillOnce(Return(TELEPHONY_ERR_SLOTID_INVALID));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillOnce(Return(2));
    EXPECT_EQ(CellularDataUtils::GetMdmAnchorSlotId(), 2);
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillOnce(DoAll(SetArgReferee<0>(-1), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillOnce(Return(2));
    EXPECT_EQ(CellularDataUtils::GetMdmAnchorSlotId(), 2);
    UnmockManager();
}

/**
 * @tc.number   MdmForbiddenApnOnNonAnchorCard_001
 * @tc.name     test IsMdmForbiddenApnOnNonAnchorCard policy/anchor/type branches
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, MdmForbiddenApnOnNonAnchorCard_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(1), Return(0)));
    std::string origPolicy = GetMdmPolicyProp();
    SetMdmPolicyProp("false");
    EXPECT_FALSE(cellularDataHandler_->IsMdmForbiddenApnOnNonAnchorCard(DATA_CONTEXT_ROLE_DEFAULT));
    SetMdmPolicyProp("true");
    EXPECT_FALSE(cellularDataHandler_->IsMdmForbiddenApnOnNonAnchorCard("ia"));
    EXPECT_FALSE(cellularDataHandler_->IsMdmForbiddenApnOnNonAnchorCard(""));
    EXPECT_TRUE(cellularDataHandler_->IsMdmForbiddenApnOnNonAnchorCard(DATA_CONTEXT_ROLE_DEFAULT));
    EXPECT_TRUE(cellularDataHandler_->IsMdmForbiddenApnOnNonAnchorCard(DATA_CONTEXT_ROLE_INTERNAL_DEFAULT));
    EXPECT_TRUE(cellularDataHandler_->IsMdmForbiddenApnOnNonAnchorCard(DATA_CONTEXT_ROLE_MMS));
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(0), Return(0)));
    EXPECT_FALSE(cellularDataHandler_->IsMdmForbiddenApnOnNonAnchorCard(DATA_CONTEXT_ROLE_DEFAULT));
    SetMdmPolicyProp(origPolicy);
    UnmockManager();
}

/**
 * @tc.number   HandleMdmPolicyChanged_001
 * @tc.name     test HandleMdmPolicyChanged null event and anchor card no-drift
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, HandleMdmPolicyChanged_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(0), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(0));
    EXPECT_CALL(*mockSimManager, SetDefaultCellularDataSlotId(_)).Times(0);
    AppExecFwk::InnerEvent::Pointer nullEvent(nullptr, nullptr);
    cellularDataHandler_->HandleMdmPolicyChanged(nullEvent);
    auto forbidEvent = AppExecFwk::InnerEvent::Get(0, MDM_POLICY_FORBIDDEN);
    cellularDataHandler_->HandleMdmPolicyChanged(forbidEvent);
    auto releaseEvent = AppExecFwk::InnerEvent::Get(0, MDM_POLICY_RELEASED);
    cellularDataHandler_->HandleMdmPolicyChanged(releaseEvent);
    UnmockManager();
}

/**
 * @tc.number   HandleMdmPolicyChanged_RevertToAnchor_001
 * @tc.name     test HandleMdmPolicyChanged reverts default slot to anchor card
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, HandleMdmPolicyChanged_RevertToAnchor_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(0), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(1));
    EXPECT_CALL(*mockSimManager, HasSimCard(_, _)).WillRepeatedly(DoAll(SetArgReferee<1>(true), Return(0)));
    EXPECT_CALL(*mockSimManager, SetDefaultCellularDataSlotId(0)).Times(1).WillOnce(Return(0));
    auto forbidEvent = AppExecFwk::InnerEvent::Get(0, MDM_POLICY_FORBIDDEN);
    cellularDataHandler_->HandleMdmPolicyChanged(forbidEvent);
    UnmockManager();
}

/**
 * @tc.number   HandleMdmPolicyChanged_RevertSkipNoSim_001
 * @tc.name     test HandleMdmPolicyChanged skips revert when anchor card absent
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, HandleMdmPolicyChanged_RevertSkipNoSim_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(0), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(1));
    EXPECT_CALL(*mockSimManager, HasSimCard(_, _)).WillRepeatedly(DoAll(SetArgReferee<1>(false), Return(0)));
    EXPECT_CALL(*mockSimManager, SetDefaultCellularDataSlotId(_)).Times(0);
    auto forbidEvent = AppExecFwk::InnerEvent::Get(0, MDM_POLICY_FORBIDDEN);
    cellularDataHandler_->HandleMdmPolicyChanged(forbidEvent);
    UnmockManager();
}

/**
 * @tc.number   HandleMdmPolicyChanged_VSimEarlyReturn_001
 * @tc.name     test HandleMdmPolicyChanged returns early for VSIM slot
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, HandleMdmPolicyChanged_VSimEarlyReturn_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(1), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(1));
    EXPECT_CALL(*mockSimManager, SetDefaultCellularDataSlotId(_)).Times(0);
    auto origHook = TELEPHONY_EXT_WRAPPER.getVSimSlotId_;
    TELEPHONY_EXT_WRAPPER.getVSimSlotId_ = TestVSimSlotIdHook;
    auto forbidEvent = AppExecFwk::InnerEvent::Get(0, MDM_POLICY_FORBIDDEN);
    cellularDataHandler_->HandleMdmPolicyChanged(forbidEvent);
    TELEPHONY_EXT_WRAPPER.getVSimSlotId_ = origHook;
    UnmockManager();
}

/**
 * @tc.number   HandleMdmPolicyChanged_NonAnchorCard_001
 * @tc.name     test HandleMdmPolicyChanged clear/establish with null apnManager
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, HandleMdmPolicyChanged_NonAnchorCard_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(1), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(1));
    EXPECT_CALL(*mockSimManager, SetDefaultCellularDataSlotId(_)).Times(0);
    auto forbidEvent = AppExecFwk::InnerEvent::Get(0, MDM_POLICY_FORBIDDEN);
    cellularDataHandler_->HandleMdmPolicyChanged(forbidEvent);
    auto releaseEvent = AppExecFwk::InnerEvent::Get(0, MDM_POLICY_RELEASED);
    cellularDataHandler_->HandleMdmPolicyChanged(releaseEvent);
    UnmockManager();
}

/**
 * @tc.number   OnMdmPolicyChanged_001
 * @tc.name     test OnMdmPolicyChanged static callback with null and valid args
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, OnMdmPolicyChanged_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(0), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(0));
    MdmPolicyWatchContext watchContext;
    watchContext.handler_ = cellularDataHandler_;
    CellularDataHandler::OnMdmPolicyChanged(nullptr, "true", &watchContext);
    CellularDataHandler::OnMdmPolicyChanged(MDM_TEST_POLICY_PROP, nullptr, &watchContext);
    CellularDataHandler::OnMdmPolicyChanged(MDM_TEST_POLICY_PROP, "true", nullptr);
    CellularDataHandler::OnMdmPolicyChanged(MDM_TEST_POLICY_PROP, "true", &watchContext);
    CellularDataHandler::OnMdmPolicyChanged(MDM_TEST_POLICY_PROP, "false", &watchContext);
    // 覆盖 handler 生命周期已结束后的残留回调（DT 崩溃场景）：lock 失败应静默返回，不崩溃
    watchContext.handler_.reset();
    CellularDataHandler::OnMdmPolicyChanged(MDM_TEST_POLICY_PROP, "true", &watchContext);
    UnmockManager();
}

/**
 * @tc.number   ProcessEvent_MdmIntercept_001
 * @tc.name     test ProcessEvent intercepts and dispatches MDM policy event
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, ProcessEvent_MdmIntercept_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(0), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(1));
    EXPECT_CALL(*mockSimManager, HasSimCard(_, _)).WillRepeatedly(DoAll(SetArgReferee<1>(true), Return(0)));
    EXPECT_CALL(*mockSimManager, SetDefaultCellularDataSlotId(0)).Times(1).WillOnce(Return(0));
    AppExecFwk::InnerEvent::Pointer nullEvent(nullptr, nullptr);
    cellularDataHandler_->ProcessEvent(nullEvent);
    auto mdmEvent = AppExecFwk::InnerEvent::Get(CellularDataEventCode::MSG_MDM_DUAL_CARD_POLICY_CHANGED, MDM_POLICY_FORBIDDEN);
    cellularDataHandler_->ProcessEvent(mdmEvent);
    UnmockManager();
}

/**
 * @tc.number   InitMdmPolicyWatcher_001
 * @tc.name     test InitMdmPolicyWatcher registers watcher and re-checks policy
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, InitMdmPolicyWatcher_001, Function | MediumTest | Level3)
{
    std::string origPolicy = GetMdmPolicyProp();
    SetMdmPolicyProp("true");
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(0), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(0));
    InitCellularDataHandler();
    EXPECT_GE(cellularDataHandler_->mdmPolicyWatchFd_, 0);
    // 显式注销后再改参数：本 handler 不应再收到回调（生命周期出口，防析构竞态 SIGABRT）
    cellularDataHandler_->UninitMdmPolicyWatcher();
    EXPECT_LT(cellularDataHandler_->mdmPolicyWatchFd_, 0);
    SetMdmPolicyProp(origPolicy);
    UnmockManager();
}

/**
 * @tc.number   CheckCellularDataSlotId_MdmGate_001
 * @tc.name     test CheckCellularDataSlotId MDM gate on non-anchor card
 * @tc.desc     Function test
 */
HWTEST_F(CellularDataMdmPolicyTest, CheckCellularDataSlotId_MdmGate_001, Function | MediumTest | Level3)
{
    cellularDataHandler_ = TestAsyncUtils::MakeDrainedHandler(0);
    InitMockManager();
    EXPECT_CALL(*mockSimManager, GetPrimarySlotId(_)).WillRepeatedly(DoAll(SetArgReferee<0>(1), Return(0)));
    EXPECT_CALL(*mockSimManager, GetDefaultCellularDataSlotId()).WillRepeatedly(Return(0));
    std::string origPolicy = GetMdmPolicyProp();
    SetMdmPolicyProp("true");
    sptr<ApnHolder> nullApn;
    EXPECT_FALSE(cellularDataHandler_->CheckCellularDataSlotId(nullApn));
    sptr<ApnHolder> defaultApn = new ApnHolder(DATA_CONTEXT_ROLE_DEFAULT, 0);
    EXPECT_FALSE(cellularDataHandler_->CheckCellularDataSlotId(defaultApn));
    sptr<ApnHolder> iaApn = new ApnHolder("ia", 0);
    EXPECT_TRUE(cellularDataHandler_->CheckCellularDataSlotId(iaApn));
    SetMdmPolicyProp("false");
    EXPECT_TRUE(cellularDataHandler_->CheckCellularDataSlotId(defaultApn));
    SetMdmPolicyProp(origPolicy);
    UnmockManager();
}
} // namespace Telephony
} // namespace OHOS
