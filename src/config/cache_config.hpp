#ifndef CPPREFERENCE_CACHE_CONFIG_HPP
#define CPPREFERENCE_CACHE_CONFIG_HPP

#include <cstddef>
#include <string>

#include "field_reflection.hpp"

namespace cppreference::config
{
    // Defaults for these fields live in config.cpp, next to the bounds they have
    // to agree with; Config seeds them into the document before the read.
    struct CacheConfig : Reflectable<CacheConfig>
    {
        bool enabled;
        std::string path;
        size_t default_ttl_seconds;
        size_t max_size_mb;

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
} // namespace cppreference::config

#endif // CPPREFERENCE_CACHE_CONFIG_HPP
