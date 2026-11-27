#include "gtest/gtest.h"
#include "server/protocol.hpp"

#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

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

    RequestContext stdio_ctx()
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
    auto response = protocol_.handle_request(nlohmann::json::array(), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32600);
    EXPECT_TRUE((*response)["id"].is_null());
}

TEST_F(ProtocolTest, RejectsWrongJsonRpcVersion)
{
    auto request = make_request("tools/list", {{"_meta", make_meta()}});
    request["jsonrpc"] = "1.0";

    auto response = protocol_.handle_request(request, stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsMissingMethod)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"id", 1},
        {"params", {{"_meta", make_meta()}}}
    };

    auto response = protocol_.handle_request(request, stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsNonObjectParams)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"id", 1},
        {"method", "tools/list"},
        {"params", nlohmann::json::array()}
    };

    auto response = protocol_.handle_request(request, stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsMissingParamsMeta)
{
    auto request = make_request("tools/list", nlohmann::json::object());

    auto response = protocol_.handle_request(request, stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsNonStringProtocolVersion)
{
    auto meta = make_meta();
    meta[meta_protocol_version] = 42;

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsUnsupportedProtocolVersion)
{
    auto meta = make_meta("2025-11-25");

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], error_unsupported_protocol_version);
    EXPECT_EQ((*response)["error"]["data"]["requested"], "2025-11-25");
    EXPECT_EQ((*response)["error"]["data"]["supported"][0], mcp_protocol_version);
}

TEST_F(ProtocolTest, RejectsMissingClientInfo)
{
    auto meta = make_meta();
    meta.erase(meta_client_info);

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsMissingClientCapabilities)
{
    auto meta = make_meta();
    meta.erase(meta_client_capabilities);

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

// ── Streamable HTTP header mirroring ────────────────────────────────────────

TEST_F(ProtocolTest, RequiresProtocolVersionHeaderOverHttp)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        RequestContext{true, "", "tools/list", ""});

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RejectsProtocolVersionHeaderMismatch)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        RequestContext{true, "2025-11-25", "tools/list", ""});

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RequiresMcpMethodHeaderOverHttp)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        RequestContext{true, mcp_protocol_version, "", ""});

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RejectsMcpMethodHeaderMismatch)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", make_meta()}}),
        http_ctx("tools/call"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RequiresMcpNameHeaderForToolsCall)
{
    auto response = protocol_.handle_request(
        make_request("tools/call", make_tools_call_params()),
        http_ctx("tools/call"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], error_header_mismatch);
}

TEST_F(ProtocolTest, RejectsMcpNameHeaderMismatch)
{
    auto response = protocol_.handle_request(
        make_request("tools/call", make_tools_call_params()),
        http_ctx("tools/call", "some-other-tool"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], error_header_mismatch);
}

// ── Method dispatch ─────────────────────────────────────────────────────────

