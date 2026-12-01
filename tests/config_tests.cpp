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

// The config layer is a module: the loader and the four section structs all
// arrive through this import.
import cppreference.config;

#include "gtest/gtest.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <type_traits>

using cppreference::config::CacheConfig;
using cppreference::config::ClientConfig;
using cppreference::config::Config;
using cppreference::config::ConfigError;
using cppreference::config::ServerConfig;

namespace
{
    std::string base_document()
    {
        return R"({
            "cache": { "enabled": true, "path": "./t.db", "default_ttl_seconds": 300, "max_size_mb": 50 },
            "client": { "base_url": "https://en.cppreference.com", "timeout_seconds": 30,
                        "rate_limit_retry_delay_ms": 1000, "max_retries": 3 },
            "content": { "dump_files": false },
            "server": { "thread_pool_size": 10, "http_port": 8082 }
        })";
    }

    // One field of one section overridden; everything else stays valid, so a
    // rejection can only be about the field under test.
    std::string with_value(const std::string& section, const std::string& field, const nlohmann::json& value)
    {
        auto document = nlohmann::json::parse(base_document());
        document[section][field] = value;
        return document.dump();
    }

    // std::filesystem::unique_path() is not implemented in Apple libc++, so
    // names come from a process-local counter instead.
    std::filesystem::path temp_config_path()
    {
        static std::atomic<int> counter{0};
        return std::filesystem::temp_directory_path() /
            ("cppreference-mcp-config-" + std::to_string(counter++) + ".json");
    }

    // A config file on disk that deletes itself when the enclosing expression
    // ends, so a test cannot leak one.
    class TempConfig
    {
    public:
        explicit TempConfig(const std::string& body)
            : path_{temp_config_path()}
        {
            std::ofstream stream{path_};
            stream << body;
        }

        ~TempConfig()
        {
            std::filesystem::remove(path_);
        }

        TempConfig(const TempConfig&) = delete;
        TempConfig& operator=(const TempConfig&) = delete;
        TempConfig(TempConfig&&) = delete;
        TempConfig& operator=(TempConfig&&) = delete;

        [[nodiscard]] std::string path() const
        {
            return path_.string();
        }

    private:
        std::filesystem::path path_;
    };

    void expect_rejects(const std::string& body, const std::string& expected_in_message)
    {
        const TempConfig file{body};

        try
        {
            Config{file.path()};
            FAIL() << "expected a rejected value for " << expected_in_message;
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_NE(std::string{error.what()}.find(expected_in_message), std::string::npos) << error.what();
        }
    }

    void expect_accepts(const std::string& body)
    {
        const TempConfig file{body};
        EXPECT_NO_THROW(Config{file.path()});
    }
} // namespace

// The validation bounds are size_t. If a field ever reverts to a signed type
// the comparisons start converting silently and the meaning of validation
// changes with them, so the types are pinned at compile time.
TEST(ConfigTypes, ValidatedFieldsAreUnsigned)
{
    static_assert(std::is_same_v<decltype(CacheConfig::default_ttl_seconds), std::size_t>);
    static_assert(std::is_same_v<decltype(CacheConfig::max_size_mb), std::size_t>);
    static_assert(std::is_same_v<decltype(ClientConfig::timeout_seconds), std::size_t>);
    static_assert(std::is_same_v<decltype(ClientConfig::rate_limit_retry_delay_ms), std::size_t>);
    static_assert(std::is_same_v<decltype(ClientConfig::max_retries), std::size_t>);
    static_assert(std::is_same_v<decltype(ServerConfig::thread_pool_size), std::size_t>);
    SUCCEED();
}

// A value the bounds refuse is this layer's own failure, so it reports its own type:
// the caller reads which key to fix off the exception instead of out of a message, and
// there is no return value from the constructor to check for it.
TEST(ConfigTest, ABoundRefusingAValueThrowsConfigError)
{
    const TempConfig file{R"({ "cache": { "max_size_mb": 0 } })"};

    try
    {
        Config{file.path()};
        FAIL() << "expected ConfigError for a value below its bound";
    }
    catch (const ConfigError& error)
    {
        EXPECT_EQ(error.key(), "cache.max_size_mb");
        EXPECT_NE(std::string{error.what()}.find("must be between 1 and 1024"), std::string::npos)
            << error.what();
    }
}

TEST(ConfigTypes, ConfigErrorIsARuntimeError)
{
    // main()'s handler catches std::runtime_error, which is what lets a bad value end
    // startup the same way a document that does not parse does.
    static_assert(std::is_base_of_v<std::runtime_error, ConfigError>);
    SUCCEED();
}

