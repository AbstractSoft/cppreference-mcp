#ifndef CPPREFERENCE_APPLICATION_CONFIG_HPP
#define CPPREFERENCE_APPLICATION_CONFIG_HPP

#include "cache_config.hpp"
#include "client_config.hpp"
#include "content_config.hpp"
#include "field_reflection.hpp"
#include "server_config.hpp"

namespace cppreference::config
{
    // The whole document, as four sections. Held by value inside Config, so its
    // members are assigned by the loader before anyone can read them.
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
} // namespace cppreference::config

#endif // CPPREFERENCE_APPLICATION_CONFIG_HPP
