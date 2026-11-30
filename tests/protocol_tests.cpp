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
#include "server/protocol.hpp"

#include <algorithm>
#include <cstddef>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cppreference::server;

namespace
{
    nlohmann::json make_meta(const std::string& version = mcp_protocol_version)
    {
        return nlohmann::json{
            {meta_protocol_version, version},
            {meta_client_info, {{"name", "gtest"}, {"version", "0"}}},
            {meta_client_capabilities, nlohmann::json::object()}
        };
    }

    nlohmann::json make_request(const std::string& method, nlohmann::json params,
                                nlohmann::json id = 1)
    {
        return nlohmann::json{
            {"jsonrpc", "2.0"},
            {"id", std::move(id)},
            {"method", method},
            {"params", std::move(params)}
        };
    }

    nlohmann::json make_tools_call_params()
    {
        return nlohmann::json{
            {"name", "cppreference-lookup"},
            {"arguments", {{"query", "std::vector"}}},
            {"_meta", make_meta()}
        };
    }

    RequestContext http_ctx(const std::string& method, const std::string& name = "")
    {
        return RequestContext{true, mcp_protocol_version, method, name};
    }

    RequestContext in_process_ctx()
    {
        return RequestContext{};
    }
} // namespace

class ProtocolTest : public ::testing::Test
{
protected:
    ProtocolTest()
        : protocol_{[this](const nlohmann::json& params) { return tool_result(params); }}
    {
    }

    nlohmann::json tool_result(const nlohmann::json& params)
    {
        captured_params_ = params;
        return nlohmann::json{
            {"resultType", "complete"},
            {"content", nlohmann::json::array({
                nlohmann::json{{"type", "text"}, {"text", "ok"}}
            })},
            {"isError", false},
            {"_meta", Protocol::result_meta()}
        };
    }

    Protocol protocol_;
    nlohmann::json captured_params_;
};

// ── JSON-RPC envelope ───────────────────────────────────────────────────────

TEST_F(ProtocolTest, RejectsNonObjectRequest)
{
    auto response = protocol_.handle_request(nlohmann::json::array(), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32600);
    EXPECT_TRUE(response->body["id"].is_null());
}

TEST_F(ProtocolTest, RejectsWrongJsonRpcVersion)
{
    auto request = make_request("tools/list", {{"_meta", make_meta()}});
    request["jsonrpc"] = "1.0";

    auto response = protocol_.handle_request(request, in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsMissingMethod)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"id", 1},
        {"params", {{"_meta", make_meta()}}}
    };

    auto response = protocol_.handle_request(request, in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsNonObjectParams)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"id", 1},
        {"method", "tools/list"},
        {"params", nlohmann::json::array()}
    };

    auto response = protocol_.handle_request(request, in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RequestWithoutParamsMetaIsServedAsLegacyEra)
{
    // This is what OpenCode and other handshake-era clients send by default.
    // It must be served, not rejected with -32602.
    auto request = make_request("tools/list", nlohmann::json::object());

    auto response = protocol_.handle_request(request, in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_FALSE(response->body.contains("error"));
    EXPECT_EQ(response->body["result"]["tools"][0]["name"], "cppreference-lookup");
}

TEST_F(ProtocolTest, RejectsNonStringProtocolVersion)
{
    auto meta = make_meta();
    meta[meta_protocol_version] = 42;

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsUnsupportedProtocolVersion)
{
    auto meta = make_meta("2025-11-25");

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], error_unsupported_protocol_version);
    EXPECT_EQ(response->body["error"]["data"]["requested"], "2025-11-25");
    EXPECT_EQ(response->body["error"]["data"]["supported"][0], mcp_protocol_version);
}

