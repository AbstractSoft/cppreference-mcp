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

// libFuzzer entry point for the markdown converter.
//
// Why this function and no other: convert_html_to_markdown() is std::string in,
// std::string out, with no network, no filesystem, no clock and no configuration. A
// pure function of a byte buffer is the whole requirement for a fuzz target, and
// everything the server does with a page runs through it.
//
// What it looks for. The build carries AddressSanitizer and UndefinedBehaviorSanitizer
// (see ENABLE_FUZZING in CMakeLists.txt), so the primary signal is a crash, a leak
// reported at exit, or UB inside the converter, inside html_md, or inside gumbo below
// it. A second signal comes from the fuzzer itself: an input that makes one call take
// longer than -timeout is reported as a hang, which is how a quadratic pass over a
// pathological row would surface.
//
// What it is not: a security boundary. The input in production comes from
// en.cppreference.com over HTTPS, and a failed conversion costs one lookup. The value
// here is that HTML from a documentation site is written by hand, at scale, and the
// shapes it takes are not the shapes our passes were tuned against. Every shape the
// suite knows came from eight pages someone fetched by hand; this explores the rest.
//
// Triage: the fuzzer writes the offending bytes to a file and minimises them. Reproduce
// with `cppreference-mcp-fuzz <that-file>`, add the input to fuzz/seeds/ if it is
// representative, and add the expected output to tests/parser_tests.cpp so it stays
// fixed. Then decide whether the defect is ours to repair in a pass or upstream's to
// fix in html_md, which is where the two known defects already live.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

import cppreference.parser;

namespace
{
    // A page on cppreference.com is 10 KB to 1 MB of HTML. Past this, an input is the
    // fuzzer growing size rather than shape, and the work spent on it buys nothing:
    // every pass here is linear or worse in the number of lines, and one extra megabyte
    // of filler adds one more iteration of the same code path.
    constexpr std::size_t max_input_bytes = 8U * 1024U * 1024U;

    // The converter is documented as stateless -- concurrent calls on one Converter
    // keep their state on the stack -- and the validity passes are plain functions of
    // the text. So the same bytes must produce the same markdown twice, in the same
    // process, with nothing between them.
    //
    // This is the check the sanitizers cannot make. Reading uninitialized memory, or
    // leaving a scratch buffer set between calls, is invisible to ASan on this
    // platform (MemorySanitizer does not run here), and it shows up exactly as it
    // would on a user's machine: a page converted one way on the first request and a
    // different way on the second.
    void require_deterministic(const std::string& html, const std::string& first)
    {
        const std::string second = cppreference::parser::convert_html_to_markdown(html);

        if (first != second)
        {
            std::fprintf(stderr,
                         "convert_html_to_markdown is not deterministic for %zu input bytes\n",
                         html.size());
            std::abort();
        }
    }
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (size > max_input_bytes)
    {
        return 0;
    }

    const std::string html(reinterpret_cast<const char*>(data), size);

    const std::string markdown = cppreference::parser::convert_html_to_markdown(html);

    require_deterministic(html, markdown);

    return 0;
}
