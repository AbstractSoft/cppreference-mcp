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

#include "gtest/gtest.h"
#include "server/http_transport.hpp"
#include "server/protocol.hpp"

#include <nlohmann/json.hpp>
#include <string>

using namespace cppreference::server;

namespace
{
    Protocol make_protocol()
    {
        return Protocol{[](const nlohmann::json& params) -> nlohmann::json
                        {
                            return nlohmann::json{
                                {"resultType", "complete"},
                                {"content", nlohmann::json::array({
                                    nlohmann::json{{"type", "text"},
                                                   {"text", params.value("name", std::string{})}}
                                })},
                                {"isError", false},
                                {"_meta", Protocol::result_meta()}
                            };
                        }};
    }

    httplib::Request post(const std::string& body)
    {
        httplib::Request req;
        req.method = "POST";
        req.body = body;
        return req;
    }

    nlohmann::json make_meta()
    {
        return nlohmann::json{
            {meta_protocol_version, mcp_protocol_version},
            {meta_client_info, {{"name", "gtest"}, {"version", "0"}}},
            {meta_client_capabilities, nlohmann::json::object()}
        };
    }

    std::string legacy_tools_call()
    {
        return nlohmann::json{
            {"jsonrpc", "2.0"},
            {"id", 1},
            {"method", "tools/call"},
            {"params", {{"name", "cppreference-lookup"}, {"arguments", {{"query", "std::vector"}}}}}
        }.dump();
    }

    std::string modern_tools_call(const std::string& tool_name)
    {
        return nlohmann::json{
            {"jsonrpc", "2.0"},
            {"id", 2},
            {"method", "tools/call"},
            {"params", {{"name", tool_name}, {"arguments", {{"query", "std::vector"}}},
                        {"_meta", make_meta()}}}
        }.dump();
    }

    void add_modern_headers(httplib::Request& req, const std::string& method,
                            const std::string& name)
    {
        req.headers.emplace("MCP-Protocol-Version", mcp_protocol_version);
        req.headers.emplace("Mcp-Method", method);
        if (!name.empty())
        {
            req.headers.emplace("Mcp-Name", name);
        }
    }
} // namespace

class HttpTransportTest : public ::testing::Test
{
protected:
    Protocol protocol_ = make_protocol();
};

TEST_F(HttpTransportTest, LegacyErrorTravelsOnHttp200)
{
    // Handshake-era clients discard non-2xx bodies, so a semantic error has to
    // arrive with 200 or the client reports a transport failure instead.
    httplib::Response res;
    handle_http_request(protocol_, post(nlohmann::json{
                                            {"jsonrpc", "2.0"},
                                            {"id", 1},
                                            {"method", "tools/call"},
                                            {"params", {{"name", "other"}, {"arguments", {{"query", "x"}}}}}
                                        }.dump()), res);

    EXPECT_EQ(res.status, 200);
    const auto body = nlohmann::json::parse(res.body);
    EXPECT_EQ(body.at("error").at("code"), -32602);
}

TEST_F(HttpTransportTest, ModernErrorTravelsOnHttp400)
{
    httplib::Request req = post(modern_tools_call("other"));
    add_modern_headers(req, "tools/call", "other");

    httplib::Response res;
    handle_http_request(protocol_, req, res);

    EXPECT_EQ(res.status, 400);
    EXPECT_EQ(nlohmann::json::parse(res.body).at("error").at("code"), -32602);
}

TEST_F(HttpTransportTest, ModernUnknownMethodTravelsOnHttp404)
{
    httplib::Request req = post(nlohmann::json{
                                    {"jsonrpc", "2.0"},
                                    {"id", 3},
                                    {"method", "resources/list"},
                                    {"params", {{"_meta", make_meta()}}}
                                }.dump());
    add_modern_headers(req, "resources/list", "");

    httplib::Response res;
    handle_http_request(protocol_, req, res);

    EXPECT_EQ(res.status, 404);
    EXPECT_EQ(nlohmann::json::parse(res.body).at("error").at("code"), -32601);
}

TEST_F(HttpTransportTest, LegacyToolsCallStripsModernFields)
{
    httplib::Response res;
    handle_http_request(protocol_, post(legacy_tools_call()), res);

    ASSERT_EQ(res.status, 200);
    const auto body = nlohmann::json::parse(res.body);
    const auto& result = body.at("result");
    EXPECT_FALSE(result.contains("resultType"));
    EXPECT_FALSE(result.contains("_meta"));
    EXPECT_EQ(result.at("content").at(0).at("text"), "cppreference-lookup");
}

TEST_F(HttpTransportTest, LegacyInitializeIsAnswered)
{
    httplib::Response res;
    handle_http_request(protocol_, post(nlohmann::json{
                                            {"jsonrpc", "2.0"},
                                            {"id", 4},
                                            {"method", "initialize"},
                                            {"params", {{"protocolVersion", "2025-11-25"}}}
                                        }.dump()), res);

    ASSERT_EQ(res.status, 200);
    EXPECT_EQ(nlohmann::json::parse(res.body).at("result").at("protocolVersion"), "2025-11-25");
}

TEST_F(HttpTransportTest, MalformedJsonIsHttp400)
{
    httplib::Response res;
    handle_http_request(protocol_, post("{not json"), res);

    EXPECT_EQ(res.status, 400);
    EXPECT_EQ(nlohmann::json::parse(res.body).at("error").at("code"), -32700);
}

TEST_F(HttpTransportTest, JsonRpcFramingErrorsAreHttp400InBothEras)
{
    // A JSON array is well-formed but is not a request object, so the era is
    // never identified. The status must not depend on which era the client was
    // heading for.
    for (const bool modern : {false, true})
    {
        httplib::Request req = post(nlohmann::json::array({1, 2, 3}).dump());
        if (modern)
        {
            add_modern_headers(req, "tools/call", "cppreference-lookup");
        }

        httplib::Response res;
        handle_http_request(protocol_, req, res);

        EXPECT_EQ(res.status, 400) << (modern ? "modern" : "legacy");
        EXPECT_EQ(nlohmann::json::parse(res.body).at("error").at("code"), -32600);
    }
}

TEST_F(HttpTransportTest, NotificationsAreAcceptedWithoutABody)
{
    httplib::Response res;
    handle_http_request(protocol_, post(nlohmann::json{
                                            {"jsonrpc", "2.0"},
                                            {"method", "notifications/initialized"},
                                            {"params", nlohmann::json::object()}
                                        }.dump()), res);

    EXPECT_EQ(res.status, 202);
    EXPECT_TRUE(res.body.empty());
}

TEST_F(HttpTransportTest, ModernInitializeWithMetaReportsMethodNotFound)
{
    // Regression: header validation used to run first, so this request came
    // back as -32020 "MCP-Protocol-Version header is required" even though the
    // real problem is the era confusion.
    httplib::Request req = post(nlohmann::json{
                                    {"jsonrpc", "2.0"},
                                    {"id", 5},
                                    {"method", "initialize"},
                                    {"params", {{"_meta", make_meta()}}}
                                }.dump());

    httplib::Response res;
    handle_http_request(protocol_, req, res);

    // -32601 maps to 404 in the modern era.
    EXPECT_EQ(res.status, 404);
    EXPECT_EQ(nlohmann::json::parse(res.body).at("error").at("code"), -32601);
}
