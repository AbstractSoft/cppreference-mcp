module;

#include <cstddef>
#include <tuple>

export module cppreference.config:server_config;

import configuration;

namespace cppreference::config
{
    // Defaults for these fields live in the implementation unit, next to the bounds
    // they have to agree with; Config seeds them into the document before the read.
    export struct ServerConfig
    {
        size_t thread_pool_size;
        unsigned int http_port;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{.name = "thread_pool_size", .ptr = &ServerConfig::thread_pool_size},
                configuration::field{.name = "http_port", .ptr = &ServerConfig::http_port}
            };
        }
    };
} // namespace cppreference::config
