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

#include "http_transport.hpp"

// Era and RequestContext are named here: the status a failure travels on depends
// on the era the request was served under.
import cppreference.protocol;

#include <nlohmann/json.hpp>
#include <string>

namespace cppreference::server
{
    namespace
    {
        constexpr int http_status_accepted = 202;

        std::string json_to_string(const nlohmann::json& document)
        {
            try {
                return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            } catch (const std::exception& e) {
                return std::string{"JSON serialization error: "} + e.what();
            }
        }

        // Both failures below happen before the body is dispatched, so no
        // revision has been identified: they are reported as pre-era errors and
        // http_status_for decides the status from the code alone.
        void set_transport_error(httplib::Response& res, const int code, const std::string& message)
        {
            const nlohmann::json error{
                {"jsonrpc", "2.0"},
                {"id", nullptr},
                {"error", nlohmann::json{{"code", code}, {"message", message}}}
            };
            res.set_content(json_to_string(error), "application/json");
            res.status = http_status_for(error, Era::Unknown);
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
            set_transport_error(res, -32700, e.what());
            return;
        }
        catch (const std::exception& e)
        {
            set_transport_error(res, -32603, e.what());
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
