#ifndef CPPREFERENCE_PROTOCOL_HPP
#define CPPREFERENCE_PROTOCOL_HPP

#include <array>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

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

    // Which revision a request is being served under.
    enum class Era
    {
        Modern,  // per-request params._meta, stateless
        Legacy,  // initialize handshake
        Unknown  // the body never named a revision: framing failures only
    };

    // Transport-level information needed to validate a 2026-07-28 request.
    struct RequestContext
    {
        bool http = false;
        std::string protocol_version;
        std::string method;
        std::string name;
    };

    // A JSON-RPC response together with the era it was served under, so the
    // transport can pick the right HTTP status.
    struct ProtocolResponse
    {
        nlohmann::json body;
        Era era = Era::Modern;
    };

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