TEST_F(ProtocolTest, InitializeIsMethodNotFound)
{
    auto response = protocol_.handle_request(
        make_request("initialize", {{"_meta", make_meta()}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32601);
}

TEST_F(ProtocolTest, DiscoverReturnsRequiredFields)
{
    auto response = protocol_.handle_request(
        make_request("server/discover", {{"_meta", make_meta()}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    const auto& result = (*response)["result"];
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
        make_request("tools/list", {{"_meta", make_meta()}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    const auto& result = (*response)["result"];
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
        make_request("resources/list", {{"_meta", make_meta()}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32601);
}

TEST_F(ProtocolTest, NotificationsGetNoResponse)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"method", "notifications/initialized"}
    };

    auto response = protocol_.handle_request(request, stdio_ctx());

    EXPECT_FALSE(response.has_value());
}

// ── tools/call validation ───────────────────────────────────────────────────

TEST_F(ProtocolTest, ToolsCallRequiresName)
{
    nlohmann::json params{{"_meta", make_meta()}};

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsUnknownTool)
{
    nlohmann::json params{
        {"name", "other-tool"},
        {"arguments", {{"query", "std::vector"}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsNonObjectArguments)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", nlohmann::json::array()},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRequiresQuery)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", nlohmann::json::object()},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsNonStringQuery)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", {{"query", 42}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsEmptyQuery)
{
    nlohmann::json params{
        {"name", "cppreference-lookup"},
        {"arguments", {{"query", ""}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallInvokesHandler)
{
    auto response = protocol_.handle_request(
        make_request("tools/call", make_tools_call_params()),
        http_ctx("tools/call", "cppreference-lookup"));

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["result"]["content"][0]["text"], "ok");
    EXPECT_EQ((*response)["result"]["resultType"], "complete");
    EXPECT_EQ(captured_params_["arguments"]["query"], "std::vector");
}

TEST_F(ProtocolTest, ToolHandlerExceptionBecomesInternalError)
{
    Protocol failing{[](const nlohmann::json&) -> nlohmann::json {
        throw std::runtime_error("boom");
    }};

    auto response = failing.handle_request(
        make_request("tools/call", make_tools_call_params()), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32603);
    EXPECT_NE((*response)["error"]["message"].get<std::string>().find("boom"),
              std::string::npos);
}

// ── HTTP status mapping ─────────────────────────────────────────────────────

TEST(HttpStatus, MapsResultsToOk)
{
    nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1}, {"result", {{"ok", true}}}};
    EXPECT_EQ(http_status_for(response), 200);
}

TEST(HttpStatus, MapsMethodNotFoundTo404)
{
    nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                            {"error", {{"code", -32601}, {"message", "nope"}}}};
    EXPECT_EQ(http_status_for(response), 404);
}

TEST(HttpStatus, MapsClientErrorsTo400)
{
    for (const int code : {-32700, -32600, -32602, error_header_mismatch,
                           error_missing_client_capability,
                           error_unsupported_protocol_version})
    {
        nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                                {"error", {{"code", code}, {"message", "bad"}}}};
        EXPECT_EQ(http_status_for(response), 400) << "code " << code;
    }
}

TEST(HttpStatus, MapsInternalErrorsTo500)
{
    nlohmann::json response{{"jsonrpc", "2.0"}, {"id", 1},
                            {"error", {{"code", -32603}, {"message", "boom"}}}};
    EXPECT_EQ(http_status_for(response), 500);
}

// ── Additional envelope and metadata validation ─────────────────────────────

TEST_F(ProtocolTest, RejectsMissingJsonRpcField)
{
    nlohmann::json request{{"id", 1}, {"method", "tools/list"},
                           {"params", {{"_meta", make_meta()}}}};

    auto response = protocol_.handle_request(request, stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsNonStringJsonRpcField)
{
    nlohmann::json request{{"jsonrpc", 2}, {"id", 1}, {"method", "tools/list"},
                           {"params", {{"_meta", make_meta()}}}};

    auto response = protocol_.handle_request(request, stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsNonStringMethod)
{
    nlohmann::json request{{"jsonrpc", "2.0"}, {"id", 1}, {"method", 42},
                           {"params", {{"_meta", make_meta()}}}};

    auto response = protocol_.handle_request(request, stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsEmptyMethod)
{
    auto response = protocol_.handle_request(
        make_request("", {{"_meta", make_meta()}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32600);
}

TEST_F(ProtocolTest, RejectsNonObjectMeta)
{
    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", nlohmann::json::array()}}),
        stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsNonObjectClientInfo)
{
    auto meta = make_meta();
    meta[meta_client_info] = "gtest";

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, RejectsNonObjectClientCapabilities)
{
    auto meta = make_meta();
    meta[meta_client_capabilities] = nlohmann::json::array();

    auto response = protocol_.handle_request(
        make_request("tools/list", {{"_meta", meta}}), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallRejectsNonStringName)
{
    nlohmann::json params{
        {"name", 7},
        {"arguments", {{"query", "std::vector"}}},
        {"_meta", make_meta()}
    };

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ToolsCallWithoutArgumentsRejectsMissingQuery)
{
    nlohmann::json params{{"name", "cppreference-lookup"}, {"_meta", make_meta()}};

    auto response = protocol_.handle_request(
        make_request("tools/call", params), stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["error"]["code"], -32602);
}

TEST_F(ProtocolTest, ErrorResponsePreservesId)
{
    auto response = protocol_.handle_request(
        make_request("resources/list", {{"_meta", make_meta()}}, "abc"),
        stdio_ctx());

    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)["id"], "abc");
}

TEST(HttpStatus, MapsNonObjectResponseToOk)
{
    EXPECT_EQ(http_status_for(nlohmann::json::array()), 200);
    EXPECT_EQ(http_status_for(nlohmann::json{{"jsonrpc", "2.0"}}), 200);
    EXPECT_EQ(http_status_for(nlohmann::json{{"error", "not-an-object"}}), 200);
}

TEST_F(ProtocolTest, NotificationsWithInvalidParamsGetNoResponse)
{
    nlohmann::json request{
        {"jsonrpc", "2.0"},
        {"method", "notifications/initialized"},
        {"params", nlohmann::json::array()}
    };

    auto response = protocol_.handle_request(request, stdio_ctx());

    EXPECT_FALSE(response.has_value());
}
