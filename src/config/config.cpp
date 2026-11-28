#include "config.hpp"

#include "configuration.hpp"

#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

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

        // Defaults for every key a config file may leave out. They sit here,
        // next to the bounds they have to satisfy, rather than on the config
        // structs: a struct field is a plain value, and the reader starts from
        // a freshly constructed one, so a default written on the struct is easy
        // to lose and hard to trace. apply_defaults() puts them into the
        // document before the read.
        constexpr bool default_cache_enabled = true;
        constexpr const char* default_cache_path = "./cache.db";
        constexpr size_t default_ttl_seconds = 300;
        constexpr size_t default_max_size_mb = 50;

        constexpr const char* default_base_url = "https://en.cppreference.com";
        constexpr size_t default_timeout_seconds = 10;
        constexpr size_t default_retry_delay_ms = 1000;
        constexpr size_t default_max_retries = 3;

        constexpr bool default_dump_files = false;

        constexpr size_t default_thread_pool_size = 10;
        constexpr unsigned int default_http_port = 8082;

        // A default outside its own range would be a startup failure that no
        // config file could write away, so it is a build error instead.
        static_assert(default_ttl_seconds >= min_ttl_seconds && default_ttl_seconds <= max_ttl_seconds);
        static_assert(default_max_size_mb >= min_max_size_mb && default_max_size_mb <= max_max_size_mb);
        static_assert(default_timeout_seconds >= min_timeout_seconds &&
                      default_timeout_seconds <= max_timeout_seconds);
        static_assert(default_retry_delay_ms >= min_retry_delay_ms &&
                      default_retry_delay_ms <= max_retry_delay_ms);
        static_assert(default_max_retries >= min_max_retries && default_max_retries <= max_max_retries);
        static_assert(default_thread_pool_size >= min_thread_pool_size &&
                      default_thread_pool_size <= max_thread_pool_size);
        static_assert(default_http_port >= min_http_port && default_http_port <= max_http_port);

        // configuration leaves an absent key at whatever the object already
        // holds. Seeding the document is what makes that "whatever" the default
        // above instead of zero: the file wins wherever it speaks, and a default
        // fills only what it left out. A missing section is created too, so a
        // file that says nothing about "cache" still starts.
        void set_if_absent(configuration::Configuration& cfg, const std::string_view key,
                           const nlohmann::json& value)
        {
            if (!cfg.has(key))
            {
                cfg.set(key, value);
            }
        }

        void apply_defaults(configuration::Configuration& cfg)
        {
            set_if_absent(cfg, "cache.enabled", default_cache_enabled);
            set_if_absent(cfg, "cache.path", default_cache_path);
            set_if_absent(cfg, "cache.default_ttl_seconds", default_ttl_seconds);
            set_if_absent(cfg, "cache.max_size_mb", default_max_size_mb);

            set_if_absent(cfg, "client.base_url", default_base_url);
            set_if_absent(cfg, "client.timeout_seconds", default_timeout_seconds);
            set_if_absent(cfg, "client.rate_limit_retry_delay_ms", default_retry_delay_ms);
            set_if_absent(cfg, "client.max_retries", default_max_retries);

            set_if_absent(cfg, "content.dump_files", default_dump_files);

            set_if_absent(cfg, "server.thread_pool_size", default_thread_pool_size);
            set_if_absent(cfg, "server.http_port", default_http_port);
        }
    } // namespace

    Config::Config(const std::string_view config_path)
    {
        configuration::Configuration cfg{std::string{config_path}};
        apply_defaults(cfg);
        load_and_validate(cfg);
    }

    Config::Config(const DefaultsOnly)
    {
        // Default-constructed: an empty document, which apply_defaults() fills
        // completely. Nothing is read from disk, so a missing file cannot fail
        // here the way a named path can.
        configuration::Configuration cfg;
        apply_defaults(cfg);
        load_and_validate(cfg);
    }

    void Config::load_and_validate(const configuration::Configuration& cfg)
    {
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
