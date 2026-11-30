/*
 * cppreference MCP server
 *
 * Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>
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

#ifndef CPPREFERENCE_PROTOCOL_RESPONSE_HPP
#define CPPREFERENCE_PROTOCOL_RESPONSE_HPP

import cppreference.protocol;

#include <nlohmann/json.hpp>

namespace cppreference::server
{
    // A JSON-RPC response together with the era it was served under, so the
    // transport can pick the right HTTP status. The era travels with the body
    // because the same error code means a different status in each era.
    struct ProtocolResponse
    {
        nlohmann::json body;
        Era era = Era::Modern;
    };
} // namespace cppreference::server

#endif // CPPREFERENCE_PROTOCOL_RESPONSE_HPP