TEST_F(ProtocolTest, RejectsMissingClientInfo)
{
    auto meta = make_meta();
    meta.erase(meta_client_info);

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsMissingClientCapabilities)
{
    auto meta = make_meta();
    meta.erase(meta_client_capabilities);

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

// ── Streamable HTTP header mirroring ────────────────────────────────────────

TEST_F(ProtocolTest, RequiresProtocolVersionHeaderOverHttp)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        RequestContext{true, "", "tools/list", ""});

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RejectsProtocolVersionHeaderMismatch)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        RequestContext{true, "2025-11-25", "tools/list", ""});

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RequiresMcpMethodHeaderOverHttp)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        RequestContext{true, mcp_protocol_version, "", ""});

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RejectsMcpMethodHeaderMismatch)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        http_ctx("tools/call"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RequiresMcpNameHeaderForToolsCall)
{
    auto response = protocol_.handle_request(
        make_request("tools/call", make_tools_call_params()),
        http_ctx("tools/call"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RejectsMcpNameHeaderMismatch)
{
    auto response = protocol_.handle_request(
        make_request("tools/call", make_tools_call_params()),
        http_ctx("tools/call", "some-other-tool"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], error_header_mismatch);
}

// ── Method dispatch ─────────────────────────────────────────────────────────

TEST_F(ProtocolTest, InitializeIsMethodNotFound)
{
    auto response = protocol_.handle_request(
        make_request("initialize", {{"_meta", make_meta()}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32601);
}

TEST_F(ProtocolTest, DiscoverReturnsRequiredFields)
{
    auto response = protocol_.handle_request(
        make_request("server/discover", {{"_meta", make_meta()}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    const auto& result = response->body["result"];
    EXPECT_EQ(result["resultType"], "complete");
    EXPECT_EQ(result["supportedVersions"].size(), 1u);
    EXPECT_EQ(result["supportedVersions"][0], mcp_protocol_version);
    EXPECT_TRUE(result["capabilities"].contains("tools"));
    EXPECT_EQ(result["capabilities"]["tools"]["listChanged"], false);
    EXPECT_EQ(result["ttlMs"], 0);
    EXPECT_EQ(result["cacheScope"], "private");
    EXPECT_EQ(result["_meta"][meta_server_info]["name"], "cppreference-mcp");
    EXPECT_EQ(result["_meta"][meta_protocol_version], mcp_protocol_version);
}

TEST_F(ProtocolTest, ToolsListReturnsRequiredFields)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    const auto& result = response->body["result"];
    EXPECT_EQ(result["resultType"], "complete");
    EXPECT_EQ(result["ttlMs"], 0);
    EXPECT_EQ(result["cacheScope"], "private");
    ASSERT_EQ(result["tools"].size(), 1u);
    EXPECT_EQ(result["tools"][0]["name"], "cppreference-lookup");
    EXPECT_EQ(result["tools"][0]["inputSchema"]["required"][0], "query");
    EXPECT_EQ(result["tools"][0]["inputSchema"]["additionalProperties"], false);
    EXPECT_EQ(result["_meta"][meta_server_info]["name"], "cppreference-mcp");
}

TEST_F(ProtocolTest, UnknownMethodReturnsMethodNotFound)
{
    auto response = protocol_.handle_request(
        make_request("resources/list", {{"_meta", make_meta()}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32601);
}

TEST_F(ProtocolTest, NotificationsGetNoResponse)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"method", "notifications/initialized"}
    };

    auto response = protocol_.handle_request(request, in_process_ctx());

    EXPECT_FALSE(response.has_value());
}

// ── tools/call validation ───────────────────────────────────────────────────

TEST_F(ProtocolTest, ToolsCallRequiresName)
{
    nlohmann::json params{{"_meta", make_meta()}};

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsUnknownTool)
{
    nlohmann::json params{
        {"name", "other-tool"},
        {"arguments", {{"query", "std::vector"}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsNonObjectArguments)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", nlohmann::json::array()},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRequiresQuery)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", nlohmann::json::object()},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsNonStringQuery)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", {{"query", 42}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsEmptyQuery)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", {{"query", ""}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallInvokesHandler)
{
    auto response = protocol_.handle_request(
        make_request("tools/call", make_tools_call_params()),
        http_ctx("tools/call", "cppreference-lookup"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["result"]["content"][0]["text"], "ok");
    EXPECT_EQ(response->body["result"]["resultType"], "complete");
    EXPECT_EQ(captured_params_["arguments"]["query"], "std::vector");
}

TEST_F(ProtocolTest, ToolHandlerExceptionBecomesInternalError)
{
    Protocol failing{[](const nlohmann::json&) -> nlohmann::json {
        throw std::runtime_error("boom");
    }};

    auto response = failing.handle_request(
        make_request("tools/call", make_tools_call_params()), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32603);
    EXPECT_NE(response->body["error"]["message"].get<std::string>().find("boom"),
              std::string::npos);
}

// ── HTTP status mapping ─────────────────────────────────────────────────────

TEST(HttpStatus, MapsResultsToOk)
{
    nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1}, {"result", {{"ok", true}}}};
    EXPECT_EQ(http_status_for(response, Era::Modern), 200);
}

TEST(HttpStatus, MapsMethodNotFoundTo404)
{
    nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                            {"error", {{"code", -32601}, {"message", "nope"}}}};
    EXPECT_EQ(http_status_for(response, Era::Modern), 404);
}

TEST(HttpStatus, MapsClientErrorsTo400)
{
    for (const int code : {-32700, -32600, -32602, error_header_mismatch,
                           error_missing_client_capability,
                           error_unsupported_protocol_version})
    {
        nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                                {"error", {{"code", code}, {"message", "bad"}}}};
        EXPECT_EQ(http_status_for(response, Era::Modern), 400) << "code " << code;
    }
}

TEST(HttpStatus, MapsInternalErrorsTo500)
{
    nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                            {"error", {{"code", -32603}, {"message", "boom"}}}};
    EXPECT_EQ(http_status_for(response, Era::Modern), 500);
}

// ── Additional envelope and metadata validation ─────────────────────────────

TEST_F(ProtocolTest, RejectsMissingJsonRpcField)
{
    nlohmann::json request{{"id", 1}, {"method", "tools/list"},
                           {"params", {{"_meta", make_meta()}}}};

    auto response = protocol_.handle_request(request, in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsNonStringJsonRpcField)
{
    nlohmann::json request{{"jsonrpc", 2}, {"id", 1}, {"method", "tools/list"},
                           {"params", {{"_meta", make_meta()}}}};

    auto response = protocol_.handle_request(request, in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsNonStringMethod)
{
    nlohmann::json request{{"jsonrpc", "2.0"}, {"id", 1}, {"method", 42},
                           {"params", {{"_meta", make_meta()}}}};

    auto response = protocol_.handle_request(request, in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsEmptyMethod)
{
    auto response = protocol_.handle_request(
        make_request("", {{"_meta", make_meta()}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32600);
}

TEST_F(ProtocolTest, NonObjectMetaIsServedAsLegacyEra)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", nlohmann::json::array()}}),
        in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_FALSE(response->body.contains("error"));
}

TEST_F(ProtocolTest, MetaWithoutProtocolVersionIsServedAsLegacyEra)
{
    // A foreign _meta key (OpenCode sends ai.opencode/sessionID) does not
    // make a request modern.
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", {{"query", "std::vector"}}},
        {"_meta", {{"ai.opencode/sessionID", "ses_abc123"}}}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_FALSE(response->body.contains("error"));
    EXPECT_EQ(captured_params_["arguments"]["query"], "std::vector");
}

TEST_F(ProtocolTest, RejectsNonObjectClientInfo)
{
    auto meta = make_meta();
    meta[meta_client_info] = "gtest";

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsNonObjectClientCapabilities)
{
    auto meta = make_meta();
    meta[meta_client_capabilities] = nlohmann::json::array();

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsNonStringName)
{
    nlohmann::json params{
        {"name", 7},
        {"arguments", {{"query", "std::vector"}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallWithoutArgumentsRejectsMissingQuery)
{
    nlohmann::json params{{"name", "cppreference-lookup"}, {"_meta", make_meta()}};

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ErrorResponsePreservesId)
{
    auto response = protocol_.handle_request(
        make_request("resources/list", {{"_meta", make_meta()}}, "abc"),
        in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["id"], "abc");
}

TEST(HttpStatus, MapsNonObjectResponseToOk)
{
    EXPECT_EQ(http_status_for(nlohmann::json::array(), Era::Modern), 200);
    EXPECT_EQ(http_status_for(nlohmann::json{{"jsonrpc", "2.0"}}, Era::Modern), 200);
    EXPECT_EQ(http_status_for(nlohmann::json{{"error", "not-an-object"}}, Era::Modern), 200);
}

TEST_F(ProtocolTest, NotificationsWithInvalidParamsGetNoResponse)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"method", "notifications/initialized"},
        {"params", nlohmann::json::array()}
    };

    auto response = protocol_.handle_request(request, in_process_ctx());

    EXPECT_FALSE(response.has_value());
}

// ── Legacy era: the initialize handshake used by OpenCode and most clients ───

TEST_F(ProtocolTest, LegacyInitializeEchoesEachSupportedRevision)
{
    for (const auto* version : legacy_protocol_versions)
    {
        auto response = protocol_.handle_request(
            make_request("initialize", {
                {"protocolVersion", version},
                {"capabilities", nlohmann::json::object()},
                {"clientInfo", {{"name", "opencode"}, {"version", "1"}}}
            }),
            in_process_ctx());

        ASSERT_TRUE(response.has_value());
        EXPECT_EQ(response->era, Era::Legacy) << version;
        EXPECT_EQ(response->body["result"]["protocolVersion"], version) << version;
    }
}

TEST_F(ProtocolTest, LegacyInitializeAnswersLatestWhenRevisionUnsupported)
{
    auto response = protocol_.handle_request(
        make_request("initialize", {
            {"protocolVersion", "2024-11-05"},
            {"capabilities", nlohmann::json::object()},
            {"clientInfo", {{"name", "old-client"}, {"version", "1"}}}
        }),
        in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->body["result"]["protocolVersion"], "2025-11-25");
}

TEST_F(ProtocolTest, LegacyInitializeRequiresProtocolVersion)
{
    auto response = protocol_.handle_request(
        make_request("initialize", {{"capabilities", nlohmann::json::object()}}),
        in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_EQ(response->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, LegacyInitializeResultShape)
{
    auto response = protocol_.handle_request(
        make_request("initialize", {{"protocolVersion", "2025-06-18"}}),
        in_process_ctx());

    ASSERT_TRUE(response.has_value());
    const auto& result = response->body["result"];
    EXPECT_EQ(result["capabilities"]["tools"]["listChanged"], false);
    EXPECT_EQ(result["serverInfo"]["name"], "cppreference-mcp");
    EXPECT_TRUE(result.contains("instructions"));
    // Fields that only exist in the modern era must not leak into legacy.
    EXPECT_FALSE(result.contains("resultType"));
    EXPECT_FALSE(result.contains("_meta"));
    EXPECT_FALSE(result.contains("supportedVersions"));
    EXPECT_FALSE(result.contains("ttlMs"));
}

TEST_F(ProtocolTest, LegacyToolsListOmitsModernFields)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", nlohmann::json::object()), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    const auto& result = response->body["result"];
    EXPECT_EQ(result["tools"][0]["name"], "cppreference-lookup");
    EXPECT_EQ(result["tools"][0]["inputSchema"]["required"][0], "query");
    EXPECT_FALSE(result.contains("resultType"));
    EXPECT_FALSE(result.contains("ttlMs"));
    EXPECT_FALSE(result.contains("cacheScope"));
    EXPECT_FALSE(result.contains("_meta"));
}

TEST_F(ProtocolTest, LegacyToolsCallStripsModernFields)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", {{"query", "std::vector"}}}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    const auto& result = response->body["result"];
    EXPECT_EQ(result["content"][0]["text"], "ok");
    EXPECT_FALSE(result.contains("resultType"));
    EXPECT_FALSE(result.contains("_meta"));
}

TEST_F(ProtocolTest, LegacyToolsCallStillValidatesArguments)
{
    auto unknown_tool = protocol_.handle_request(
        make_request("tools/call", {{"name", "nope"}, {"arguments", {{"query", "x"}}}}),
        in_process_ctx());
    ASSERT_TRUE(unknown_tool.has_value());
    EXPECT_EQ(unknown_tool->body["error"]["code"], -32602);

    auto no_query = protocol_.handle_request(
        make_request("tools/call", {{"name", "cppreference-lookup"}}), in_process_ctx());
    ASSERT_TRUE(no_query.has_value());
    EXPECT_EQ(no_query->body["error"]["code"], -32602);
}

TEST_F(ProtocolTest, LegacyUnknownMethodIsMethodNotFound)
{
    // server/discover does not exist in the legacy era.
    for (const auto* method : {"server/discover", "resources/list", "prompts/list"})
    {
        auto response = protocol_.handle_request(
            make_request(method, nlohmann::json::object()), in_process_ctx());

        ASSERT_TRUE(response.has_value());
        EXPECT_EQ(response->era, Era::Legacy) << method;
        EXPECT_EQ(response->body["error"]["code"], -32601) << method;
    }
}

TEST_F(ProtocolTest, LegacyPingReturnsEmptyResult)
{
    auto response = protocol_.handle_request(
        make_request("ping", nlohmann::json::object()), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_TRUE(response->body["result"].is_object());
    EXPECT_TRUE(response->body["result"].empty());
}

TEST_F(ProtocolTest, LegacyOverHttpNeedsNoMirroredHeaders)
{
    // OpenCode's legacy handshake sends no Mcp-Method/Mcp-Name headers.
    RequestContext ctx;
    ctx.http = true;

    auto response = protocol_.handle_request(
        make_request("initialize", {{"protocolVersion", "2025-11-25"}}), ctx);

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_FALSE(response->body.contains("error"));
}

TEST_F(ProtocolTest, LegacyInitializeIsNotRejectedAsUnknownMethod)
{
    // Regression: a modern-shaped request is required for -32601 on initialize;
    // the handshake form must negotiate instead.
    auto response = protocol_.handle_request(
        make_request("initialize", {{"protocolVersion", "2025-11-25"}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_FALSE(response->body.contains("error"));
}


// ── Era detection and legacy status mapping ──────────────────────────────────

TEST(EraTest, DetectsModernMetaByProtocolVersionKey)
{
    EXPECT_TRUE(carries_modern_meta(nlohmann::json{{"_meta", make_meta()}}));
    EXPECT_TRUE(carries_modern_meta(nlohmann::json{
        {"_meta", {{meta_protocol_version, nlohmann::json("not-the-right-type")}}}
    }));
    EXPECT_FALSE(carries_modern_meta(nlohmann::json::object()));
    EXPECT_FALSE(carries_modern_meta(nlohmann::json{{"_meta", nlohmann::json::array()}}));
    EXPECT_FALSE(carries_modern_meta(nlohmann::json{
        {"_meta", {{"ai.opencode/sessionID", "ses_abc123"}}}
    }));
}

TEST(HttpStatus, LegacyErrorsUseOkStatus)
{
    // A handshake-era client treats any non-2xx reply as a transport failure
    // and never reads the JSON-RPC error body.
    for (const int code : {-32601, -32602, -32603, error_header_mismatch,
                           error_unsupported_protocol_version})
    {
        nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                                {"error", {{"code", code}, {"message", "bad"}}}};
        EXPECT_EQ(http_status_for(response, Era::Legacy), 200) << "code " << code;
    }
}

TEST(HttpStatus, LegacyFramingErrorsStillUseBadRequest)
{
    for (const int code : {-32700, -32600})
    {
        nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                                {"error", {{"code", code}, {"message", "bad"}}}};
        EXPECT_EQ(http_status_for(response, Era::Legacy), 400) << "code " << code;
    }
}

// ── Regression: the full handshake sequence OpenCode sends by default ────────

TEST_F(ProtocolTest, LegacyHandshakeSequenceSucceedsEndToEnd)
{
    RequestContext ctx;
    ctx.http = true;  // legacy clients mirror nothing beyond the version header

    // 1. initialize
    auto initialize = protocol_.handle_request(
        make_request("initialize", {
            {"protocolVersion", "2025-11-25"},
            {"capabilities", nlohmann::json::object()},
            {"clientInfo", {{"name", "opencode"}, {"version", "1"}}}
        }, 0),
        ctx);
    ASSERT_TRUE(initialize.has_value());
    EXPECT_EQ(initialize->era, Era::Legacy);
    EXPECT_EQ(initialize->body["result"]["protocolVersion"], "2025-11-25");
    EXPECT_EQ(http_status_for(initialize->body, initialize->era), 200);

    // 2. notifications/initialized — no response body
    auto initialized = protocol_.handle_request(
        nlohmann::json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}, ctx);
    EXPECT_FALSE(initialized.has_value());

    // 3. tools/list
    auto list = protocol_.handle_request(
        make_request("tools/list", nlohmann::json::object(), 1), ctx);
    ASSERT_TRUE(list.has_value());
    EXPECT_FALSE(list->body.contains("error"));
    EXPECT_EQ(list->body["result"]["tools"][0]["name"], "cppreference-lookup");

    // 4. tools/call, including OpenCode's session _meta
    auto call = protocol_.handle_request(
        make_request("tools/call", {
            {"name", "cppreference-lookup"},
            {"arguments", {{"query", "std::vector"}}},
            {"_meta", {{"ai.opencode/sessionID", "ses_abc123"}}}
        }, 2),
        ctx);
    ASSERT_TRUE(call.has_value());
    EXPECT_FALSE(call->body.contains("error"));
    EXPECT_EQ(call->body["result"]["content"][0]["text"], "ok");

    // 5. a rejected call still reaches the client as JSON-RPC, not as a
    //    transport failure: legacy clients discard non-2xx bodies entirely.
    auto rejected = protocol_.handle_request(
        make_request("tools/call", {{"name", "cppreference-lookup"}}, 3), ctx);
    ASSERT_TRUE(rejected.has_value());
    EXPECT_EQ(rejected->body["error"]["code"], -32602);
    EXPECT_EQ(http_status_for(rejected->body, rejected->era), 200);
}

TEST_F(ProtocolTest, ModernPingReturnsEmptyResult)
{
    auto response = protocol_.handle_request(
        make_request("ping", {{"_meta", make_meta()}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Modern);
    EXPECT_TRUE(response->body["result"].empty());
}

TEST_F(ProtocolTest, LegacyToolHandlerExceptionBecomesInternalError)
{
    Protocol failing{[](const nlohmann::json&) -> nlohmann::json {
        throw std::runtime_error("legacy boom");
    }};

    auto response = failing.handle_request(
        make_request("tools/call", {
            {"name", "cppreference-lookup"},
            {"arguments", {{"query", "std::vector"}}}
        }),
        in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_EQ(response->body["error"]["code"], -32603);
    EXPECT_NE(response->body["error"]["message"].get<std::string>().find("legacy boom"),
              std::string::npos);
    // The error still reaches a handshake-era client as readable JSON-RPC.
    EXPECT_EQ(http_status_for(response->body, response->era), 200);
}

// ── Era tagging for pre-dispatch failures ───────────────────────────────────

TEST_F(ProtocolTest, FramingErrorsReportAnUnknownEra)
{
    // None of these bodies names a revision, so no era was chosen. Claiming one
    // would make the HTTP status depend on an era the request never asked for.
    const std::vector<nlohmann::json> malformed = {
        nlohmann::json::array(),
        nlohmann::json{{"jsonrpc", "1.0"}, {"id", 1}, {"method", "ping"}},
        nlohmann::json{{"jsonrpc", "2.0"}, {"id", 1}}
    };

    for (const auto& request : malformed)
    {
        auto response = protocol_.handle_request(request, in_process_ctx());

        ASSERT_TRUE(response.has_value());
        EXPECT_EQ(response->body["error"]["code"], -32600);
        EXPECT_EQ(response->era, Era::Unknown);
        // Both mappings answer 400, whichever era a transport assumes.
        EXPECT_EQ(http_status_for(response->body, response->era), 400);
    }
}

TEST_F(ProtocolTest, InvalidParamsStillKnowItsEra)
{
    // params cannot hold _meta, so the request is legacy by definition rather
    // than by absence of evidence.
    auto response = protocol_.handle_request(
        nlohmann::json{{"jsonrpc", "2.0"}, {"id", 7}, {"method", "ping"}, {"params", 5}},
        in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Legacy);
    EXPECT_EQ(http_status_for(response->body, response->era), 200);
}

TEST(HttpStatus, FramingCodesIgnoreTheEra)
{
    for (const int code : {-32700, -32600})
    {
        for (const auto era : {Era::Modern, Era::Legacy, Era::Unknown})
        {
            const nlohmann::json response{
                {"jsonrpc", "2.0"}, {"id", 1}, {"error", {{"code", code}, {"message", "bad"}}}
            };
            EXPECT_EQ(http_status_for(response, era), 400) << "code " << code;
        }
    }
}

TEST(HttpStatus, UnknownEraUsesTheStrictMapping)
{
    struct Case
    {
        int code;
        int status;
    };

    // Anything beyond a framing code that reaches an unknown era keeps the
    // strict mapping: the 200 accommodation belongs to handshake-era clients.
    for (const Case& item : {Case{-32601, 404}, Case{-32602, 400}, Case{-32603, 500},
                             Case{error_header_mismatch, 400}})
    {
        const nlohmann::json response{
            {"jsonrpc", "2.0"}, {"id", 1}, {"error", {{"code", item.code}, {"message", "x"}}}
        };
        EXPECT_EQ(http_status_for(response, Era::Unknown), item.status) << item.code;
    }
}

// ── Version lists: advertised revisions versus every served revision ────────

TEST(VersionLists, DiscoverAdvertisesOnlyTheStatelessRevision)
{
    const auto advertised = Protocol::discover_result()["supportedVersions"];

    ASSERT_TRUE(advertised.is_array());
    ASSERT_EQ(advertised.size(), 1u);
    EXPECT_EQ(advertised[0], mcp_protocol_version);
}

TEST_F(ProtocolTest, UnsupportedRevisionErrorListsEveryServedRevision)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta("1900-01-01")}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ(response->era, Era::Modern);
    EXPECT_EQ(response->body["error"]["code"], error_unsupported_protocol_version);
    const auto supported = response->body["error"]["data"]["supported"];

    ASSERT_EQ(supported.size(), 1 + legacy_protocol_versions.size());
    EXPECT_EQ(supported[0], mcp_protocol_version);
    for (const auto* legacy : legacy_protocol_versions)
    {
        EXPECT_NE(std::find(supported.begin(), supported.end(), nlohmann::json(legacy)),
                  supported.end()) << legacy;
    }

    for (size_t i = 0; i < supported.size(); ++i)
    {
        const auto duplicate = std::find(supported.begin() + i + 1, supported.end(), supported[i]);
        EXPECT_EQ(duplicate, supported.end()) << "duplicate " << supported[i];
    }
}

TEST_F(ProtocolTest, AdvertisedRevisionsAreASubsetOfTheServedRevisions)
{
    const auto advertised = Protocol::discover_result()["supportedVersions"];
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta("1900-01-01")}}), in_process_ctx());

    ASSERT_TRUE(response.has_value());
    const auto supported = response->body["error"]["data"]["supported"];

    // discover must never promise a revision the -32022 payload refuses.
    for (const auto& version : advertised)
    {
        EXPECT_NE(std::find(supported.begin(), supported.end(), version), supported.end())
            << version;
    }
}
