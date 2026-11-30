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

#ifndef CPPREFERENCE_PROTOCOL_HPP
#define CPPREFERENCE_PROTOCOL_HPP

// Era and RequestContext are the module's; the dispatcher that reads them is the
// seam that still speaks JSON, so this header imports rather than includes them.
import cppreference.protocol;

#include <array>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

#include "protocol_response.hpp"

namespace cppreference::server
{
    // Modern MCP revision implemented by this server (stateless, per-request
    // metadata).
    inline constexpr const char* mcp_protocol_version = "2026-07-28";

    // Legacy revisions accepted through the initialize handshake, newest
    // first. The legacy era is negotiated by answering initialize with a
    // version the server speaks, not by rejecting the request.
    inline constexpr std::array<const char*, 3> legacy_protocol_versions = {
        "2025-11-25",
        "2025-06-18",
        "2025-03-26"
    };

    inline constexpr const char* meta_protocol_version =
        "io.modelcontextprotocol/protocolVersion";
    inline constexpr const char* meta_client_info =
        "io.modelcontextprotocol/clientInfo";
    inline constexpr const char* meta_client_capabilities =
        "io.modelcontextprotocol/clientCapabilities";
    inline constexpr const char* meta_server_info =
        "io.modelcontextprotocol/serverInfo";

    // MCP-reserved JSON-RPC error codes (2026-07-28).
    inline constexpr int error_header_mismatch = -32020;
    inline constexpr int error_missing_client_capability = -32021;
    inline constexpr int error_unsupported_protocol_version = -32022;

    // Executes the cppreference-lookup tool. The protocol layer validates the
    // arguments before invoking this callback.
    using ToolCallHandler = std::function<nlohmann::json(const nlohmann::json& params)>;

    // Dual-era MCP entry point. A request whose params._meta carries
    // io.modelcontextprotocol/protocolVersion is served statelessly under
    // 2026-07-28; anything else is served under the legacy handshake era, so
    // that clients which open with initialize (the common default) still work.
    class Protocol
    {
    public:
        explicit Protocol(ToolCallHandler tool_call);

        // Returns std::nullopt for JSON-RPC notifications.
        [[nodiscard]] std::optional<ProtocolResponse> handle_request(
            const nlohmann::json& request, const RequestContext& ctx) const;

        [[nodiscard]] static nlohmann::json discover_result();
        [[nodiscard]] static nlohmann::json list_tools_result();
        [[nodiscard]] static nlohmann::json initialize_result(const std::string& protocol_version);
        [[nodiscard]] static nlohmann::json tools_array();
        [[nodiscard]] static nlohmann::json result_meta();

    private:
        [[nodiscard]] std::optional<ProtocolResponse> handle_modern(
            const nlohmann::json& request_id, const std::string& method,
            const nlohmann::json& params, const RequestContext& ctx) const;

        [[nodiscard]] std::optional<ProtocolResponse> handle_legacy(
            const nlohmann::json& request_id, const std::string& method,
            const nlohmann::json& params) const;

        // Returns an error response when tools/call arguments are invalid, or
        // std::nullopt when they are acceptable.
        [[nodiscard]] std::optional<ProtocolResponse> validate_tools_call(
            const nlohmann::json& request_id, const nlohmann::json& params, Era era) const;

        ToolCallHandler tool_call_;
    };

    // A request is modern when params._meta names a protocol version.
    [[nodiscard]] bool carries_modern_meta(const nlohmann::json& params);

    // Maps a JSON-RPC response to the HTTP status its era expects.
    [[nodiscard]] int http_status_for(const nlohmann::json& response, Era era);
} // namespace cppreference::server

#endif // CPPREFERENCE_PROTOCOL_HPP
