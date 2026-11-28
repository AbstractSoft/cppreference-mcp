#ifndef CPPREFERENCE_CONFIG_HPP
#define CPPREFERENCE_CONFIG_HPP

#include "field_reflection.hpp"
#include <string>
#include <string_view>
#include <tuple>

namespace configuration
{
    class Configuration;
} // namespace configuration

namespace cppreference::config
{
    // These structs carry no default values. Every default lives in config.cpp
    // next to the validation bounds it has to agree with, and Config writes each
    // one into the document before the reflectable read, so a field is always
    // assigned and never left to stand in for a default.
    struct CacheConfig : Reflectable<CacheConfig>
    {
        bool enabled;
        std::string path;
        size_t default_ttl_seconds;
        size_t max_size_mb;

        static constexpr auto fields()
        {
            return std::tuple{
                Field{.name = "enabled", .ptr = &CacheConfig::enabled},
                Field{.name = "path", .ptr = &CacheConfig::path},
                Field{.name = "default_ttl_seconds", .ptr = &CacheConfig::default_ttl_seconds},
                Field{.name = "max_size_mb", .ptr = &CacheConfig::max_size_mb}
            };
        }
    };

    struct ClientConfig : Reflectable<ClientConfig>
    {
        std::string base_url;
        size_t timeout_seconds;
        size_t rate_limit_retry_delay_ms;
        size_t max_retries;

        static constexpr auto fields()
        {
            return std::tuple{
                Field{.name = "base_url", .ptr = &ClientConfig::base_url},
                Field{.name = "timeout_seconds", .ptr = &ClientConfig::timeout_seconds},
                Field{.name = "rate_limit_retry_delay_ms", .ptr = &ClientConfig::rate_limit_retry_delay_ms},
                Field{.name = "max_retries", .ptr = &ClientConfig::max_retries}
            };
        }
    };

    struct ContentConfig : Reflectable<ContentConfig>
    {
        bool dump_files;

        static constexpr auto fields()
        {
            return std::tuple{
                Field{.name = "dump_files", .ptr = &ContentConfig::dump_files}
            };
        }
    };

    struct ServerConfig : Reflectable<ServerConfig>
    {
        size_t thread_pool_size;
        unsigned int http_port;

        static constexpr auto fields()
        {
            return std::tuple{
                Field{.name = "thread_pool_size", .ptr = &ServerConfig::thread_pool_size},
                Field{.name = "http_port", .ptr = &ServerConfig::http_port}
            };
        }
    };

    struct ApplicationConfig : Reflectable<ApplicationConfig>
    {
        CacheConfig cache;
        ClientConfig client;
        ContentConfig content;
        ServerConfig server;

        static constexpr auto fields()
        {
            return std::tuple{
                Field{.name = "cache", .ptr = &ApplicationConfig::cache},
                Field{.name = "client", .ptr = &ApplicationConfig::client},
                Field{.name = "content", .ptr = &ApplicationConfig::content},
                Field{.name = "server", .ptr = &ApplicationConfig::server}
            };
        }
    };

    // Selects the construction that reads no file at all. A server started
    // without a config.json gets every default, which is exactly what an empty
    // document produces, so the two paths cannot drift apart.
    struct DefaultsOnly
    {
    };

    class Config
    {
    public:
        // Throws if the file is missing or unparseable: a path that was named
        // explicitly is a promise about that file, not a hint.
        explicit Config(std::string_view config_path);

        // No file. Every section and key falls back to its default in
        // config.cpp; the defaults are validated like any file value.
        explicit Config(DefaultsOnly);

        ~Config() = default;
        Config(const Config&) = default;
        Config& operator=(const Config&) = default;
        Config(Config&&) = default;
        Config& operator=(Config&&) = default;

        [[nodiscard]] const CacheConfig& get_cache_config() const { return app_config_.cache; }
        [[nodiscard]] const ClientConfig& get_client_config() const { return app_config_.client; }
        [[nodiscard]] const ContentConfig& get_content_config() const { return app_config_.content; }
        [[nodiscard]] const ServerConfig& get_server_config() const { return app_config_.server; }

    private:
        // Shared by both ctors once a document exists: seeds the defaults into
        // it, reads the sections, then validates every value the read produced.
        void load_and_validate(const configuration::Configuration& cfg);

        ApplicationConfig app_config_;
    };
} // namespace cppreference::config

#endif // CPPREFERENCE_CONFIG_HPP
