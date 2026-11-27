#ifndef CPPREFERENCE_PROTOCOL_HPP
#define CPPREFERENCE_PROTOCOL_HPP

#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace cppreference::server
{
    // MCP revision implemented by this server.
    inline constexpr const char* mcp_protocol_version = "2026-07-28";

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

    // Transport-level information needed to validate a 2026-07-28 request.
    struct RequestContext
    {
        bool http = false;
        std::string protocol_version;
        std::string method;
        std::string name;
    };

    // Executes the cppreference-lookup tool. The protocol layer validates the
    // arguments before invoking this callback.
    using ToolCallHandler = std::function<nlohmann::json(const nlohmann::json& params)>;

    class Protocol
    {
    public:
        explicit Protocol(ToolCallHandler tool_call);

        // Returns std::nullopt for JSON-RPC notifications.
        [[nodiscard]] std::optional<nlohmann::json> handle_request(
            const nlohmann::json& request, const RequestContext& ctx) const;

        [[nodiscard]] static nlohmann::json discover_result();
        [[nodiscard]] static nlohmann::json list_tools_result();
        [[nodiscard]] static nlohmann::json result_meta();

    private:
        ToolCallHandler tool_call_;
    };

    // Maps a JSON-RPC response to the HTTP status required by Streamable HTTP.
    [[nodiscard]] int http_status_for(const nlohmann::json& response);
} // namespace cppreference::server

#endif // CPPREFERENCE_PROTOCOL_HPP