TEST(ConfigTest, ReadsAValidDocument)
{
    const TempConfig file{base_document()};

    const Config cfg{file.path()};
    EXPECT_TRUE(cfg.get_cache_config().enabled);
    EXPECT_EQ(cfg.get_cache_config().default_ttl_seconds, 300u);
    EXPECT_EQ(cfg.get_cache_config().max_size_mb, 50u);
    EXPECT_EQ(cfg.get_client_config().timeout_seconds, 30u);
    EXPECT_EQ(cfg.get_client_config().max_retries, 3u);
    EXPECT_EQ(cfg.get_server_config().thread_pool_size, 10u);
    EXPECT_EQ(cfg.get_server_config().http_port, 8082u);
}

TEST(ConfigTest, AcceptsBothRangeEdges)
{
    expect_accepts(R"({
        "cache": { "enabled": true, "path": "./t.db", "default_ttl_seconds": 1, "max_size_mb": 1 },
        "client": { "base_url": "https://en.cppreference.com", "timeout_seconds": 1,
                    "rate_limit_retry_delay_ms": 1, "max_retries": 1 },
        "content": { "dump_files": false },
        "server": { "thread_pool_size": 1, "http_port": 1024 }
    })");

    expect_accepts(R"({
        "cache": { "enabled": true, "path": "./t.db", "default_ttl_seconds": 86400, "max_size_mb": 1024 },
        "client": { "base_url": "https://en.cppreference.com", "timeout_seconds": 3600,
                    "rate_limit_retry_delay_ms": 60000, "max_retries": 10 },
        "content": { "dump_files": false },
        "server": { "thread_pool_size": 256, "http_port": 65535 }
    })");
}

// ── Lower bounds ─────────────────────────────────────────────────────────────

TEST(ConfigTest, RejectsZeroTtl)
{
    expect_rejects(with_value("cache", "default_ttl_seconds", 0), "cache.default_ttl_seconds");
}

TEST(ConfigTest, RejectsZeroMaxSizeMb)
{
    expect_rejects(with_value("cache", "max_size_mb", 0), "cache.max_size_mb");
}

TEST(ConfigTest, RejectsZeroTimeout)
{
    expect_rejects(with_value("client", "timeout_seconds", 0), "client.timeout_seconds");
}

TEST(ConfigTest, RejectsZeroRetryDelay)
{
    expect_rejects(with_value("client", "rate_limit_retry_delay_ms", 0), "client.rate_limit_retry_delay_ms");
}

TEST(ConfigTest, RejectsZeroThreadPoolSize)
{
    expect_rejects(with_value("server", "thread_pool_size", 0), "server.thread_pool_size");
}

// ── Upper bounds ─────────────────────────────────────────────────────────────

TEST(ConfigTest, RejectsTtlAboveRange)
{
    expect_rejects(with_value("cache", "default_ttl_seconds", 86401), "cache.default_ttl_seconds");
}

TEST(ConfigTest, RejectsMaxSizeMbAboveRange)
{
    expect_rejects(with_value("cache", "max_size_mb", 1025), "cache.max_size_mb");
}

TEST(ConfigTest, RejectsTimeoutAboveRange)
{
    expect_rejects(with_value("client", "timeout_seconds", 3601), "client.timeout_seconds");
}

TEST(ConfigTest, RejectsRetryDelayAboveRange)
{
    expect_rejects(with_value("client", "rate_limit_retry_delay_ms", 60001), "client.rate_limit_retry_delay_ms");
}

TEST(ConfigTest, RejectsMaxRetriesAboveRange)
{
    expect_rejects(with_value("client", "max_retries", 11), "client.max_retries");
}

TEST(ConfigTest, RejectsThreadPoolSizeAboveRange)
{
    expect_rejects(with_value("server", "thread_pool_size", 257), "server.thread_pool_size");
}

TEST(ConfigTest, RejectsPortAboveMaximum)
{
    expect_rejects(with_value("server", "http_port", 70000), "server.http_port");
}

TEST(ConfigTest, RejectsPrivilegedPort)
{
    expect_rejects(with_value("server", "http_port", 80), "server.http_port");
}

TEST(ConfigTest, RejectsZeroHttpPort)
{
    // Port 0 used to select stdio mode. The stdio transport is gone and every
    // bound is positive, so 0 is rejected like any other out-of-range value.
    expect_rejects(with_value("server", "http_port", 0), "server.http_port");
}

TEST(ConfigTest, RejectsZeroMaxRetries)
{
    expect_rejects(with_value("client", "max_retries", 0), "client.max_retries");
}

