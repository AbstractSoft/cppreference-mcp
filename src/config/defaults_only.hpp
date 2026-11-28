#ifndef CPPREFERENCE_DEFAULTS_ONLY_HPP
#define CPPREFERENCE_DEFAULTS_ONLY_HPP

namespace cppreference::config
{
    // Selects the Config construction that reads no file at all. A server started
    // without a config.json gets every default, which is exactly what an empty
    // document produces, so the two paths cannot drift apart.
    struct DefaultsOnly
    {
    };
} // namespace cppreference::config

#endif // CPPREFERENCE_DEFAULTS_ONLY_HPP
