module;

#include <tuple>

export module cppreference.config:application_config;

import configuration;

import :cache_config;
import :client_config;
import :content_config;
import :server_config;

namespace cppreference::config
{
    // The whole document, as four sections. Held by value inside Config, so its
    // members are assigned by the loader before anyone can read them.
    //
    // Config reads the four sections by name rather than binding this struct, so
    // fields() is here for a reader who wants the whole document in one call — the
    // library binds nested types through it, one section per key.
    export struct ApplicationConfig
    {
        CacheConfig cache;
        ClientConfig client;
        ContentConfig content;
        ServerConfig server;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{.name = "cache", .ptr = &ApplicationConfig::cache},
                configuration::field{.name = "client", .ptr = &ApplicationConfig::client},
                configuration::field{.name = "content", .ptr = &ApplicationConfig::content},
                configuration::field{.name = "server", .ptr = &ApplicationConfig::server}
            };
        }
    };
} // namespace cppreference::config
