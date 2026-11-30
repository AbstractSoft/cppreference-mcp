module;

#include <tuple>

export module cppreference.config:content_config;

import configuration;

namespace cppreference::config
{
    // Default for this field lives in the implementation unit, next to the other
    // defaults.
    export struct ContentConfig
    {
        bool dump_files;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{.name = "dump_files", .ptr = &ContentConfig::dump_files}
            };
        }
    };
} // namespace cppreference::config
