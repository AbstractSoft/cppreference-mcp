/*
 * cppreference MCP server
 *
 * Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

module;

#include <cstddef>
#include <string>

export module cppreference.parser:section;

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
    export struct Section
    {
        std::size_t start_line = 0;
        std::size_t end_line = 0;
        std::string heading;
        bool is_noise = false;
    };
} // namespace cppreference::parser
