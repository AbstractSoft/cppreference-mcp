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

#ifndef CPPREFERENCE_HTTP_VERDICT_HPP
#define CPPREFERENCE_HTTP_VERDICT_HPP

#include <nlohmann/json.hpp>
#include <string>

namespace cppreference::server::http_policy
{
    // Statuses a transport-level rejection can carry.
    inline constexpr int status_ok = 200;
    inline constexpr int status_bad_request = 400;
    inline constexpr int status_method_not_allowed = 405;
    inline constexpr int status_not_acceptable = 406;
    inline constexpr int status_length_required = 411;
    inline constexpr int status_payload_too_large = 413;

    // JSON-RPC code used for transport rejections. The body still has to be a
    // JSON-RPC error object: a client that gets a bare text body cannot tell the
    // failure apart from a proxy error.
    inline constexpr int invalid_request = -32600;

    // The outcome of the transport admission rules: admitted or refused, and if
    // refused, with which status, which JSON-RPC code, and what the client is
    // told. Carries no HTTP dependency, so the same verdict can be produced by a
    // unit test and by the server's pre-routing handler.
    struct Verdict
    {
        bool accepted = true;
        int status = status_ok;
        int jsonrpc_code = 0;
        std::string message;

        explicit operator bool() const noexcept
        {
            return accepted;
        }

        // A rejection has to reach the client as a JSON-RPC error object. There is
        // no request id to echo at this point -- the body was never parsed -- so id
        // is null, which is what JSON-RPC prescribes for a failed parse.
        nlohmann::json body() const
        {
            return nlohmann::json{
                {"jsonrpc", "2.0"},
                {"id", nullptr},
                {"error", nlohmann::json{{"code", jsonrpc_code}, {"message", message}}}
            };
        }
    };
} // namespace cppreference::server::http_policy

#endif // CPPREFERENCE_HTTP_VERDICT_HPP
