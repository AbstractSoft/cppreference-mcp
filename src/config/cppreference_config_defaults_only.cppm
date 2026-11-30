export module cppreference.config:defaults_only;

namespace cppreference::config
{
    // Selects the Config construction that reads no file at all. A server started
    // without a config.json gets every default, which is exactly what an empty
    // document produces, so the two paths cannot drift apart.
    export struct DefaultsOnly
    {
    };
} // namespace cppreference::config
