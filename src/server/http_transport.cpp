#include "http_transport.hpp"

#include <nlohmann/json.hpp>
#include <string>

namespace cppreference::server
{
    namespace
    {
        constexpr int http_status_accepted = 202;
        constexpr int http_status_bad_request = 400;
        constexpr int http_status_internal_error = 500;

        std::string json_to_string(const nlohmann::json& document)
        {
            try {
                return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            } catch (const std::exception& e) {
                return std::string{"JSON serialization error: "} + e.what();
            }
        }
    } // namespace

    void handle_http_request(const Protocol& protocol, const httplib::Request& req,
                             httplib::Response& res)
    {
        nlohmann::json request;
        try
        {
            request = nlohmann::json::parse(req.body);
        }
        catch (const nlohmann::json::parse_error& e)
        {
            nlohmann::json error{
                {"jsonrpc", "2.0"},
                {"id", nullptr},
                {"error", {{"code", -32700}, {"message", e.what()}}}
            };
            res.set_content(json_to_string(error), "application/json");
            res.status = http_status_bad_request;
            return;
        }
        catch (const std::exception& e)
        {
            nlohmann::json error{
                {"jsonrpc", "2.0"},
                {"id", nullptr},
                {"error", {{"code", -32603}, {"message", e.what()}}}
            };
            res.set_content(json_to_string(error), "application/json");
            res.status = http_status_internal_error;
            return;
        }

        RequestContext ctx;
        ctx.http = true;
        ctx.protocol_version = req.has_header("MCP-Protocol-Version")
                                   ? req.get_header_value("MCP-Protocol-Version")
                                   : std::string{};
        ctx.method = req.has_header("Mcp-Method") ? req.get_header_value("Mcp-Method") : std::string{};
        ctx.name = req.has_header("Mcp-Name") ? req.get_header_value("Mcp-Name") : std::string{};

        auto response = protocol.handle_request(request, ctx);
        if (!response.has_value())
        {
            // Notifications are accepted without a body.
            res.status = http_status_accepted;
            return;
        }

        res.set_content(json_to_string(response->body), "application/json");
        res.status = http_status_for(response->body, response->era);
    }
} // namespace cppreference::server
