#include "config.hpp"

#include "configuration.hpp"

#include <array>
#include <cstddef>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cppreference::config
{
    namespace
    {
        // One row per validated numeric setting: the key a config file may
        // leave out, the default that fills it, and the range a written value
        // has to land in. They share a row because they share a fate — a default
        // outside its own bounds is a startup failure no file can write away —
        // and keeping them apart across this file is how the three drift.
        //
        // Seeding, bounds checking and the error text all come from the same
        // row, so adding a setting is one line here plus one field in the
        // config structs.
        struct NumericSetting
        {
            std::string_view key;
            size_t default_value;
            size_t min_value;
            size_t max_value;
        };

        // Bounds are size_t to match the config fields: comparing a signed
        // field against an unsigned bound would convert the field and let an
        // out-of-range value through.
        //
        // Upper bounds are not optional. nlohmann converts a negative JSON
        // number into a huge size_t instead of rejecting it, so a row with a
        // lower bound only would silently accept a negative setting.
        constexpr std::array<NumericSetting, 7> numeric_settings = {
            {
                {.key = "cache.default_ttl_seconds", .default_value = 300, .min_value = 1, .max_value = 86400},
                {.key = "cache.max_size_mb", .default_value = 50, .min_value = 1, .max_value = 1024},
                {.key = "client.timeout_seconds", .default_value = 10, .min_value = 1, .max_value = 3600},
                {.key = "client.rate_limit_retry_delay_ms", .default_value = 1000, .min_value = 1, .max_value = 60000},
                // The floor of 1 means retries cannot be disabled from configuration.
                {.key = "client.max_retries", .default_value = 3, .min_value = 1, .max_value = 10},
                {.key = "server.thread_pool_size", .default_value = 10, .min_value = 1, .max_value = 256},
                // Port 0 used to select stdio mode. That transport is gone, so this
                // floor is a privileged-port guard and 0 is rejected like any other
                // out-of-range value; see Server::run().
                {.key = "server.http_port", .default_value = 8082, .min_value = 1024, .max_value = 65535}
            }
        };

        // Defaults for the settings nothing validates. They sit with the table
        // above so that every value a missing key can take is written down in
        // one place, in this file, and nowhere on the config structs.
        constexpr bool default_cache_enabled = true;
        constexpr const char* default_cache_path = "./cache.db";
        constexpr const char* default_base_url = "https://en.cppreference.com";
        constexpr bool default_dump_files = false;

        // Same argument the static_asserts used to make, but over the table, so
        // a new row cannot arrive without its default being checked against its
        // own range.
        consteval bool every_default_within_its_range()
        {
            for (const auto& setting : numeric_settings)
            {
                if (setting.default_value < setting.min_value || setting.default_value > setting.max_value)
                {
                    return false;
                }
            }
            return true;
        }

        static_assert(every_default_within_its_range(), "a config default is outside its own range");

        void require_range(const size_t value, const size_t min_value, const size_t max_value,
                           const std::string_view field)
        {
            if (value < min_value || value > max_value)
            {
                throw std::runtime_error(
                    std::format("{} must be between {} and {}", field, min_value, max_value));
            }
        }

        // configuration leaves an absent key at whatever the object already
        // holds, and the reader starts from a freshly constructed one. Seeding
        // the document is what makes that "whatever" the default instead of
        // zero: the file wins wherever it speaks, and a default fills only what
        // it left out. A missing section is created too, so a file that says
        // nothing about "cache" still starts.
        //
        // A template because Configuration::set() is one: forwarding the value's
        // type keeps nlohmann::json out of this file, whose only JSON contact is
        // through the configuration library.
        template <typename T>
        void set_if_absent(configuration::Configuration& cfg, const std::string_view key,
                           const T& value)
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
            set_if_absent(cfg, "client.base_url", default_base_url);
            set_if_absent(cfg, "content.dump_files", default_dump_files);

            for (const auto& setting : numeric_settings)
            {
                set_if_absent(cfg, setting.key, setting.default_value);
            }
        }

        void apply_ranges(const configuration::Configuration& cfg)
        {
            for (const auto& setting : numeric_settings)
            {
                // Read under the key rather than out of the config struct: the
                // table speaks key paths, and after apply_defaults() every row
                // has a value to read. The struct read runs first, so a value of
                // the wrong type is still reported against its field name.
                require_range(cfg.get<size_t>(setting.key), setting.min_value, setting.max_value,
                              setting.key);
            }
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

        apply_ranges(cfg);
    }
} // namespace cppreference::config
