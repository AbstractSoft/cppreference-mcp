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

#include "protocol.hpp"

// The dispatcher names Era and RequestContext in its own signatures, so it imports
// the module itself rather than relying on protocol.hpp having done so.
import cppreference.protocol;

#include <format>
#include <string_view>
#include <utility>

namespace cppreference::server
{
    namespace
    {
        constexpr const char* server_name = "cppreference-mcp";
        constexpr const char* server_version = "1.0.0";

        constexpr const char* tool_name = "cppreference-lookup";

        constexpr const char* server_instructions =
            "Use the cppreference-lookup tool to fetch C++ documentation from cppreference.com.";

        nlohmann::json server_info()
        {
            return nlohmann::json{{"name", server_name}, {"version", server_version}};
        }

        nlohmann::json error_response(const nlohmann::json& id, int code,
                                      const std::string& message,
                                      nlohmann::json data = nlohmann::json())
        {
            nlohmann::json error{{"code", code}, {"message", message}};
            if (!data.is_null())
            {
                error["data"] = std::move(data);
            }

            return nlohmann::json{{"jsonrpc", "2.0"}, {"id", id}, {"error", std::move(error)}};
        }

        nlohmann::json result_response(const nlohmann::json& id, nlohmann::json result)
        {
            return nlohmann::json{
                {"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}
            };
        }

        // Modern-only fields a legacy client must not see.
        void strip_modern_fields(nlohmann::json& result)
        {
            result.erase("resultType");
            result.erase("ttlMs");
            result.erase("cacheScope");
            result.erase("_meta");
        }

        bool is_supported_legacy_version(std::string_view version)
        {
            for (const auto* supported : legacy_protocol_versions)
            {
                if (version == supported)
                {
                    return true;
                }
            }

            return false;
        }

        // Revisions accepted in params._meta, i.e. served without a handshake.
        // discover advertises exactly these: a legacy revision listed there
        // would promise a stateless request the modern path rejects with
        // -32022.
        nlohmann::json modern_supported_versions()
        {
            return nlohmann::json::array({mcp_protocol_version});
        }

        // Every revision this server speaks, newest first: used to answer
        // UnsupportedProtocolVersionError, where listing the legacy revisions
        // lets a dual-era client fall back instead of giving up. Built on top
        // of the advertised list so the two cannot drift apart.
        nlohmann::json served_protocol_versions()
        {
            auto versions = modern_supported_versions();
            for (const auto* legacy : legacy_protocol_versions)
            {
                versions.push_back(legacy);
            }

            return versions;
        }
    } // namespace

    Protocol::Protocol(ToolCallHandler tool_call)
        : tool_call_{std::move(tool_call)}
    {
    }

    bool carries_modern_meta(const nlohmann::json& params)
    {
        return params.is_object() && params.contains("_meta") && params["_meta"].is_object() &&
            params["_meta"].contains(meta_protocol_version);
    }

    nlohmann::json Protocol::result_meta()
    {
        return nlohmann::json{
            {meta_server_info, server_info()},
            {meta_protocol_version, mcp_protocol_version}
        };
    }

    nlohmann::json Protocol::tools_array()
    {
        return nlohmann::json::array({
            nlohmann::json{
                {"name", tool_name},
                {"title", "C++ Reference Lookup"},
                {"description", "Search cppreference.com for C++ documentation"},
                {
                    "inputSchema", nlohmann::json{
                        {"type", "object"},
                        {
                            "properties", nlohmann::json{
                                {
                                    "query", nlohmann::json{
                                        {"type", "string"},
                                        {"description", "C++ symbol or keyword"}
                                    }
                                }
                            }
                        },
                        {"required", nlohmann::json::array({"query"})},
                        {"additionalProperties", false}
                    }
                }
            }
        });
    }

    nlohmann::json Protocol::discover_result()
    {
        return nlohmann::json{
            {"resultType", "complete"},
            {"supportedVersions", modern_supported_versions()},
            {"capabilities", nlohmann::json{{"tools", nlohmann::json{{"listChanged", false}}}}},
            {"ttlMs", 0},
            {"cacheScope", "private"},
            {"instructions", server_instructions},
            {"_meta", result_meta()}
        };
    }

    nlohmann::json Protocol::list_tools_result()
    {
        return nlohmann::json{
            {"tools", tools_array()},
            {"resultType", "complete"},
            {"ttlMs", 0},
            {"cacheScope", "private"},
            {"_meta", result_meta()}
        };
    }

    nlohmann::json Protocol::initialize_result(const std::string& protocol_version)
    {
        return nlohmann::json{
            {"protocolVersion", protocol_version},
            {"capabilities", nlohmann::json{{"tools", nlohmann::json{{"listChanged", false}}}}},
            {"serverInfo", server_info()},
            {"instructions", server_instructions}
        };
    }

