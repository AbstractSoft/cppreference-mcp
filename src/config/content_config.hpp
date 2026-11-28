#ifndef CPPREFERENCE_CONTENT_CONFIG_HPP
#define CPPREFERENCE_CONTENT_CONFIG_HPP

#include "field_reflection.hpp"

namespace cppreference::config
{
    // Default for this field lives in config.cpp, next to the other defaults.
    struct ContentConfig : Reflectable<ContentConfig>
    {
        bool dump_files;

        static constexpr auto fields()
        {
            return std::tuple{
                Field{.name = "dump_files", .ptr = &ContentConfig::dump_files}
            };
        }
    };
} // namespace cppreference::config

#endif // CPPREFERENCE_CONTENT_CONFIG_HPP
