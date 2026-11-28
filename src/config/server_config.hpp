#ifndef CPPREFERENCE_SERVER_CONFIG_HPP
#define CPPREFERENCE_SERVER_CONFIG_HPP

#include <cstddef>

#include "field_reflection.hpp"

namespace cppreference::config
{
    // Defaults for these fields live in config.cpp, next to the bounds they have
    // to agree with; Config seeds them into the document before the read.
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
} // namespace cppreference::config

#endif // CPPREFERENCE_SERVER_CONFIG_HPP
