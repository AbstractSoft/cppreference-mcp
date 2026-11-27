#include "protocol.hpp"

#include <format>
#include <utility>

namespace cppreference::server
{
    namespace
    {
        constexpr const char* server_name = "cppreference-mcp";
        constexpr const char* server_version = "1.0.0";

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
    } // namespace

    Protocol::Protocol(ToolCallHandler tool_call)
        : tool_call_{std::move(tool_call)}
    {
    }

    nlohmann::json Protocol::result_meta()
    {
        return nlohmann::json{
            {meta_server_info, server_info()},
            {meta_protocol_version, mcp_protocol_version}
        };
    }

    nlohmann::json Protocol::discover_result()
    {
        return nlohmann::json{
            {"resultType", "complete"},
            {"supportedVersions", nlohmann::json::array({mcp_protocol_version})},
            {"capabilities", nlohmann::json{{"tools", nlohmann::json{{"listChanged", false}}}}},
            {"ttlMs", 0},
            {"cacheScope", "private"},
            {"instructions",
             "Use the cppreference-lookup tool to fetch C++ documentation from cppreference.com."},
            {"_meta", result_meta()}
        };
    }

    nlohmann::json Protocol::list_tools_result()
    {
        return nlohmann::json{
            {
                "tools", nlohmann::json::array({
                    nlohmann::json{
                        {"name", "cppreference-lookup"},
                        {"title", "C++ Reference Lookup"},
                        {"description", "Search cppreference.com for C++ documentation"},
                        {
                            "inputSchema", nlohmann::json{
                                {"type", "object"},
                                {
                                    "properties", nlohmann::json{
                                        {"query", nlohmann::json{
                                            {"type", "string"},
                                            {"description", "C++ symbol or keyword"}
                                        }}
                                    }
                                },
                                {"required", nlohmann::json::array({"query"})},
                                {"additionalProperties", false}
                            }
                        }
                    }
                })
            },
            {"resultType", "complete"},
            {"ttlMs", 0},
            {"cacheScope", "private"},
            {"_meta", result_meta()}
        };
    }

    std::optional<nlohmann::json> Protocol::handle_request(const nlohmann::json& request,
                                                           const RequestContext& ctx) const
    {
        if (!request.is_object())
        {
            return error_response(nullptr, -32600,
                                  "Invalid Request: body must be a single JSON-RPC request object");
        }

        if (!request.contains("jsonrpc") || !request["jsonrpc"].is_string() ||
            request["jsonrpc"].get<std::string>() != "2.0")
        {
            const auto id = request.contains("id") ? request["id"] : nlohmann::json(nullptr);
            return error_response(id, -32600, "Invalid Request: jsonrpc must be \"2.0\"");
        }

        if (!request.contains("method") || !request["method"].is_string() ||
            request["method"].get<std::string>().empty())
        {
            const auto id = request.contains("id") ? request["id"] : nlohmann::json(nullptr);
            return error_response(id, -32600,
                                  "Invalid Request: method must be a non-empty string");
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
                return error_response(request_id, -32602,
                                      "Invalid params: params must be an object");
            }
            params = request["params"];
        }

        // Every 2026-07-28 request carries its protocol version, identity and
        // capabilities in params._meta.
        if (!params.contains("_meta") || !params["_meta"].is_object())
        {
            return error_response(request_id, -32602,
                                  "Invalid params: params._meta is required and must be an object");
        }

        const auto& meta = params["_meta"];

        if (!meta.contains(meta_protocol_version) || !meta[meta_protocol_version].is_string())
        {
            return error_response(
                request_id, -32602,
                std::format("Invalid params: params._meta.{} is required and must be a string",
                            meta_protocol_version));
        }

        const std::string body_version = meta[meta_protocol_version].get<std::string>();

        if (ctx.http)
        {
            if (ctx.protocol_version.empty())
            {
                return error_response(request_id, error_header_mismatch,
                                      "Header mismatch: MCP-Protocol-Version header is required");
            }
            if (ctx.protocol_version != body_version)
            {
                return error_response(
                    request_id, error_header_mismatch,
                    "Header mismatch: MCP-Protocol-Version header does not match params._meta");
            }
        }

        if (body_version != mcp_protocol_version)
        {
            return error_response(
                request_id, error_unsupported_protocol_version, "Unsupported protocol version",
                nlohmann::json{
                    {"supported", nlohmann::json::array({mcp_protocol_version})},
                    {"requested", body_version}
                });
        }

        if (!meta.contains(meta_client_info) || !meta[meta_client_info].is_object())
        {
            return error_response(
                request_id, -32602,
                std::format("Invalid params: params._meta.{} is required and must be an object",
                            meta_client_info));
        }

        if (!meta.contains(meta_client_capabilities) ||
            !meta[meta_client_capabilities].is_object())
        {
            return error_response(
                request_id, -32602,
                std::format("Invalid params: params._meta.{} is required and must be an object",
                            meta_client_capabilities));
        }

        if (ctx.http)
        {
            if (ctx.method.empty() || ctx.method != method)
            {
                return error_response(
                    request_id, error_header_mismatch,
                    "Header mismatch: Mcp-Method header is required and must match the body method");
            }

            if (method == "tools/call")
            {
                const std::string name =
                    params.contains("name") && params["name"].is_string()
                        ? params["name"].get<std::string>()
                        : std::string{};
                if (ctx.name.empty() || ctx.name != name)
                {
                    return error_response(
                        request_id, error_header_mismatch,
                        "Header mismatch: Mcp-Name header is required and must match params.name");
                }
            }
        }

        if (method == "initialize")
        {
            return error_response(
                request_id, -32601,
                "Method not found. This server implements the 2026-07-28 stateless protocol; "
                "send server/discover instead of initialize.");
        }

        if (method == "server/discover")
        {
            return result_response(request_id, discover_result());
        }

        if (method == "tools/list")
        {
            return result_response(request_id, list_tools_result());
        }

        if (method == "tools/call")
        {
            if (!params.contains("name") || !params["name"].is_string() ||
                params["name"].get<std::string>().empty())
            {
                return error_response(request_id, -32602,
                                      "Invalid params: params.name must be a non-empty string");
            }

            const auto tool_name = params["name"].get<std::string>();
            if (tool_name != "cppreference-lookup")
            {
                return error_response(request_id, -32602,
                                      std::format("Invalid params: unknown tool {}", tool_name));
            }

            if (params.contains("arguments") && !params["arguments"].is_object())
            {
                return error_response(request_id, -32602,
                                      "Invalid params: arguments must be an object");
            }

            const auto arguments = params.value("arguments", nlohmann::json::object());
            if (!arguments.contains("query") || !arguments["query"].is_string() ||
                arguments["query"].get<std::string>().empty())
            {
                return error_response(
                    request_id, -32602,
                    "Invalid params: arguments.query must be a non-empty string");
            }

            try
            {
                return result_response(request_id, tool_call_(params));
            }
            catch (const std::exception& e)
            {
                return error_response(request_id, -32603,
                                      std::string{"Tool execution error: "} + e.what());
            }
        }

        return error_response(request_id, -32601, std::format("Method not found: {}", method));
    }

    int http_status_for(const nlohmann::json& response)
    {
        if (!response.is_object() || !response.contains("error") ||
            !response["error"].is_object())
        {
            return 200;
        }

        switch (response["error"].value("code", -32603))
        {
        case -32601:
            return 404;
        case -32700:
        case -32600:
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