    std::optional<ProtocolResponse> Protocol::handle_request(const nlohmann::json& request,
                                                             const RequestContext& ctx) const
    {
        if (!request.is_object())
        {
            return ProtocolResponse{
                error_response(nullptr, -32600,
                               "Invalid Request: body must be a single JSON-RPC request object"),
                Era::Unknown
            };
        }

        if (!request.contains("jsonrpc") || !request["jsonrpc"].is_string() ||
            request["jsonrpc"].get<std::string>() != "2.0")
        {
            const auto id = request.contains("id") ? request["id"] : nlohmann::json(nullptr);
            return ProtocolResponse{
                error_response(id, -32600, "Invalid Request: jsonrpc must be \"2.0\""),
                Era::Unknown
            };
        }

        if (!request.contains("method") || !request["method"].is_string() ||
            request["method"].get<std::string>().empty())
        {
            const auto id = request.contains("id") ? request["id"] : nlohmann::json(nullptr);
            return ProtocolResponse{
                error_response(id, -32600, "Invalid Request: method must be a non-empty string"),
                Era::Unknown
            };
        }

        const auto request_id = request.contains("id") ? request["id"] : nlohmann::json(nullptr);
        const bool is_notification = !request.contains("id");
        const std::string method = request["method"].get<std::string>();

        // JSON-RPC notifications never receive a response, even when their
        // payload is invalid.
        if (is_notification)
        {
            return std::nullopt;
        }

        nlohmann::json params = nlohmann::json::object();
        if (request.contains("params"))
        {
            if (!request["params"].is_object())
            {
                // A request is modern only when params._meta names a revision,
                // so params that cannot hold _meta are legacy by definition:
                // the era here is known, unlike the framing failures above.
                return ProtocolResponse{
                    error_response(request_id, -32602, "Invalid params: params must be an object"),
                    Era::Legacy
                };
            }
            params = request["params"];
        }

        // The presence of a protocol version in params._meta is what separates
        // a modern request from a handshake-era one.
        if (carries_modern_meta(params))
        {
            return handle_modern(request_id, method, params, ctx);
        }

        return handle_legacy(request_id, method, params);
    }

    std::optional<ProtocolResponse> Protocol::handle_modern(
        const nlohmann::json& request_id, const std::string& method,
        const nlohmann::json& params, const RequestContext& ctx) const
    {
        const auto wrap = [](nlohmann::json body)
        {
            return ProtocolResponse{std::move(body), Era::Modern};
        };

        // Every 2026-07-28 request carries its protocol version, identity and
        // capabilities in params._meta.
        const auto& meta = params["_meta"];

        if (!meta[meta_protocol_version].is_string())
        {
            return wrap(error_response(
                request_id, -32602,
                std::format("Invalid params: params._meta.{} must be a string",
                            meta_protocol_version)));
        }

        const std::string body_version = meta[meta_protocol_version].get<std::string>();

        // Version negotiation runs before header mirroring: a client that asks
        // for a revision we do not speak must receive -32022 with the
        // supported list, not a complaint about a missing header.
        if (body_version != mcp_protocol_version)
        {
            return wrap(error_response(
                request_id, error_unsupported_protocol_version, "Unsupported protocol version",
                nlohmann::json{
                    {"supported", served_protocol_versions()},
                    {"requested", body_version}
                }));
        }

        if (!meta.contains(meta_client_info) || !meta[meta_client_info].is_object())
        {
            return wrap(error_response(
                request_id, -32602,
                std::format("Invalid params: params._meta.{} is required and must be an object",
                            meta_client_info)));
        }

        if (!meta.contains(meta_client_capabilities) ||
            !meta[meta_client_capabilities].is_object())
        {
            return wrap(error_response(
                request_id, -32602,
                std::format("Invalid params: params._meta.{} is required and must be an object",
                            meta_client_capabilities)));
        }

        // initialize with modern _meta is a client-side era confusion, not a
        // transport error, so answer -32601 before checking the mirrored
        // headers. Otherwise, the client sees a misleading -32020.
        if (method == "initialize")
        {
            return wrap(error_response(
                request_id, -32601,
                "Method not found. This server implements the 2026-07-28 stateless protocol "
                "alongside legacy handshakes; send server/discover instead of initialize with "
                "modern _meta."));
        }

        if (ctx.http)
        {
            if (ctx.protocol_version.empty())
            {
                return wrap(error_response(request_id, error_header_mismatch,
                                           "Header mismatch: MCP-Protocol-Version header is required"));
            }
            if (ctx.protocol_version != body_version)
            {
                return wrap(error_response(
                    request_id, error_header_mismatch,
                    "Header mismatch: MCP-Protocol-Version header does not match params._meta"));
            }
        }

        if (ctx.http)
        {
            if (ctx.method.empty() || ctx.method != method)
            {
                return wrap(error_response(
                    request_id, error_header_mismatch,
                    "Header mismatch: Mcp-Method header is required and must match the body method"));
            }

            if (method == "tools/call")
            {
                const std::string name =
                    params.contains("name") && params["name"].is_string()
                        ? params["name"].get<std::string>()
                        : std::string{};
                if (ctx.name.empty() || ctx.name != name)
                {
                    return wrap(error_response(
                        request_id, error_header_mismatch,
                        "Header mismatch: Mcp-Name header is required and must match params.name"));
                }
            }
        }

        if (method == "server/discover")
        {
            return wrap(result_response(request_id, discover_result()));
        }

        if (method == "tools/list")
        {
            return wrap(result_response(request_id, list_tools_result()));
        }

        if (method == "ping")
        {
            return wrap(result_response(request_id, nlohmann::json::object()));
        }

        if (method == "tools/call")
        {
            auto validated = validate_tools_call(request_id, params, Era::Modern);
            if (validated.has_value())
            {
                return validated;
            }

            try
            {
                return wrap(result_response(request_id, tool_call_(params)));
            }
            catch (const std::exception& e)
            {
                return wrap(error_response(request_id, -32603,
                                           std::string{"Tool execution error: "} + e.what()));
            }
        }

        return wrap(error_response(request_id, -32601, std::format("Method not found: {}", method)));
    }

