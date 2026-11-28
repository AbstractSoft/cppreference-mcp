#ifndef CPPREFERENCE_SECTION_HPP
#define CPPREFERENCE_SECTION_HPP

#include <cstddef>
#include <string>

namespace cppreference::parser
{
    // One markdown section of a converted page: the heading line index, the last
    // line that belongs to it, the heading text, and whether that text marks the
    // section as navigation or boilerplate.
    //
    // is_noise is decided once, when the section is found, and read back wherever
    // the trimmer needs it -- the first version recomputed it at each use site.
    // The members are initialised so a default-constructed Section can never be
    // read as if it held a real range.
    struct Section
    {
        std::size_t start_line = 0;
        std::size_t end_line = 0;
        std::string heading;
        bool is_noise = false;
    };
} // namespace cppreference::parser

#endif // CPPREFERENCE_SECTION_HPP
