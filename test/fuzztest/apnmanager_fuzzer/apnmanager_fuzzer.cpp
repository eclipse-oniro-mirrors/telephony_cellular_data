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

#include "apnmanager_fuzzer.h"

#include <cstddef>
#include <cstdint>
#include <fuzzer/FuzzedDataProvider.h>

#define private public
#include "adddatatoken_fuzzer.h"
#include "apn_manager.h"

using namespace OHOS::Telephony;

namespace OHOS {
namespace {
constexpr int32_t SLOT_NUM_MAX = 3;
constexpr int32_t APN_ID_MAX = 10;
constexpr int32_t APN_STRING_LENGTH = 32;

void FindApnIdByApnNameFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    std::string apnName = fdp.ConsumeRandomLengthString(APN_STRING_LENGTH);
    ApnManager::FindApnIdByApnName(apnName);
}

void FindApnNameByApnIdFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    int32_t apnId = fdp.ConsumeIntegralInRange<int32_t>(0, APN_ID_MAX);
    ApnManager::FindApnNameByApnId(apnId);
}

void FindApnIdByCapabilityFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    uint64_t capability = fdp.ConsumeIntegral<uint64_t>();
    ApnManager::FindApnIdByCapability(capability);
}

void FindBestCapabilityFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    uint64_t capability = fdp.ConsumeIntegral<uint64_t>();
    ApnManager::FindBestCapability(capability);
}

void FindApnTypeByApnNameFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    std::string apnName = fdp.ConsumeRandomLengthString(APN_STRING_LENGTH);
    ApnManager::FindApnTypeByApnName(apnName);
}

void FindCapabilityByApnIdFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    int32_t apnId = fdp.ConsumeIntegralInRange<int32_t>(0, APN_ID_MAX);
    ApnManager::FindCapabilityByApnId(apnId);
}

void ApnManagerInstanceFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider fdp(data, size);
    int32_t slotId = fdp.ConsumeIntegralInRange<int32_t>(0, SLOT_NUM_MAX);
    std::string apnType = fdp.ConsumeRandomLengthString(APN_STRING_LENGTH);

    sptr<ApnManager> apnManager = new (std::nothrow) ApnManager();
    if (apnManager == nullptr) {
        return;
    }
    apnManager->InitApnHolders();
    apnManager->GetApnHolder(apnType);
    apnManager->GetAllApnHolder();
    apnManager->GetSortApnHolder();
    apnManager->HasAnyConnectedState();
    apnManager->GetOverallApnState();
    apnManager->GetOverallDefaultApnState();
    apnManager->GetRilAttachApn();
    apnManager->IsPreferredApnUserEdited();
    apnManager->ClearAllApnBad();

    int32_t apnId = fdp.ConsumeIntegralInRange<int32_t>(0, APN_ID_MAX);
    std::string errMsg;
    apnManager->FindApnHolderById(apnId);
    apnManager->GetApnItemById(apnId);
    apnManager->FilterMatchedApns(apnType, slotId);
    apnManager->CreateAllApnItemByDatabase(slotId, errMsg);
    apnManager->ResetApns(slotId);
}

void DoSomethingInterestingWithMyAPI(const uint8_t *data, size_t size)
{
    if (data == nullptr || size == 0) {
        return;
    }
    FindApnIdByApnNameFuzzTest(data, size);
    FindApnNameByApnIdFuzzTest(data, size);
    FindApnIdByCapabilityFuzzTest(data, size);
    FindBestCapabilityFuzzTest(data, size);
    FindApnTypeByApnNameFuzzTest(data, size);
    FindCapabilityByApnIdFuzzTest(data, size);
    ApnManagerInstanceFuzzTest(data, size);
}
} // namespace
} // namespace OHOS

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    OHOS::AddDataTokenFuzzer token;
    OHOS::DoSomethingInterestingWithMyAPI(data, size);
    return 0;
}