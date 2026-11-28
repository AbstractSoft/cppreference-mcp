#include "config.hpp"

#include "configuration.hpp"

#include <stdexcept>
#include <string>

namespace cppreference::config
{
    namespace
    {
        // Every bound is size_t to match the config fields: comparing a signed
        // field against an unsigned bound would convert the field and let an
        // out-of-range value through.
        //
        // Upper bounds are not optional. nlohmann converts a negative JSON
        // number into a huge size_t instead of rejecting it, so a field with a
        // lower bound only would silently accept a negative setting.
        constexpr size_t min_ttl_seconds = 1;
        constexpr size_t max_ttl_seconds = 86400;
        constexpr size_t min_max_size_mb = 1;
        constexpr size_t max_max_size_mb = 1024;
        constexpr size_t min_timeout_seconds = 1;
        constexpr size_t max_timeout_seconds = 3600;
        constexpr size_t min_retry_delay_ms = 1;
        constexpr size_t max_retry_delay_ms = 60000;
        constexpr size_t min_max_retries = 1;
        constexpr size_t max_max_retries = 10;
        constexpr size_t min_thread_pool_size = 1;
        constexpr size_t max_thread_pool_size = 256;
        constexpr size_t min_http_port = 1024;
        constexpr size_t max_http_port = 65535;

        void require_range(const size_t value, const size_t min_value, const size_t max_value,
                           const std::string_view field)
        {
            if (value < min_value || value > max_value)
            {
                throw std::runtime_error(
                    std::string{field} + " must be between " + std::to_string(min_value) + " and " + std::to_string(
                        max_value));
            }
        }
    } // namespace

    Config::Config(const std::string_view config_path)
    {
        const configuration::Configuration cfg{std::string{config_path}};
        app_config_.cache = cfg.get<CacheConfig>("cache");
        app_config_.client = cfg.get<ClientConfig>("client");
        app_config_.content = cfg.get<ContentConfig>("content");
        app_config_.server = cfg.get<ServerConfig>("server");

        require_range(app_config_.cache.default_ttl_seconds, min_ttl_seconds, max_ttl_seconds,
                      "cache.default_ttl_seconds");
        require_range(app_config_.cache.max_size_mb, min_max_size_mb, max_max_size_mb, "cache.max_size_mb");

        require_range(app_config_.client.timeout_seconds, min_timeout_seconds, max_timeout_seconds,
                      "client.timeout_seconds");
        require_range(app_config_.client.rate_limit_retry_delay_ms, min_retry_delay_ms, max_retry_delay_ms,
                      "client.rate_limit_retry_delay_ms");
        require_range(app_config_.client.max_retries, min_max_retries, max_max_retries, "client.max_retries");

        require_range(app_config_.server.thread_pool_size, min_thread_pool_size, max_thread_pool_size,
                      "server.thread_pool_size");

        // Every bound is positive, including the port. Port 0 used to select
        // stdio mode, so that transport is no longer reachable from
        // configuration; see Server::run().
        require_range(app_config_.server.http_port, min_http_port, max_http_port, "server.http_port");
    }
} // namespace cppreference::config
