#ifndef CPPREFERENCE_CLIENT_CONFIG_HPP
#define CPPREFERENCE_CLIENT_CONFIG_HPP

#include <cstddef>
#include <string>

#include "field_reflection.hpp"

namespace cppreference::config
{
    // Defaults for these fields live in config.cpp, next to the bounds they have
    // to agree with; Config seeds them into the document before the read.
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
} // namespace cppreference::config

#endif // CPPREFERENCE_CLIENT_CONFIG_HPP
