#ifndef CPPREFERENCE_NUMERIC_SETTING_HPP
#define CPPREFERENCE_NUMERIC_SETTING_HPP

#include <cstddef>
#include <string_view>

namespace cppreference::config
{
    // One validated numeric setting: the key a config file may leave out, the
    // default that fills it, and the range a written value has to land in.
    //
    // They share a type because they share a fate -- a default outside its own
    // bounds is a startup failure no file can write away. Keeping the three
    // together is what lets the seeding, the bounds check and the error text all
    // come from one row instead of three places that can disagree.
    //
    // Bounds are size_t to match the config fields: comparing a signed field
    // against an unsigned bound would convert the field and let an out-of-range
    // value through. Upper bounds are not optional either: nlohmann turns a
    // negative JSON number into a huge size_t instead of rejecting it, so a row
    // with a lower bound only would silently accept a negative setting.
    struct NumericSetting
    {
        std::string_view key;
        size_t default_value;
        size_t min_value;
        size_t max_value;
    };
} // namespace cppreference::config

#endif // CPPREFERENCE_NUMERIC_SETTING_HPP
