#ifndef CPPREFERENCE_CONFIG_HPP
#define CPPREFERENCE_CONFIG_HPP

#include "field_reflection.hpp"
#include <string>
#include <string_view>
#include <tuple>

namespace cppreference::config
{
    struct CacheConfig : Reflectable<CacheConfig>
    {
        bool enabled = true;
        std::string path = "./cache.db";
        size_t default_ttl_seconds = 300;
        size_t max_size_mb = 50;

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
        std::string base_url = "https://en.cppreference.com";
        size_t timeout_seconds = 10;
        size_t rate_limit_retry_delay_ms = 1000;
        size_t max_retries = 3;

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
        bool dump_files = false;

        static constexpr auto fields()
        {
            return std::tuple{
                Field{.name = "dump_files", .ptr = &ContentConfig::dump_files}
            };
        }
    };

    struct ServerConfig : Reflectable<ServerConfig>
    {
        size_t thread_pool_size = 10;
        unsigned int http_port = 8082;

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

    class Config
    {
    public:
        explicit Config(std::string_view config_path);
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
        ApplicationConfig app_config_;
    };
} // namespace cppreference::config

#endif // CPPREFERENCE_CONFIG_HPP