TEST(ConfigTest, RejectsPortBelowPrivilegedFloor)
{
    expect_rejects(with_value("server", "http_port", 1023), "server.http_port");
}

// ── Negative values ──────────────────────────────────────────────────────────
//
// A negative number never reaches an unsigned field. The library checks that a
// number fits the target integer type before it converts, so the read fails with
// "-5 does not fit the target integer type", naming the key it was reading and
// the field inside it. Before that check existed the value wrapped to a huge
// size_t and only the upper bound of each range caught it, which is how these
// seven settings were protected; the bound still guards the too-large positive,
// so it stays. Either way the promise these tests pin is the end-to-end one: a
// negative setting is rejected before the server starts.

TEST(ConfigTest, RejectsNegativeTtl)
{
    expect_rejects(with_value("cache", "default_ttl_seconds", -5), "key 'cache': field 'default_ttl_seconds'");
}

TEST(ConfigTest, RejectsNegativeMaxSizeMb)
{
    expect_rejects(with_value("cache", "max_size_mb", -1), "key 'cache': field 'max_size_mb'");
}

TEST(ConfigTest, RejectsNegativeTimeoutSeconds)
{
    // Regression: this once wrapped to a huge timeout and passed, with the
    // library converting blindly and our check having a lower bound only.
    expect_rejects(with_value("client", "timeout_seconds", -5), "key 'client': field 'timeout_seconds'");
}

TEST(ConfigTest, RejectsNegativeRetryDelayMs)
{
    // Regression: this exact value was accepted and the server started anyway.
    expect_rejects(with_value("client", "rate_limit_retry_delay_ms", -100), "key 'client': field 'rate_limit_retry_delay_ms'");
}

TEST(ConfigTest, RejectsNegativeMaxRetries)
{
    expect_rejects(with_value("client", "max_retries", -1), "key 'client': field 'max_retries'");
}

TEST(ConfigTest, RejectsNegativeThreadPoolSize)
{
    expect_rejects(with_value("server", "thread_pool_size", -1), "key 'server': field 'thread_pool_size'");
}

TEST(ConfigTest, RejectsNegativeHttpPort)
{
    // http_port is the one unsigned int among the seven: the fit is checked
    // against the field's own type, so -1 is refused for the same reason.
    expect_rejects(with_value("server", "http_port", -1), "key 'server': field 'http_port'");
}

// ── Numbers outside what an integer can hold ────────────────────────────────
//
// 1e300 is a legal JSON number and no integer type holds it. Reading it into a
// 64-bit integer used to be undefined behavior that saturated to INT64_MAX on
// arm64, arriving as -1 with only our lower bound left to stop it. The library
// checks the range before converting now, and these assertions match that
// specific message rather than any rejection: "does not fit a 64-bit integer" is
// proof the conversion was refused, where falling back to the old behavior would
// surface as our own range text instead. Both messages are the observed ones,
// captured from a run on 2026-11-30:
//
//   key 'cache': field 'default_ttl_seconds': configuration: number does not fit a 64-bit integer
//   key 'server': field 'http_port': configuration: number does not fit a 64-bit integer
TEST(ConfigTest, RejectsFloatBeyondAnyIntegerRange)
{
    expect_rejects(R"({ "cache": { "default_ttl_seconds": 1e300 } })", "does not fit a 64-bit integer");
    expect_rejects(R"({ "server": { "http_port": 1e300 } })", "does not fit a 64-bit integer");
}

// ── Defaults for keys the file leaves out ────────────────────────────────────
//
// The default values are member initializers on the section structs, and the file
// overwrites only the keys it names. These tests are what keeps the merge honest:
// a key that stopped keeping its initializer shows up here as zero, false or empty.

TEST(ConfigTest, EmptyDocumentUsesEveryDefault)
{
    const Config cfg{TempConfig{"{}"}.path()};

    EXPECT_TRUE(cfg.get_cache_config().enabled);
    EXPECT_EQ(cfg.get_cache_config().path, "./cache.db");
    EXPECT_EQ(cfg.get_cache_config().default_ttl_seconds, 300u);
    EXPECT_EQ(cfg.get_cache_config().max_size_mb, 50u);

    EXPECT_EQ(cfg.get_client_config().base_url, "https://en.cppreference.com");
    EXPECT_EQ(cfg.get_client_config().timeout_seconds, 10u);
    EXPECT_EQ(cfg.get_client_config().rate_limit_retry_delay_ms, 1000u);
    EXPECT_EQ(cfg.get_client_config().max_retries, 3u);

    EXPECT_FALSE(cfg.get_content_config().dump_files);

    EXPECT_EQ(cfg.get_server_config().thread_pool_size, 10u);
    EXPECT_EQ(cfg.get_server_config().http_port, 8082u);
}

