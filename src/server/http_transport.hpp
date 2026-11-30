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

#ifndef CPPREFERENCE_HTTP_TRANSPORT_HPP
#define CPPREFERENCE_HTTP_TRANSPORT_HPP

#include <httplib.h>

#include "protocol.hpp"

namespace cppreference::server
{
    // Serves one JSON-RPC request over HTTP. Header-level admission (method,
    // Accept, Content-Type, body framing) is enforced by the server's
    // pre-routing handler; this function assumes those checks passed. It is a
    // free function so the status/era wiring can be tested without a socket.
    void handle_http_request(const Protocol& protocol, const httplib::Request& req,
                             httplib::Response& res);
} // namespace cppreference::server

#endif // CPPREFERENCE_HTTP_TRANSPORT_HPP
