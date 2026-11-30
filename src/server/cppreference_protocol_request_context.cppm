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

#include <string>

export module cppreference.protocol:request_context;

namespace cppreference::server
{
    // Transport-level information needed to validate a 2026-07-28 request: the
    // streamable-HTTP headers that must mirror the body, and whether there is an
    // HTTP layer at all. Empty strings mean "not supplied", which is why they are
    // std::string rather than std::string_view -- the values outlive the call that
    // read them off the request.
    export struct RequestContext
    {
        bool http = false;
        std::string protocol_version;
        std::string method;
        std::string name;
    };
} // namespace cppreference::server
