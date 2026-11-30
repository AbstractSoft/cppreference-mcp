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
#include "server/http_policy.hpp"

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>

using namespace cppreference::server::http_policy;

namespace
{
    constexpr std::uint64_t body_limit = 1024 * 1024;

    RequestHeaders valid_headers()
    {
        return RequestHeaders{
            .method = "POST",
            .accept = "application/json, text/event-stream",
            .content_type = "application/json",
            .transfer_encoding = "",
            .has_content_length = true,
            .content_length = 42,
            .max_body_bytes = body_limit
        };
    }
} // namespace

TEST(HttpPolicy, AcceptsAWellFormedRequest)
{
    const Verdict verdict = check_request(valid_headers());
    EXPECT_TRUE(verdict);
    EXPECT_EQ(verdict.status, status_ok);
}

TEST(HttpPolicy, AcceptsWildcardAcceptHeader)
{
    // A client that sends */* is deferring the encoding choice to us. It used
    // to be rejected with a bare text body, which made such clients unusable.
    auto headers = valid_headers();
    headers.accept = "*/*";
    EXPECT_TRUE(check_request(headers));
}

TEST(HttpPolicy, AcceptsBothMediaTypesInEitherOrder)
{
    auto headers = valid_headers();
    headers.accept = "text/event-stream, application/json";
    EXPECT_TRUE(check_request(headers));
}

TEST(HttpPolicy, RejectsMissingEventStream)
{
    auto headers = valid_headers();
    headers.accept = "application/json";
    const Verdict verdict = check_request(headers);
    EXPECT_FALSE(verdict);
    EXPECT_EQ(verdict.status, status_not_acceptable);
    EXPECT_EQ(verdict.jsonrpc_code, invalid_request);
}

TEST(HttpPolicy, RejectsMissingAcceptHeader)
{
    auto headers = valid_headers();
    headers.accept = "";
    const Verdict verdict = check_request(headers);
    EXPECT_FALSE(verdict);
    EXPECT_EQ(verdict.status, status_not_acceptable);
}

TEST(HttpPolicy, RejectsNonPostMethods)
{
    auto headers = valid_headers();
    headers.method = "GET";
    const Verdict verdict = check_request(headers);
    EXPECT_FALSE(verdict);
    EXPECT_EQ(verdict.status, status_method_not_allowed);
}

TEST(HttpPolicy, RejectsWrongContentType)
{
    auto headers = valid_headers();
    headers.content_type = "text/plain";
    const Verdict verdict = check_request(headers);
    EXPECT_FALSE(verdict);
    EXPECT_EQ(verdict.status, status_bad_request);
}

TEST(HttpPolicy, RejectsChunkedTransferEncodingRegardlessOfCase)
{
    // cpp-httplib does not apply payload_max_length to chunked bodies, so a
    // chunked request could otherwise buffer an unbounded amount of memory.
    for (const std::string encoding : {"chunked", "Chunked", "gzip, CHUNKED"})
    {
        auto headers = valid_headers();
        headers.transfer_encoding = encoding;
        const Verdict verdict = check_request(headers);
        EXPECT_FALSE(verdict) << encoding;
        EXPECT_EQ(verdict.status, status_length_required) << encoding;
    }
}

TEST(HttpPolicy, RejectsBodyWithoutContentLength)
{
    auto headers = valid_headers();
    headers.has_content_length = false;
    headers.content_length = 0;
    const Verdict verdict = check_request(headers);
    EXPECT_FALSE(verdict);
    EXPECT_EQ(verdict.status, status_length_required);
}

TEST(HttpPolicy, RejectsOversizedContentLength)
{
    auto headers = valid_headers();
    headers.content_length = body_limit + 1;
    const Verdict verdict = check_request(headers);
    EXPECT_FALSE(verdict);
    EXPECT_EQ(verdict.status, status_payload_too_large);
}

TEST(HttpPolicy, AcceptsBodyExactlyAtTheLimit)
{
    auto headers = valid_headers();
    headers.content_length = body_limit;
    EXPECT_TRUE(check_request(headers));
}

TEST(HttpPolicy, RejectionsCarryAParseableJsonRpcBody)
{
    auto headers = valid_headers();
    headers.method = "GET";

    const nlohmann::json body = check_request(headers).body();
    ASSERT_TRUE(body.is_object());
    EXPECT_EQ(body.at("jsonrpc"), "2.0");
    EXPECT_TRUE(body.at("id").is_null());
    ASSERT_TRUE(body.contains("error"));
    EXPECT_EQ(body.at("error").at("code"), invalid_request);
    EXPECT_FALSE(body.at("error").at("message").get<std::string>().empty());
}