TEST(ConfigTest, MissingSectionsUseTheirDefaults)
{
    // A section the file never mentions is not an error: every leaf in it falls
    // back to its default.
    const Config cfg{TempConfig{R"({ "server": { "http_port": 9000 } })"}.path()};

    EXPECT_EQ(cfg.get_server_config().http_port, 9000u);
    EXPECT_EQ(cfg.get_server_config().thread_pool_size, 10u);
    EXPECT_EQ(cfg.get_cache_config().default_ttl_seconds, 300u);
    EXPECT_EQ(cfg.get_client_config().max_retries, 3u);
}

TEST(ConfigTest, MissingFieldInsideASectionUsesItsDefault)
{
    auto document = nlohmann::json::parse(base_document());
    document["cache"].erase("max_size_mb");
    document["client"].erase("base_url");

    const Config cfg{TempConfig{document.dump()}.path()};

    EXPECT_EQ(cfg.get_cache_config().max_size_mb, 50u);
    EXPECT_EQ(cfg.get_client_config().base_url, "https://en.cppreference.com");
    // Sibling keys the file did write are untouched by the seeding.
    EXPECT_EQ(cfg.get_cache_config().default_ttl_seconds, 300u);
    EXPECT_EQ(cfg.get_cache_config().path, "./t.db");
}

TEST(ConfigTest, SectionWrittenAsNullIsRejected)
{
    // The key is present, so no default is seeded into it, and null is not a
    // bool. The failure must not be papered over by the default. The library
    // names the failing member and the key that led to it, so the message reads
    // "key 'cache': field 'enabled': configuration: expected a boolean, found null".
    expect_rejects(with_value("cache", "enabled", nullptr), "field 'enabled'");
}

TEST(ConfigTest, NonObjectSectionIsRejected)
{
    expect_rejects(R"({ "cache": 5 })", "cache");
}

// ── Starting with no config file at all ──────────────────────────────────────
namespace
{
    // Every accessor, compared field by field. A new config field has to join
    // this list, which is the point: the no-file path and the empty-document
    // path must agree on all of it, not on whichever fields a test happens to
    // mention.
    void expect_same_config(const Config& left, const Config& right)
    {
        EXPECT_EQ(left.get_cache_config().enabled, right.get_cache_config().enabled);
        EXPECT_EQ(left.get_cache_config().path, right.get_cache_config().path);
        EXPECT_EQ(left.get_cache_config().default_ttl_seconds,
                  right.get_cache_config().default_ttl_seconds);
        EXPECT_EQ(left.get_cache_config().max_size_mb, right.get_cache_config().max_size_mb);

        EXPECT_EQ(left.get_client_config().base_url, right.get_client_config().base_url);
        EXPECT_EQ(left.get_client_config().timeout_seconds, right.get_client_config().timeout_seconds);
        EXPECT_EQ(left.get_client_config().rate_limit_retry_delay_ms,
                  right.get_client_config().rate_limit_retry_delay_ms);
        EXPECT_EQ(left.get_client_config().max_retries, right.get_client_config().max_retries);

        EXPECT_EQ(left.get_content_config().dump_files, right.get_content_config().dump_files);

        EXPECT_EQ(left.get_server_config().thread_pool_size,
                  right.get_server_config().thread_pool_size);
        EXPECT_EQ(left.get_server_config().http_port, right.get_server_config().http_port);
    }
} // namespace

TEST(ConfigTest, NoFileGivesExactlyWhatAnEmptyDocumentGives)
{
    const Config from_empty_document{TempConfig{"{}"}.path()};
    const Config without_file{};

    expect_same_config(without_file, from_empty_document);
    expect_same_config(without_file, Config{});
}

TEST(ConfigTest, DefaultsAreAValidConfiguration)
{
    // Config() runs the same bounds check a file value goes through, so a default
    // that drifted out of its range fails here rather than reaching the server.
    EXPECT_NO_THROW(Config{});
}

TEST(ConfigTest, NamedConfigFileMustExist)
{
    // Only the absence of the *searched* path falls back to defaults. A path
    // handed over explicitly is a promise, and a typo in it has to fail loudly
    // rather than start an unconfigured server.
    const auto absent = temp_config_path();
    EXPECT_THROW(Config{absent.string()}, std::runtime_error);
}
