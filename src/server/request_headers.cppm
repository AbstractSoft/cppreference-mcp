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

module;

#include <cstdint>
#include <string_view>

export module cppreference.protocol:request_headers;

namespace cppreference::server::http_policy
{
    // The request facts the admission rules need, copied out of whatever HTTP
    // library is in front of them. Views only: the caller owns the storage for the
    // duration of the check.
    //
    // "Copied out of whatever HTTP library" is the whole reason this type is in the
    // module rather than behind it: the transport rules are written against these
    // seven facts, not against httplib::Request, so the checks are testable with no
    // HTTP library in sight and the boundary stays in one struct.
    export struct RequestHeaders
    {
        std::string_view method;
        std::string_view accept;
        std::string_view content_type;
        std::string_view transfer_encoding;
        bool has_content_length = false;
        std::uint64_t content_length = 0;
        std::uint64_t max_body_bytes = 0;
    };
} // namespace cppreference::server::http_policy
