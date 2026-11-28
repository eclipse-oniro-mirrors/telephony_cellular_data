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

#ifndef CELLULAR_DATA_UTILS_H
#define CELLULAR_DATA_UTILS_H

#include "parameter.h"

#include "cellular_data_state_machine.h"

namespace OHOS {
namespace Telephony {
class CellularDataUtils {
public:
    static std::vector<AddressInfo> ParseIpAddr(const std::string &address);
    static std::vector<AddressInfo> ParseNormalIpAddr(const std::string &address);
    static std::vector<RouteInfo> ParseRoute(const std::string &address);
    static std::vector<std::string> Split(const std::string &input, const std::string &flag);
    static int32_t GetPrefixLen(const std::string &netmask, const std::string& flag);
    static int32_t GetPrefixLen(const std::vector<std::string> &netmask, const size_t start);
    static int GetDefaultMobileMtuConfig();
    static bool GetDefaultPreferApnConfig();
    static bool GetDefaultMultipleConnectionsConfig();
    static std::string ConvertRadioTechToRadioName(const int32_t radioTech);
    static bool ConvertStrToInt(const std::string& str, int32_t& value);
    static bool IsTstsModeEnabled();
    static int32_t GetDsdsModeForSlots(int32_t slotId1, int32_t slotId2, int32_t dsdsModeValue);
    static bool IsMdmDualCardForbidden();
    static bool IsMdmForbiddenApnType(const std::string &apnType);
    static int32_t GetMdmAnchorSlotId();

private:
    CellularDataUtils() = default;
    ~CellularDataUtils() = default;
    static bool ConvertStrToUint(const std::string& str, uint8_t& value);
};
} // namespace Telephony
} // namespace OHOS
#endif // CELLULAR_DATA_UTILS_H
