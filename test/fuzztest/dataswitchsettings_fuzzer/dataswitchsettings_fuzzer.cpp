/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#include "dataswitchsettings_fuzzer.h"

#include <cstddef>
#include <cstdint>
#include <fuzzer/FuzzedDataProvider.h>

#define private public
#include "adddatatoken_fuzzer.h"
#include "data_switch_settings.h"

using namespace OHOS::Telephony;

namespace OHOS {
namespace {
constexpr int32_t SLOT_NUM_MAX = 3;
constexpr int32_t SIM_DETECTED_MAX = 2;

void DataSwitchSettingsFuzzTest(const uint8_t *data, size_t size)
{
    if (data == nullptr || size == 0) {
        return;
    }
    FuzzedDataProvider fdp(data, size);
    int32_t slotId = fdp.ConsumeIntegralInRange<int32_t>(0, SLOT_NUM_MAX);
    bool enable = fdp.ConsumeBool();
    int32_t simDetected = fdp.ConsumeIntegralInRange<int32_t>(0, SIM_DETECTED_MAX);

    std::shared_ptr<DataSwitchSettings> settings = std::make_shared<DataSwitchSettings>(slotId);
    settings->LoadSwitchValue();
    settings->IsUserDataOn();
    settings->IsUserDataRoamingOn();
    settings->IsAllowActiveData();
    settings->IsInternalDataOn();
    settings->IsPolicyDataOn();
    settings->IsCarrierDataOn();
    settings->SetUserDataOn(enable);
    settings->SetUserDataRoamingOn(enable);
    settings->SetInternalDataOn(enable);
    settings->SetPolicyDataOn(enable);
    settings->SetCarrierDataOn(enable);
    settings->SetIntelliSwitchOn(enable);
    settings->SetAnySimDetected(simDetected);
    settings->UpdateUserDataRoamingOn(enable);

    bool dataEnabled = false;
    bool dataRoamingEnabled = false;
    bool switchEnabled = false;
    settings->QueryUserDataStatus(dataEnabled);
    settings->QueryUserDataRoamingStatus(dataRoamingEnabled);
    settings->QueryIntelligenceSwitchStatus(switchEnabled);
    settings->QueryAnySimDetectedStatus(simDetected);
    settings->GetLastQryRet();
}

void DoSomethingInterestingWithMyAPI(const uint8_t *data, size_t size)
{
    if (data == nullptr || size == 0) {
        return;
    }
    DataSwitchSettingsFuzzTest(data, size);
}
} // namespace
} // namespace OHOS

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    OHOS::AddDataTokenFuzzer token;
    OHOS::DoSomethingInterestingWithMyAPI(data, size);
    return 0;
}