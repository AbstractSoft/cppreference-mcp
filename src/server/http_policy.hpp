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

#ifndef CPPREFERENCE_HTTP_POLICY_HPP
#define CPPREFERENCE_HTTP_POLICY_HPP

// RequestHeaders is the module's. The rules below stay free functions in a header:
// they are the seam's admission layer, and they take the facts by view rather than
// by a httplib type, which is what lets the same checks run in the pre-routing
// handler and in the unit tests.
import cppreference.protocol;

#include <cstddef>
#include <string_view>

#include "http_verdict.hpp"

// Transport-level admission rules for the JSON-RPC endpoint. These are
// deliberately free functions with no httplib dependency: the same rules run
// in the server's pre-routing handler (before the body is read) and in the
// unit tests.
namespace cppreference::server::http_policy
{
    namespace detail
    {
        inline char ascii_lower(const char chr)
        {
            return (chr >= 'A' && chr <= 'Z') ? static_cast<char>(chr - 'A' + 'a') : chr;
        }

        inline bool contains_case_insensitive(const std::string_view haystack, const std::string_view needle)
        {
            if (needle.empty() || needle.size() > haystack.size())
            {
                return false;
            }

            for (std::size_t offset = 0; offset + needle.size() <= haystack.size(); ++offset)
            {
                std::size_t matched = 0;
                while (matched < needle.size() &&
                    ascii_lower(haystack[offset + matched]) == ascii_lower(needle[matched]))
                {
                    ++matched;
                }

                if (matched == needle.size())
                {
                    return true;
                }
            }
            return false;
        }
    } // namespace detail

    // Streamable HTTP asks clients to accept both encodings. A client that
    // sends */* is deferring the choice to the server and is accepted too;
    // requiring the explicit pair would reject otherwise usable clients.
    inline bool accepts_response_types(std::string_view accept)
    {
        if (accept.find("*/*") != std::string_view::npos)
        {
            return true;
        }

        return accept.find("application/json") != std::string_view::npos &&
            accept.find("text/event-stream") != std::string_view::npos;
    }

    inline Verdict check_request(const RequestHeaders& headers)
    {
        if (headers.method != "POST")
        {
            return Verdict{
                .accepted = false, .status = status_method_not_allowed, .jsonrpc_code = invalid_request,
                .message = "Method Not Allowed: the JSON-RPC endpoint accepts POST only"
            };
        }

        if (!accepts_response_types(headers.accept))
        {
            return Verdict{
                .accepted = false, .status = status_not_acceptable, .jsonrpc_code = invalid_request,
                .message = "Not Acceptable: send Accept: application/json, text/event-stream"
            };
        }

        if (headers.content_type.find("application/json") == std::string_view::npos)
        {
            return Verdict{
                .accepted = false, .status = status_bad_request, .jsonrpc_code = invalid_request,
                .message = "Content-Type must be application/json"
            };
        }

        // cpp-httplib only applies payload_max_length to Content-Length
        // bodies. Chunked and length-less bodies are read unbounded, so they
        // are rejected here, before any of the body is buffered.
        if (detail::contains_case_insensitive(headers.transfer_encoding, "chunked"))
        {
            return Verdict{
                .accepted = false, .status = status_length_required, .jsonrpc_code = invalid_request,
                .message = "Length Required: chunked transfer encoding is not supported; send Content-Length"
            };
        }

        if (!headers.has_content_length)
        {
            return Verdict{
                .accepted = false, .status = status_length_required, .jsonrpc_code = invalid_request,
                .message = "Length Required: a Content-Length header is required"
            };
        }

        if (headers.content_length > headers.max_body_bytes)
        {
            return Verdict{
                .accepted = false, .status = status_payload_too_large, .jsonrpc_code = invalid_request,
                .message = "Payload Too Large: request body exceeds the 1 MiB limit"
            };
        }

        return Verdict{};
    }
} // namespace cppreference::server::http_policy

#endif // CPPREFERENCE_HTTP_POLICY_HPP