    std::optional<ProtocolResponse> Protocol::handle_legacy(
        const nlohmann::json& request_id, const std::string& method,
        const nlohmann::json& params) const
    {
        const auto wrap = [](nlohmann::json body)
        {
            return ProtocolResponse{std::move(body), Era::Legacy};
        };

        if (method == "initialize")
        {
            if (!params.contains("protocolVersion") || !params["protocolVersion"].is_string())
            {
                return wrap(error_response(request_id, -32602,
                                           "Invalid params: protocolVersion must be a string"));
            }

            // The legacy era negotiates by answering with a revision the
            // server speaks rather than rejecting the request.
            const std::string requested = params["protocolVersion"].get<std::string>();
            const std::string negotiated = is_supported_legacy_version(requested)
                                               ? requested
                                               : legacy_protocol_versions[0];

            return wrap(result_response(request_id, initialize_result(negotiated)));
        }

        if (method == "tools/list")
        {
            return wrap(result_response(request_id, nlohmann::json{{"tools", tools_array()}}));
        }

        if (method == "ping")
        {
            return wrap(result_response(request_id, nlohmann::json::object()));
        }

        if (method == "tools/call")
        {
            auto validated = validate_tools_call(request_id, params, Era::Legacy);
            if (validated.has_value())
            {
                return validated;
            }

            try
            {
                nlohmann::json result = tool_call_(params);
                strip_modern_fields(result);
                return wrap(result_response(request_id, std::move(result)));
            }
            catch (const std::exception& e)
            {
                return wrap(error_response(request_id, -32603,
                                           std::string{"Tool execution error: "} + e.what()));
            }
        }

        // Anything else — including server/discover — is unknown in this era.
        return wrap(error_response(request_id, -32601, std::format("Method not found: {}", method)));
    }

    std::optional<ProtocolResponse> Protocol::validate_tools_call(
        const nlohmann::json& request_id, const nlohmann::json& params, Era era) const
    {
        const auto invalid = [era, &request_id](const std::string& message)
        {
            return ProtocolResponse{error_response(request_id, -32602, message), era};
        };

        if (!params.contains("name") || !params["name"].is_string() ||
            params["name"].get<std::string>().empty())
        {
            return invalid("Invalid params: params.name must be a non-empty string");
        }

        if (const auto called_tool = params["name"].get<std::string>(); called_tool != tool_name)
        {
            return invalid(std::format("Invalid params: unknown tool {}", called_tool));
        }

        if (params.contains("arguments") && !params["arguments"].is_object())
        {
            return invalid("Invalid params: arguments must be an object");
        }

        if (const auto arguments = params.value("arguments", nlohmann::json::object());
            !arguments.contains("query") || !arguments["query"].is_string() ||
            arguments["query"].get<std::string>().empty())
        {
            return invalid("Invalid params: arguments.query must be a non-empty string");
        }

        return std::nullopt;
    }

    int http_status_for(const nlohmann::json& response, Era era)
    {
        if (!response.is_object() || !response.contains("error") ||
            !response["error"].is_object())
        {
            return 200;
        }

        const int code = response["error"].value("code", -32603);

        // A body that does not follow JSON-RPC at all answers 400 under both
        // revisions, so the framing codes are resolved before the era is
        // consulted. That is what lets a pre-era failure carry Era::Unknown
        // without depending on which era the transport happens to assume.
        if (code == -32700 || code == -32600)
        {
            return 400;
        }

        // Handshake-era clients treat any non-2xx reply as a transport failure
        // and never read the JSON-RPC error body, so semantic errors travel
        // with a 200 status.
        if (era == Era::Legacy)
        {
            return 200;
        }

        // Era::Modern and Era::Unknown share the strict mapping: the 200
        // accommodation belongs to clients that announced a handshake era.
        switch (code)
        {
        case -32601:
            return 404;
        case -32602:
        case error_header_mismatch:
        case error_missing_client_capability:
        case error_unsupported_protocol_version:
            return 400;
        default:
            return 500;
        }
    }
} // namespace cppreference::server
