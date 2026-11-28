#ifndef CPPREFERENCE_CONFIG_HPP
#define CPPREFERENCE_CONFIG_HPP

#include <string_view>

#include "application_config.hpp"
#include "defaults_only.hpp"

namespace cppreference::config
{
    // Loads config.json into ApplicationConfig and validates every value it read.
    //
    // The section structs live beside their siblings in their own headers --
    // cache_config.hpp, client_config.hpp, content_config.hpp, server_config.hpp,
    // application_config.hpp -- and carry no default values: those are in
    // config.cpp, next to the bounds they must satisfy.
    //
    // This header deliberately names no type from the configuration library, and
    // no nlohmann type either: how the document is read is config.cpp's business,
    // so the four files that include this one do not have to know it exists.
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
        ApplicationConfig app_config_;
    };
} // namespace cppreference::config

#endif // CPPREFERENCE_CONFIG_HPP
