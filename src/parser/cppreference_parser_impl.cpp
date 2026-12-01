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

// Module implementation unit for cppreference.parser.
//
// converter.hpp — html_md, and gumbo behind it — is included here and nowhere else
// in the layer. The module interface names std::string and nothing from either
// library, so a consumer of the parser compiles with neither on its include path
// and instantiates none of their templates.

module;

#include "converter.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module cppreference.parser;

namespace cppreference::parser
{
    // Noise section headings (from end of page)
    static const std::vector<std::string> noise_section_keywords = {
        "See also",
        "External links",
        "References",
        "Categories",
        "Navigation",
        "Tools",
        "Views",
        "Actions",
        "Variants",
        "Search",
        "In other languages",
        "cppreference.com",
        "Namespaces",
        "Headers",
        "Macro definitions",
        "Utilities"
    };

    static std::string trim_string(const std::string& str)
    {
        const auto start = str.find_first_not_of(" \t\n\r\xc2\xa0");

        if (start == std::string::npos)
        {
            return {};
        }

        const auto end = str.find_last_not_of(" \t\n\r\xc2\xa0");

        return str.substr(start, end - start + 1);
    }

    static std::string to_lower(const std::string& str)
    {
        std::string result = str;

        std::ranges::transform(result, result.begin(),
                               [](const unsigned char chr)
                               {
                                   return std::tolower(chr);
                               });

        return result;
    }

    static bool is_noise_section(const std::string& heading)
    {
        std::string lower_heading = to_lower(heading);

        for (const auto& keyword : noise_section_keywords)
        {
            if (lower_heading.find(to_lower(keyword)) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

    std::string fix_cpp_spacing(const std::string& input)
    {
        std::string result = input;
        // Keywords that can be prefixes of English words: only fix before uppercase
        auto strict_keywords = std::vector<std::string>{"template", "class"};
        // Keywords that are unlikely to prefix English words: fix before any alpha
        auto loose_keywords = std::vector<std::string>{"namespace", "using", "typedef"};

        for (const auto& kw : strict_keywords)
        {
            auto kw_len = kw.size();
            size_t pos = 0;
            while ((pos = result.find(kw, pos)) != std::string::npos)
            {
                bool valid_start = (pos == 0) ||
                    (!std::isalnum(static_cast<unsigned char>(result[pos - 1])));
                bool needs_space = (pos + kw_len < result.size()) &&
                    std::isupper(static_cast<unsigned char>(result[pos + kw_len]));
                if (valid_start && needs_space)
                {
                    result.insert(pos + kw_len, " ");
                    pos += kw_len + 1;
                }
                else
                {
                    pos += kw_len;
                }
            }
        }

        for (const auto& kw : loose_keywords)
        {
            auto kw_len = kw.size();
            size_t pos = 0;
            while ((pos = result.find(kw, pos)) != std::string::npos)
            {
                bool valid_start = (pos == 0) ||
                    (!std::isalnum(static_cast<unsigned char>(result[pos - 1])));
                bool needs_space = (pos + kw_len < result.size()) &&
                    std::isalpha(static_cast<unsigned char>(result[pos + kw_len]));
                if (valid_start && needs_space)
                {
                    result.insert(pos + kw_len, " ");
                    pos += kw_len + 1;
                }
                else
                {
                    pos += kw_len;
                }
            }
        }

        return result;
    }

    std::string fix_urls(const std::string& input)
    {
        std::string result = input;
        size_t pos = 0;
        while ((pos = result.find("(<", pos)) != std::string::npos)
        {
            if (pos + 2 < result.size() && result[pos + 2] == '/')
            {
                result.replace(pos, 2, "(<https://www.cppreference.com");
                pos += 31;
            }
            else
            {
                pos += 2;
            }
        }
        return result;
    }

    namespace
    {
        // The escaped LaTeX that cppreference leaves in the markdown: the \( \)
        // wrapper with its backslashes doubled by the HTML pass, and the
        // \scriptsize prefix the MathJax helper puts on the opening one.
        //
        // Spelled once, in one syntax, because the body below repeated them: the
        // opening fragment was written out three times, the closing wrapper four,
        // and that wrapper's length five times as the literal 3 -- once as
        // `end + 3`, once as `end - pos + 4`, which is the same three plus a
        // separator nobody said out loud.
        constexpr std::string_view latex_open = R"(\\()";
        constexpr std::string_view latex_close = R"(\\))";
        constexpr std::string_view latex_scriptsize = R"(\\(\\scriptsize)";

        // The alphabet of a LaTeX fragment: the letters of \scriptsize, \cdot and
        // \log, the O and N of a complexity class, digits, and the punctuation
        // between them. A line whose every character is in here carries no prose of
        // its own. The test was a chain of 30 comparisons in which 't' appeared twice.
        constexpr std::string_view latex_alphabet = R"(\()scriptsize ON^.lo-0123456789)";
    } // namespace

    static std::vector<std::string> split_lines(const std::string& text)
    {
        std::vector<std::string> lines;
        std::istringstream stream(text);
        std::string line;

        while (std::getline(stream, line))
        {
            lines.push_back(line);
        }

        return lines;
    }

    static std::string join_lines(const std::vector<std::string>& lines)
    {
        std::string text;

        for (size_t i = 0; i < lines.size(); ++i)
        {
            text += lines[i];

            if (i + 1 < lines.size())
            {
                text += "\n";
            }
        }

        return text;
    }

    // getline has nothing left to return after the last newline, so split_lines does
    // not produce a trailing empty element and join_lines cannot restore one. A pass
    // that goes lines-and-back would otherwise delete the document's last byte, so it
    // re-adds what the input had.
    static std::string rejoin_like(const std::string& input, const std::vector<std::string>& lines)
    {
        std::string text = join_lines(lines);

        if (!input.empty() && input.back() == '\n' && (text.empty() || text.back() != '\n'))
        {
            text += '\n';
        }

        return text;
    }

    // Erase every occurrence of needle. The two standalone wrappers each carried
    // their own find/erase loop, identical except for what they searched for.
    static void erase_all(std::string& text, const std::string_view needle)
    {
        for (size_t pos = text.find(needle); pos != std::string::npos; pos = text.find(needle))
        {
            text.erase(pos, needle.size());
        }
    }

    // True when a line is nothing but an escaped LaTeX fragment, which is the one
    // case the pass deletes outright rather than strips: the rendered text the
    // reader wants stands on another line.
    //
    // Two shapes qualify, and both were written out before with the same two
    // containment tests above them -- a fragment with no spaces at all, or one with
    // spaces but no character outside the LaTeX alphabet.
    static bool is_only_latex(const std::string& line)
    {
        if (line.find(latex_scriptsize) == std::string::npos ||
            line.find(latex_close) == std::string::npos)
        {
            return false;
        }

        if (line.find(' ') == std::string::npos)
        {
            return true;
        }

        return std::all_of(line.begin(), line.end(), [](const char chr)
        {
            return latex_alphabet.find(chr) != std::string_view::npos;
        });
    }

    std::string fix_mathjax(const std::string& input)
    {
        std::vector<std::string> kept;

        for (const auto& line : split_lines(input))
        {
            if (!is_only_latex(trim_string(line)))
            {
                kept.push_back(line);
            }
        }

        std::vector<std::string> stripped;

        for (const auto& text_line : kept)
        {
            std::string line = text_line;

            // Remove the \( \scriptsize ... \) span and keep whatever text follows
            // the closing wrapper.
            size_t pos = 0;
            while ((pos = line.find(latex_scriptsize, pos)) != std::string::npos)
            {
                const size_t end = line.find(latex_close, pos + latex_scriptsize.size());

                if (end == std::string::npos)
                {
                    // Unterminated: leave the fragment and step past its opening.
                    pos += 2;
                    continue;
                }

                const size_t after = end + latex_close.size();

                if (after < line.size() && line[after] != ' ' && line[after] != '\n')
                {
                    // The rendered text butts against the wrapper with no separator,
                    // so only the LaTeX span goes. The scan resumes where the
                    // original resumed it -- past the erased span, into the text
                    // that follows it.
                    line.erase(pos, end - pos + latex_close.size());
                    pos = end - latex_close.size();
                }
                else
                {
                    // Here the single separator after the wrapper goes with it.
                    line.erase(pos, end - pos + latex_close.size() + 1);
                }
            }

            erase_all(line, latex_open);
            erase_all(line, latex_close);
            stripped.push_back(std::move(line));
        }

        // Rejoin a line that LaTeX removal cut in half: a fragment whose rendered
        // text ended on a digit or operator can leave its closing parenthesis
        // stranded on the next line.
        std::vector<std::string> joined;

        for (size_t i = 0; i < stripped.size(); ++i)
        {
            std::string line = stripped[i];
            const std::string trimmed = trim_string(line);

            if (i + 1 < stripped.size() && !trimmed.empty())
            {
                const char last_char = trimmed.back();
                const std::string next_trimmed = trim_string(stripped[i + 1]);

                if ((std::isdigit(static_cast<unsigned char>(last_char)) ||
                     std::isalpha(static_cast<unsigned char>(last_char)) ||
                     last_char == '^' || last_char == '(' || last_char == '.') &&
                    !next_trimmed.empty() && next_trimmed[0] == ')')
                {
                    line += next_trimmed;
                    ++i;
                }
            }

            joined.push_back(std::move(line));
        }

        return join_lines(joined);
    }

    // ── Markdown validity passes ────────────────────────────────────────────
    //
    // html_md opens a code block with `max_backticks + 1` backticks, which is ONE for
    // ordinary C++ -- a fence CommonMark does not recognise. Every example on
    // cppreference therefore arrived as loose text, where `#include <vector>` is a
    // heading and `std::atomic<T>` is inline HTML. The passes below repair that and
    // the other shapes the page dumps were producing. They are exported for the same
    // reason the fix_* passes above are: one repair at a time is testable, the whole
    // page is not.

    namespace
    {
        // True for html_md's broken fence: a line of one or two backticks alone. A
        // line of three or more is already a valid fence and is left as written.
        // '# ' and deeper: a space after the hashes is what makes it a heading
        // rather than a preprocessor directive, which is the whole difficulty here.
        bool is_heading_line(const std::string& line)
        {
            const std::string trimmed = trim_string(line);

            size_t hashes = 0;
            while (hashes < trimmed.size() && trimmed[hashes] == '#')
            {
                ++hashes;
            }

            // One to six hashes, then a space. Checking trimmed[1] only recognised
            // level-1 headings, so '## Notes' failed to close an open block. A
            // directive (#include) has a letter where the space must be.
            return hashes >= 1 && hashes <= 6 && hashes < trimmed.size() && trimmed[hashes] == ' ';
        }

        bool is_broken_fence(const std::string& line)
        {
            const std::string trimmed = trim_string(line);

            return !trimmed.empty() && trimmed.size() < 3 &&
                trimmed.find_first_not_of('`') == std::string::npos;
        }

        // The label of an inline link ends at the ']' that a '(' follows. Taking the
        // first ']' instead misreads a nested label -- the footnote marker in
        // `[[1]](<#cite_note-1>)` is the outer one, not the inner.
        size_t find_label_end(const std::string& text, const size_t from)
        {
            for (size_t i = text.find(']', from); i != std::string::npos; i = text.find(']', i + 1))
            {
                if (i + 1 < text.size() && text[i + 1] == '(') { return i; }
            }

            return std::string::npos;
        }

        // A line that is code but reached us without a fence: html_md only fences a
        // <pre>, and cppreference writes some of its declarations in plain <p> and
        // <div> markup. Deliberately narrow -- a directive, a declaration keyword at
        // column zero, or a statement -- because guessing wrong invents a code block
        // out of prose.
        bool looks_like_unfenced_code(const std::string& line)
        {
            if (line.empty() || line.front() == '|' || line.front() == '-' || line.front() == '*')
            {
                return false;
            }

            // Sizes left to class template argument deduction: two of these were
            // hand-counted wrong before the compiler caught it, and a wrong count is a
            // build error only because the initialiser is exhaustive.
            static constexpr std::array directives = {
                "#include", "#define", "#undef",  "#pragma", "#if",
                "#ifdef",   "#ifndef", "#else",   "#elif",   "#endif"
            };

            // A preprocessor directive has no prose reading at column zero -- which is
            // also why it looked like a heading with a missing space.
            if (line.front() == '#' && !line.starts_with("# "))
            {
                for (const auto directive : directives)
                {
                    if (line.starts_with(directive)) { return true; }
                }

                return false;
            }

            static constexpr std::array keywords = {
                "template<", "template ", "static_assert", "struct ",  "class ",
                "using ",    "constexpr ", "namespace ",   "inline ",  "explicit ",
                "typename "
            };

            for (const auto keyword : keywords)
            {
                if (line.starts_with(keyword)) { return true; }
            }

            if (line.back() != ';')
            {
                return false;
            }

            // Prose that happens to end in a semicolon is the false positive to
            // avoid, and it cannot hide: it uses ordinary English function words.
            static constexpr std::array prose_hints = {
                " the ", " that ", " this ", " these ", " is ", " are ", " and ",
                " with ", " must ", " should ", " because ", " before ", " after ",
                " when ", " where ", " which ", " there ", " it ", " of ", " to ",
                " in ", " for ", " not ", " can ", " may ", " will "
            };

            const std::string padded = " " + to_lower(line) + " ";

            for (const auto hint : prose_hints)
            {
                if (padded.find(hint) != std::string::npos) { return false; }
            }

            // Real C++ punctuation settles it outright.
            if (line.find("::") != std::string::npos || line.find('(') != std::string::npos ||
                line.find('<') != std::string::npos || line.find('=') != std::string::npos ||
                line.find('*') != std::string::npos || line.find('&') != std::string::npos)
            {
                return true;
            }

            // What is left is declaration-shaped: at most a type and a name, as in
            // "int x;". A longer run of bare words is a sentence.
            return std::count(line.begin(), line.end(), ' ') <= 3;
        }

        // Defined further down with the passes that need it; the fence repair wants
        // it too, to decide whether a marker actually introduces code.
        bool looks_like_unfenced_code(const std::string& line);

        bool is_fence(const std::string& line)
        {
            const std::string trimmed = trim_string(line);

            return trimmed.starts_with("```") || trimmed.starts_with("~~~");
        }

        // Walks lines with the fence state known, so no pass edits code that merely
        // looks like prose. The callback sees the line and whether it is inside a
        // fenced block; returning a string replaces the line, std::nullopt keeps it.
        template <typename Fn>
        std::vector<std::string> for_each_line(const std::vector<std::string>& lines, Fn&& fn)
        {
            std::vector<std::string> out;
            out.reserve(lines.size());

            bool in_code = false;

            for (const auto& line : lines)
            {
                const bool opens_or_closes = is_fence(line) || is_broken_fence(line);
                const auto replaced = fn(line, in_code);
                out.push_back(replaced.value_or(line));

                if (opens_or_closes)
                {
                    in_code = !in_code;
                }
            }

            return out;
        }
    } // namespace

    std::string repair_code_fences(const std::string& input)
    {
        // Counting markers and alternating open/close is not enough, because html_md
        // does not always put its marker on a line of its own: a closing marker can
        // arrive glued to the front of a table row, and the section extraction can
        // trim away a half. Both leave the parity wrong, and a wrong parity swallows
        // every heading after it -- which is what happened to the std::format page,
        // whose "Example" heading stayed at the wrong level because the pass believed
        // it was inside code. So the state machine is self-correcting instead:
        //
        //   - a heading line ends an open block (a heading is never code);
        //   - a marker glued to the front of a line closes the block and the rest of
        //     the line is then processed as prose;
        //   - a marker that would open an empty block is dropped, not emitted.
        std::vector<std::string> lines = split_lines(input);
        std::vector<std::string> out;
        out.reserve(lines.size());

        const auto next_content = [&lines](size_t from) -> std::string
        {
            for (size_t i = from; i < lines.size(); ++i)
            {
                if (!trim_string(lines[i]).empty()) { return lines[i]; }
            }

            return {};
        };

        bool in_code = false;

        for (size_t i = 0; i < lines.size(); ++i)
        {
            const std::string& line = lines[i];

            if (is_fence(line))
            {
                in_code = !in_code;
                out.push_back(line);
                continue;
            }

            // A real heading is never inside an example. Trusting the structure over
            // the running count is what keeps one bad marker from corrupting the rest
            // of the document.
            if (in_code && is_heading_line(line))
            {
                out.emplace_back("```");
                in_code = false;
            }

            if (!in_code && is_heading_line(line))
            {
                out.push_back(line);
                continue;
            }

            // A marker glued to the front of a table row or paragraph: html_md writes
            // the block's closing backticks and then the markup that followed the
            // <pre>, so the closer never appears alone and the state machine would
            // otherwise stay "inside code" for the rest of the document. Split it, and
            // reconsider the remainder as a line of its own.
            //
            // Only when the tail is clearly not code -- it carries a table pipe -- so a
            // raw string literal in an example (`R"( ... )")`) is never torn apart.
            if (in_code && !line.empty() && line.front() == '`' && !is_broken_fence(line))
            {
                const size_t marker_end = line.find_first_not_of('`');
                const std::string rest = marker_end == std::string::npos
                    ? std::string{}
                    : line.substr(marker_end);

                if (!rest.empty() && rest.find('|') != std::string::npos)
                {
                    out.emplace_back("```");
                    in_code = false;
                    lines[i] = trim_string(rest);
                    --i;
                    continue;
                }
            }

            // A marker alone on its line, closing the block.
            if (in_code && is_broken_fence(line))
            {
                const size_t marker_end = line.find_first_not_of('`');

                // An all-backtick line has no tail: find_first_not_of answers npos and
                // substr(npos) throws, which is how this crashed on four page dumps.
                const std::string rest = marker_end == std::string::npos
                    ? std::string{}
                    : trim_string(line.substr(marker_end));

                out.emplace_back("```");
                in_code = false;

                if (!rest.empty())
                {
                    lines[i] = rest;
                    --i;
                }

                continue;
            }

            if (in_code && is_broken_fence(line) == false)
            {
                out.push_back(line);
                continue;
            }

            if (is_broken_fence(line))
            {
                // Nothing to fence: the marker is debris from a block whose other
                // half was trimmed away, or an inline span that broke across lines.
                // Opening here would swallow the rest of the page.
                const std::string following = next_content(i + 1);

                if (following.empty() || is_heading_line(following) || is_broken_fence(following))
                {
                    continue;
                }

                out.emplace_back("```cpp");
                in_code = true;
                continue;
            }

            out.push_back(line);
        }

        if (in_code)
        {
            out.emplace_back("```");
        }

        return rejoin_like(input, out);
    }

    std::string fix_empty_links(const std::string& input)
    {
        // `[atomic_bool](<>)` keeps the label and drops the destination: the page
        // linked to an article that does not exist. An empty target is a dead link in
        // every renderer and something a client can be expected not to follow, so the
        // text stays and the syntax goes.
        std::string result;
        result.reserve(input.size());

        for (size_t i = 0; i < input.size();)
        {
            if (input[i] != '[')
            {
                result += input[i++];
                continue;
            }

            const size_t label_end = find_label_end(input, i + 1);

            if (label_end == std::string::npos || label_end - i > 512)
            {
                result += input[i++];
                continue;
            }

            // The target runs from '(' to the ')' that is not inside the angle
            // brackets CommonMark uses to protect URLs containing underscores, and it
            // may carry a "title" after them. Skipping a single '<' -- as this first
            // did -- read the target of `[x](<>)` as ">" and left the dead link alone.
            const size_t open = label_end + 1;

            if (open < input.size() && input[open] == '(')
            {
                const size_t target_start = open + 1;
                size_t close = std::string::npos;
                bool inside_angle = false;

                for (size_t j = target_start; j < input.size(); ++j)
                {
                    const char chr = input[j];

                    if (chr == '<') { inside_angle = true; }
                    else if (chr == '>') { inside_angle = false; }
                    else if (chr == ')' && !inside_angle) { close = j; break; }
                    else if (chr == '\n') { break; }
                }

                if (close != std::string::npos)
                {
                    std::string target = input.substr(target_start, close - target_start);

                    if (target.size() >= 2 && target.front() == '<' && target.back() == '>')
                    {
                        target = target.substr(1, target.size() - 2);
                    }

                    if (trim_string(target).empty())
                    {
                        result.append(input, i + 1, label_end - i - 1);
                        i = close + 1;
                        continue;
                    }
                }
            }

            result += input[i++];
        }

        return result;
    }

    std::string tidy_text_lines(const std::string& input)
    {
        // Outside fenced code: tabs become four spaces and trailing whitespace goes.
        // Two trailing spaces are a hard line break, which no cppreference example
        // meant -- the converter leaves them at the end of table rows and prose that
        // the page renders on one line.
        const auto lines = for_each_line(split_lines(input),
                                         [](const std::string& line, const bool in_code) -> std::optional<std::string>
                                         {
                                             std::string expanded;
                                             expanded.reserve(line.size());

                                             // A tab is a tab anywhere: the rule is about the
                                             // character, not the region, and example output
                                             // carries them inside the fence.
                                             for (const char chr : line)
                                             {
                                                 if (chr == '\t') { expanded += "    "; }
                                                 else { expanded += chr; }
                                             }

                                             // Trailing whitespace goes outside code only. Inside,
                                             // spacing is the example's own.
                                             if (!in_code)
                                             {
                                                 while (!expanded.empty() &&
                                                        (expanded.back() == ' ' || expanded.back() == '\r'))
                                                 {
                                                     expanded.pop_back();
                                                 }
                                             }

                                             return expanded == line ? std::nullopt
                                                                     : std::optional<std::string>{expanded};
                                         });

        return rejoin_like(input, lines);
    }

    std::string renumber_headings(const std::string& input)
    {
        // The extraction writes `# <page title>` and then the page's own `###`
        // sections, so every document opened by skipping two levels. Dropping each
        // section heading one level makes the outline continuous, which is what a
        // reader -- or a client summarising headings -- relies on.
        const auto lines = for_each_line(split_lines(input),
                                         [](const std::string& line, const bool in_code) -> std::optional<std::string>
                                         {
                                             if (in_code || line.size() < 5 || !line.starts_with("###"))
                                             {
                                                 return std::nullopt;
                                             }

                                             size_t level = 0;
                                             while (level < line.size() && line[level] == '#')
                                             {
                                                 ++level;
                                             }

                                             if (level < 3 || level >= line.size() || line[level] != ' ')
                                             {
                                                 return std::nullopt;
                                             }

                                             return line.substr(1);
                                         });

        return rejoin_like(input, lines);
    }

    std::string fix_angle_bracket_labels(const std::string& input)
    {
        // `[<charconv>](<https://…>)` is how the converter writes a link to a header.
        // The label is raw, so a renderer takes `<charconv>` for an unknown HTML tag
        // and the link text disappears -- the reader sees a link with no name. Backticks
        // say what it is: code that happens to be a link.
        std::string result;
        result.reserve(input.size());

        for (size_t i = 0; i < input.size();)
        {
            if (input[i] != '[')
            {
                result += input[i++];
                continue;
            }

            const size_t label_end = find_label_end(input, i + 1);

            if (label_end == std::string::npos || label_end - i > 512)
            {
                result += input[i++];
                continue;
            }

            const std::string label = input.substr(i + 1, label_end - i - 1);
            const bool needs_code_span = label.find('<') != std::string::npos &&
                label.find('>') != std::string::npos && label.find('`') == std::string::npos;

            if (needs_code_span && label_end + 1 < input.size() && input[label_end + 1] == '(')
            {
                result += "[`";
                result += label;
                result += "`](";
                i = label_end + 2;
                continue;
            }

            result += input[i++];
        }

        return result;
    }

    std::string unwrap_citation_links(const std::string& input)
    {
        // Footnote markers and the back-to-top arrow point at a fragment of the page
        // -- and the references block that hosted those targets is one of the trailing
        // noise sections the extraction removes. What is left is a link that goes
        // nowhere in the only document the client can see, so the marker stays and the
        // anchor goes. In-page links to a section that survived (Member types, Notes)
        // are kept: they still resolve.
        static constexpr std::array<std::string_view, 4> dead_prefixes = {
            "#cite_", "#cite.", "#top", "#Top"
        };

        std::string result;
        result.reserve(input.size());

        for (size_t i = 0; i < input.size();)
        {
            if (input[i] != '[')
            {
                result += input[i++];
                continue;
            }

            const size_t label_end = find_label_end(input, i + 1);

            if (label_end == std::string::npos || label_end - i > 512)
            {
                result += input[i++];
                continue;
            }

            const size_t open = label_end + 1;
            bool unwrapped = false;

            if (open < input.size() && input[open] == '(')
            {
                const size_t close = input.find(')', open + 1);

                if (close != std::string::npos)
                {
                    std::string target = input.substr(open + 1, close - open - 1);

                    if (target.size() >= 2 && target.front() == '<' && target.back() == '>')
                    {
                        target = target.substr(1, target.size() - 2);
                    }

                    // A bare fragment, with or without the angle brackets. An empty
                    // target here would be `[x](<>)`, and fix_empty_links already took
                    // those; front() on an empty string is not a question to ask.
                    if (!target.empty() && target.front() == '#')
                    {
                        for (const auto prefix : dead_prefixes)
                        {
                            if (target.starts_with(prefix))
                            {
                                result.append(input, i + 1, label_end - i - 1);
                                i = close + 1;
                                unwrapped = true;
                                break;
                            }
                        }
                    }
                }
            }

            if (!unwrapped)
            {
                result += input[i++];
            }
        }

        return result;
    }

    std::string fence_unmarked_code(const std::string& input)
    {
        // Run-based on purpose: one stray line ending in ';' could be prose, but two
        // in a row are code. A single line is fenced only when it starts with a
        // directive or a declaration keyword, which has no prose reading at all.
        const std::vector<std::string> lines = split_lines(input);
        std::vector<std::string> out;
        out.reserve(lines.size());

        bool in_code = false;
        size_t line_index = 0;

        while (line_index < lines.size())
        {
            if (is_fence(lines[line_index]))
            {
                in_code = !in_code;
                out.push_back(lines[line_index++]);
                continue;
            }

            if (in_code || !looks_like_unfenced_code(lines[line_index]))
            {
                out.push_back(lines[line_index++]);
                continue;
            }

            size_t run = line_index;
            while (run < lines.size() && !is_fence(lines[run]) && looks_like_unfenced_code(lines[run]))
            {
                ++run;
            }

            const bool alone = run == line_index + 1;
            const std::string& first = lines[line_index];
            const bool unambiguous = first.front() == '#' || first.starts_with("template")
                || first.starts_with("static_assert") || first.starts_with("struct")
                || first.starts_with("class") || first.starts_with("constexpr");

            if (alone && !unambiguous)
            {
                out.push_back(lines[line_index++]);
                continue;
            }

            if (!out.empty() && !out.back().empty()) { out.emplace_back(); }

            out.emplace_back("```cpp");
            for (; line_index < run; ++line_index) { out.push_back(lines[line_index]); }
            out.emplace_back("```");

            if (line_index >= lines.size() || !lines[line_index].empty()) { out.emplace_back(); }
        }

        return rejoin_like(input, out);
    }

    namespace
    {
        // One item of a list, indented or not, unordered or ordered. The converter
        // writes ordered items with `)` because that is what cppreference's own
        // description lists use.
        bool is_list_item_line(const std::string& line)
        {
            const size_t content = line.find_first_not_of(" \t");

            if (content == std::string::npos)
            {
                return false;
            }

            if (line[content] == '-' || line[content] == '*' || line[content] == '+')
            {
                return content + 1 < line.size() && line[content + 1] == ' ';
            }

            size_t digits = content;
            while (digits < line.size() && std::isdigit(static_cast<unsigned char>(line[digits])))
            {
                ++digits;
            }

            return digits > content && digits + 1 < line.size() &&
                (line[digits] == ')' || line[digits] == '.') && line[digits + 1] == ' ';
        }

        // A line holding nothing but a list marker -- "1)" on its own, which is how a
        // cppreference description item arrives before its text is rejoined.
        bool is_bare_list_marker(const std::string& line)
        {
            const std::string trimmed = trim_string(line);
            size_t digits = 0;

            while (digits < trimmed.size() && std::isdigit(static_cast<unsigned char>(trimmed[digits])))
            {
                ++digits;
            }

            return digits > 0 && digits + 1 == trimmed.size() &&
                (trimmed[digits] == ')' || trimmed[digits] == '.');
        }

        // Which list a line belongs to: its marker kind and its indent. Two items of
        // one list share both; a gap between them starts a new list.
        std::pair<int, size_t> list_identity(const std::string& line)
        {
            if (!is_list_item_line(line))
            {
                return {-1, 0};
            }

            const size_t indent = line.find_first_not_of(" \t");

            return {std::isdigit(static_cast<unsigned char>(line[indent])) != 0 ? 1 : 0, indent};
        }

        // A heading's anchor, the way every CommonMark tool derives one: lowercase,
        // whitespace and underscores become hyphens, other punctuation dropped.
        std::string anchor_of(const std::string& heading)
        {
            std::string text = trim_string(heading);

            if (const size_t hashes = text.find_first_not_of('#'); hashes != std::string::npos)
            {
                text = trim_string(text.substr(hashes));
            }

            std::string slug;
            bool pending_hyphen = false;

            for (const char chr : text)
            {
                if (chr == ' ' || chr == '\t' || chr == '_')
                {
                    pending_hyphen = !slug.empty();
                    continue;
                }

                if (chr == '-' || std::isalnum(static_cast<unsigned char>(chr)) != 0)
                {
                    if (pending_hyphen)
                    {
                        slug += '-';
                        pending_hyphen = false;
                    }

                    slug += static_cast<char>(std::tolower(static_cast<unsigned char>(chr)));
                }
            }

            return slug;
        }
    } // namespace

    std::string fix_list_structure(const std::string& input)
    {
        // Two shapes the converter produces that are not lists at all:
        //
        //   1)                                   an item whose marker is alone on its
        //   replacement field without ...        line, so the item is empty and the
        //                                        text is a loose paragraph;
        //
        //     - The results of overloads ...     an indented item whose parent is a
        //                                        flattened table row, so the indent
        //                                        has nothing to nest under.
        const std::vector<std::string> source = split_lines(input);
        std::vector<std::string> out;
        out.reserve(source.size());

        bool in_code = false;

        for (size_t i = 0; i < source.size(); ++i)
        {
            if (is_fence(source[i]))
            {
                in_code = !in_code;
                out.push_back(source[i]);
                continue;
            }

            if (in_code)
            {
                out.push_back(source[i]);
                continue;
            }

            if (is_bare_list_marker(source[i]))
            {
                size_t next = i + 1;
                while (next < source.size() && trim_string(source[next]).empty())
                {
                    ++next;
                }

                const bool has_text = next < source.size() && !is_fence(source[next]) &&
                    !is_heading_line(source[next]) && !is_bare_list_marker(source[next]) &&
                    !is_list_item_line(source[next]);

                if (has_text)
                {
                    out.push_back(trim_string(source[i]) + " " + trim_string(source[next]));
                    i = next;
                    continue;
                }
            }

            // An indented item only makes sense below a shallower one. When the line
            // above is a flattened table row or prose, the indent invents a nesting
            // level the document does not have.
            const size_t indent = source[i].find_first_not_of(" \t");

            if (indent != std::string::npos && indent > 0 && indent < source[i].size() &&
                is_list_item_line(source[i]))
            {
                const std::string previous = out.empty() ? std::string{} : out.back();

                if (previous.empty() || !is_list_item_line(previous) ||
                    previous.find_first_not_of(" \t") >= indent)
                {
                    out.push_back(source[i].substr(indent));
                    continue;
                }
            }

            out.push_back(source[i]);
        }

        // One list must not have a blank line in the middle: an ordered list restarts
        // its numbering after a gap, which turns 1) 2) 3) into three lists of one item
        // each -- and cppreference's descriptions are full of numbered senses.
        std::vector<std::string> merged;
        merged.reserve(out.size());
        in_code = false;

        for (size_t i = 0; i < out.size(); ++i)
        {
            if (is_fence(out[i]))
            {
                in_code = !in_code;
                merged.push_back(out[i]);
                continue;
            }

            if (!in_code && out[i].empty() && !merged.empty() && !merged.back().empty())
            {
                size_t next = i + 1;
                while (next < out.size() && out[next].empty())
                {
                    ++next;
                }

                if (next < out.size() && !is_fence(out[next]) &&
                    list_identity(merged.back()) == list_identity(out[next]) &&
                    list_identity(out[next]).first != -1)
                {
                    continue;
                }
            }

            merged.push_back(out[i]);
        }

        return rejoin_like(input, merged);
    }

    namespace
    {
        // html_md writes a cppreference table as bare pipe rows: no delimiter row,
        // no header, and a cell that held block content continues on the next line
        // without a leading bar. Taken literally the table renders as prose full of
        // stray bars, which is how Parameters, Member functions and Constants
        // arrived. These helpers rebuild the rows into the table they describe.

        bool is_pipe_row(const std::string& line)
        {
            const std::string trimmed = trim_string(line);

            return !trimmed.empty() && trimmed.front() == '|';
        }

        // A bar is a cell separator only when it opens the row or follows
        // whitespace. cppreference names members such as `operator|=`, and the bar
        // inside that label belongs to the name, not to the table.
        std::vector<std::string> split_table_cells(const std::string& row)
        {
            std::vector<std::string> cells;
            std::string cell;
            bool in_code = false;

            for (size_t i = 0; i < row.size(); ++i)
            {
                const char chr = row[i];

                if (chr == '`')
                {
                    in_code = !in_code;
                }

                const bool separator = chr == '|' && !in_code &&
                    (i == 0 || std::isspace(static_cast<unsigned char>(row[i - 1])) != 0);

                if (separator)
                {
                    cells.push_back(trim_string(cell));
                    cell.clear();
                    continue;
                }

                cell += chr;
            }

            cells.push_back(trim_string(cell));

            if (!cells.empty() && cells.front().empty())
            {
                cells.erase(cells.begin());
            }

            if (!cells.empty() && cells.back().empty())
            {
                cells.pop_back();
            }

            return cells;
        }

        // A cell holds one line, so a break the converter left inside it becomes
        // <br>. A bar that survived the split is content and has to be escaped,
        // or the renderer splits the cell a second time.
        std::string table_cell_text(const std::string& cell)
        {
            std::string text;
            std::string part;

            const auto append_part = [&text, &part]()
            {
                const std::string trimmed = trim_string(part);
                part.clear();

                if (trimmed.empty())
                {
                    return;
                }

                if (!text.empty())
                {
                    text += "<br>";
                }

                for (size_t i = 0; i < trimmed.size(); ++i)
                {
                    if (trimmed[i] == '|' && (i == 0 || trimmed[i - 1] != '\\'))
                    {
                        text += '\\';
                    }

                    text += trimmed[i];
                }
            };

            for (const char chr : cell)
            {
                if (chr != '\n')
                {
                    part += chr;
                    continue;
                }

                append_part();
            }

            append_part();
            return text;
        }

        // Each row of a cppreference description table carries a lone '-' in the
        // column that separates the term from its definition. A table column says
        // that with the delimiter row, so the column is dropped where every row
        // agrees it is that separator.
        std::vector<size_t> separator_columns(const std::vector<std::vector<std::string>>& rows)
        {
            std::vector<size_t> columns;
            size_t width = 0;

            for (const auto& row : rows)
            {
                width = std::max(width, row.size());
            }

            for (size_t column = 0; column < width; ++column)
            {
                bool separator = true;

                for (const auto& row : rows)
                {
                    if (column >= row.size() || row[column] != "-")
                    {
                        separator = false;
                        break;
                    }
                }

                if (separator)
                {
                    columns.push_back(column);
                }
            }

            return columns;
        }

        // A header cell is a label. A link, a version marker, a line break, a
        // parameter list or a sentence all say the row is data instead --
        // cppreference writes no <th> at all, so this is the only evidence the
        // document carries.
        bool looks_like_table_header(const std::vector<std::string>& cells)
        {
            if (cells.size() < 2)
            {
                return false;
            }

            for (const auto& cell : cells)
            {
                if (cell.empty() || cell.size() > 24 || cell == "-" ||
                    cell.find("](") != std::string::npos ||
                    cell.find('(') != std::string::npos ||
                    cell.find('\n') != std::string::npos ||
                    cell.find(", ") != std::string::npos ||
                    cell.back() == '.')
                {
                    return false;
                }
            }

            return true;
        }

        // A heading the converter swallowed into a border row: one cell that starts
        // with hashes. cppreference puts these between its member-function groups,
        // and a heading cannot live in a cell.
        bool is_heading_row(const std::vector<std::string>& cells)
        {
            return cells.size() == 1 && is_heading_line(cells.front());
        }

        // cppreference nests a group label below the section that holds it, but not
        // by a consistent count: '####' and '#####' both mean one level under. Four
        // hashes says that after the outline drops a level; a section heading ('###')
        // is left as the converter wrote it.
        std::string group_heading(const std::string& cell)
        {
            const std::string trimmed = trim_string(cell);
            size_t hashes = 0;

            while (hashes < trimmed.size() && trimmed[hashes] == '#')
            {
                ++hashes;
            }

            return hashes <= 4 ? trimmed : "####" + trimmed.substr(hashes);
        }

        // The label row when there is one, the delimiter row the format requires,
        // then the body. Rows are padded to the widest one so a ragged row loses
        // nothing: GFM drops every cell past the delimiter row's count.
        std::string render_table(const std::vector<std::vector<std::string>>& rows)
        {
            const std::vector<size_t> dropped = separator_columns(rows);
            std::vector<std::vector<std::string>> table;
            bool any_content = false;

            for (const auto& row : rows)
            {
                std::vector<std::string> kept;

                for (size_t i = 0; i < row.size(); ++i)
                {
                    if (std::find(dropped.begin(), dropped.end(), i) == dropped.end())
                    {
                        kept.push_back(row[i]);
                    }
                }

                any_content = any_content ||
                    std::any_of(kept.begin(), kept.end(), [](const std::string& cell) { return !cell.empty(); });
                table.push_back(std::move(kept));
            }

            if (!any_content)
            {
                return "";
            }

            size_t columns = 0;

            for (const auto& row : table)
            {
                columns = std::max(columns, row.size());
            }

            const bool has_header = table.size() > 1 && looks_like_table_header(table.front());
            std::string text;

            const auto append_row = [&text, columns](const std::vector<std::string>& row)
            {
                text += '|';

                for (size_t column = 0; column < columns; ++column)
                {
                    const std::string cell =
                        column < row.size() ? table_cell_text(row[column]) : std::string{};

                    // An empty cell carries one space, not two: that is what the
                    // compact table style calls a single space around no content.
                    if (cell.empty())
                    {
                        text += " |";
                        continue;
                    }

                    text += ' ';
                    text += cell;
                    text += " |";
                }

                text += '\n';
            };

            append_row(has_header ? table.front() : std::vector<std::string>(columns));

            text += '|';

            for (size_t column = 0; column < columns; ++column)
            {
                text += " --- |";
            }

            text += '\n';

            for (size_t index = has_header ? 1 : 0; index < table.size(); ++index)
            {
                append_row(table[index]);
            }

            return text;
        }
    } // namespace

    std::string repair_tables(const std::string& input)
    {
        const std::vector<std::string> source = split_lines(input);
        std::vector<std::string> out;
        out.reserve(source.size());

        bool in_code = false;

        for (size_t i = 0; i < source.size();)
        {
            if (is_fence(source[i]) || is_broken_fence(source[i]))
            {
                in_code = !in_code;
                out.push_back(source[i]);
                ++i;
                continue;
            }

            if (in_code || !is_pipe_row(source[i]))
            {
                out.push_back(source[i]);
                ++i;
                continue;
            }

            // One block of rows. A row ends where the next one opens with a bar;
            // a line that does not is the continuation of the cell the previous
            // row left open, and only there. A blank line or a terminated row ends
            // the block, because the converter only leaves a cell open when the
            // cell itself held block content.
            std::vector<std::string> rows{source[i]};

            for (++i; i < source.size() && !is_fence(source[i]); ++i)
            {
                if (is_pipe_row(source[i]))
                {
                    rows.push_back(source[i]);
                    continue;
                }

                if (trim_string(source[i]).empty() || rows.back().ends_with("|"))
                {
                    break;
                }

                rows.back() += '\n' + source[i];
            }

            // The block is emitted in pieces: a heading cannot live in a cell, so
            // it closes the table above it and stands as a heading of its own.
            std::vector<std::vector<std::string>> table;

            const auto flush = [&out, &table]()
            {
                if (table.empty())
                {
                    return;
                }

                const std::string rendered = render_table(table);
                table.clear();

                if (rendered.empty())
                {
                    return;
                }

                if (!out.empty() && !out.back().empty())
                {
                    out.emplace_back();
                }

                for (auto& line : split_lines(rendered))
                {
                    out.push_back(std::move(line));
                }

                out.emplace_back();
            };

            for (const auto& row : rows)
            {
                std::vector<std::string> cells = split_table_cells(row);

                if (is_heading_row(cells))
                {
                    flush();
                    out.push_back(group_heading(cells.front()));
                    out.emplace_back();
                    continue;
                }

                table.push_back(std::move(cells));
            }

            flush();
        }

        return rejoin_like(input, out);
    }

    std::string fix_in_page_links(const std::string& input)
    {
        // `[text](<#Some_Section>)` carries a MediaWiki anchor -- case preserved,
        // underscores for spaces -- while the delivered document's headings produce
        // GitHub-style anchors. Every such link is dead where it lands. Rewrite it to
        // the anchor the heading really generates; when no heading matches (the target
        // section was trimmed as noise), keep the text and drop the link, because a
        // link that goes nowhere is worse than the words it wraps.
        const std::vector<std::string> source = split_lines(input);

        std::set<std::string> anchors;
        bool in_code = false;

        for (const auto& line : source)
        {
            if (is_fence(line))
            {
                in_code = !in_code;
                continue;
            }

            if (!in_code && is_heading_line(line))
            {
                anchors.insert(anchor_of(line));
            }
        }

        std::vector<std::string> out;
        out.reserve(source.size());
        in_code = false;

        for (const auto& raw_line : source)
        {
            if (is_fence(raw_line))
            {
                in_code = !in_code;
                out.push_back(raw_line);
                continue;
            }

            if (in_code)
            {
                out.push_back(raw_line);
                continue;
            }

            std::string line = raw_line;
            size_t cursor = 0;

            while (cursor < line.size())
            {
                const size_t label_end = line.find("](", cursor);

                if (label_end == std::string::npos)
                {
                    break;
                }

                // A destination is either angle-bracketed -- which is what the
                // converter writes, and which lets it carry a title after the `>` --
                // or it runs to the closing ')'. Reading the brackets as part of the
                // destination instead of around it is what ate the `>` and left a
                // `>` -less link behind.
                const size_t dest_start = label_end + 2;

                if (dest_start >= line.size())
                {
                    break;
                }

                const bool angled = line[dest_start] == '<';
                const size_t text_start = angled ? dest_start + 1 : dest_start;
                const size_t text_end = angled ? line.find('>', text_start) : line.find(')', text_start);

                if (text_end == std::string::npos)
                {
                    break;
                }

                // The ')' that ends the whole link: after the title, when there is one.
                const size_t close = angled ? line.find(')', text_end + 1) : text_end;

                if (close == std::string::npos)
                {
                    break;
                }

                const std::string dest = line.substr(text_start, text_end - text_start);

                if (dest.empty() || dest.front() != '#')
                {
                    cursor = close + 1;
                    continue;
                }

                const size_t label_start = line.rfind('[', label_end);

                if (label_start == std::string::npos)
                {
                    cursor = close + 1;
                    continue;
                }

                const std::string slug = anchor_of(dest.substr(1));

                if (anchors.contains(slug))
                {
                    // Only the destination is rewritten; the brackets and any title
                    // the source supplied stay exactly where they were.
                    const std::string replacement = "#" + slug;
                    line.replace(text_start, text_end - text_start, replacement);
                    cursor = text_start + replacement.size() + (angled ? 2 : 0);
                    continue;
                }

                const std::string label = line.substr(label_start + 1, label_end - label_start - 1);
                line = line.substr(0, label_start) + label + line.substr(close + 1);
                cursor = label_start + label.size();
            }

            out.push_back(std::move(line));
        }

        return rejoin_like(input, out);
    }

    std::string finalize_markdown_layout(const std::string& input)
    {
        // One blank line between blocks, none at the edges, a fence always with room
        // around it, and exactly one newline at the end. Blank lines inside a code
        // block are content and stay.
        std::vector<std::string> source = split_lines(input);

        // Blank line before an opening fence and after a closing one, so the block is
        // not absorbed into a list item or a table.
        std::vector<std::string> spaced;
        bool in_code = false;

        for (size_t i = 0; i < source.size(); ++i)
        {
            const bool fence = is_fence(source[i]);

            if (fence && !in_code && !spaced.empty() && !spaced.back().empty())
            {
                spaced.emplace_back();
            }

            spaced.push_back(source[i]);

            if (fence)
            {
                in_code = !in_code;

                if (!in_code && i + 1 < source.size() && !source[i + 1].empty())
                {
                    spaced.emplace_back();
                }
            }
        }

        // Collapse runs of blanks outside code, and drop them at both ends.
        std::vector<std::string> out;
        in_code = false;

        for (const auto& line : spaced)
        {
            const bool fence = is_fence(line);

            if (line.empty() && !in_code)
            {
                if (out.empty() || out.back().empty()) { continue; }
            }

            // MD032: a list has to be surrounded by blank lines. CommonMark folds a
            // list glued to the paragraph above into that paragraph, and continues the
            // one below it as a lazy continuation -- so both edges need the space.
            if (!in_code && !line.empty() && !out.empty() && !out.back().empty())
            {
                const bool line_is_item = is_list_item_line(line);
                const bool previous_is_item = is_list_item_line(out.back());

                if (line_is_item != previous_is_item)
                {
                    out.emplace_back();
                }
            }

            out.push_back(line);

            if (fence) { in_code = !in_code; }
        }

        while (!out.empty() && out.back().empty())
        {
            out.pop_back();
        }

        return out.empty() ? std::string{} : join_lines(out) + "\n";
    }

    static bool is_nav_heading(const std::string& line)
    {
        static const char* nav_headings[] = {
            "##### Navigation", "##### Tools", "##### Views",
            "##### Actions", "##### Variants", "##### Search"
        };
        for (const auto* nav_heading : nav_headings)
        {
            if (line.starts_with(nav_heading)) { return true; }
        }
        return false;
    }

    static bool is_nav_list_item(const std::string& line)
    {
        if (line.size() < 3 || line[0] != '-' || line[1] != ' ') { return false; }
        static const char* nav_items[] = {
            "Support us", "Recent changes", "FAQ", "Offline version",
            "What links here", "Related changes", "Upload file", "Special pages",
            "Printable version", "Permanent link", "Page information",
            "Create account", "Log in", "Page", "Discussion",
            "Read", "View source", "View history"
        };

        for (const auto* item : nav_items)
        {
            const auto item_len = strlen(item);
            // Direct match: "- Support us"
            if (line.compare(2, item_len, item) == 0) { return true; }
            // Markdown link: "- [Support us](<...>)"
            if (line.size() >= 2 + item_len + 2 && line[2] == '[' &&
                line.compare(3, item_len, item) == 0 && line[3 + item_len] == ']')
            {
                return true;
            }
        }
        return false;
    }

    static bool is_nav_table_row(const std::string& line)
    {
        if (line.size() < 4 || line[0] != '|' || line[1] != ' ')
        {
            return false;
        }

        const auto bracket = line.find('[', 2);

        if (bracket == std::string::npos)
        {
            return false;
        }

        const auto paren = line.find('(', bracket);

        if (paren == std::string::npos)
        {
            return false;
        }

        const std::string text = line.substr(bracket + 1, paren - bracket - 1);

        return text == "cppreference.com" ||
            text.starts_with("cpp/") ||
            text.starts_with("Cppreference:") ||
            text == "Containers library" || text == "Sequence";
    }

    static bool is_noise_line(const std::string& line)
    {
        // Substrings that only ever appear in page furniture: the language sidebar,
        // the category box, the edit links. Seven of this function's tests were the
        // same `find(fragment) != npos` shape; they are one any_of over a table.
        static constexpr std::array<std::string_view, 7> noise_fragments = {
            "In other languages",
            "[Categories]",
            "[[edit]]",
            "From cppreference.com",
            "[]()#",
            "[Category:",
            "[Pages using deprecated"
        };

        if (std::any_of(noise_fragments.begin(), noise_fragments.end(),
                        [&line](const std::string_view fragment)
                        {
                            return line.find(fragment) != std::string_view::npos;
                        }))
        {
            return true;
        }

        // Markup with nothing attached to it: one hash, or a bare heading marker.
        if (line == "#" || line == "#####") { return true; }

        // Language links: - [English](...), - [Deutsch](...), and the rest.
        if (line.size() >= 4 && line.starts_with("- [") &&
            line.find("cppreference.com/cpp/") != std::string_view::npos) { return true; }

        // Orphaned punctuation on a line of its own -- a colon, a semicolon or a
        // comma left behind when the LaTeX above it was stripped.
        const std::string trimmed = trim_string(line);
        static constexpr std::string_view orphan_punctuation = ":;,";

        return trimmed.size() == 1 &&
            orphan_punctuation.find(trimmed[0]) != std::string_view::npos;
    }

    static bool is_section_heading(const std::string& line)
    {
        if (line.size() >= 6 && line.starts_with("### ")) { return true; }
        if (line.size() >= 7 && line.starts_with("###### ")) { return true; }
        if (line.size() >= 7 && line.starts_with("##### ")) { return true; }
        return false;
    }

    static std::string extract_heading_text(const std::string& line)
    {
        if (line.size() >= 7 && line.starts_with("###### ")) { return line.substr(6); }
        if (line.size() >= 7 && line.starts_with("##### ")) { return line.substr(6); }
        if (line.size() >= 6 && line.starts_with("### ")) { return line.substr(4); }
        return line;
    }

    static std::vector<Section> parse_sections(const std::vector<std::string>& lines)
    {
        std::vector<Section> sections;

        for (size_t i = 0; i < lines.size(); i++)
        {
            if (is_section_heading(lines[i]))
            {
                Section sec;
                sec.start_line = i;
                sec.heading = trim_string(extract_heading_text(lines[i]));
                sec.is_noise = is_noise_section(sec.heading);

                // Find end of this section (next heading or end of file)
                size_t next_line = i + 1;
                while (next_line < lines.size())
                {
                    if (is_section_heading(lines[next_line]))
                    {
                        break;
                    }
                    next_line++;
                }
                sec.end_line = next_line - 1;
                sections.push_back(sec);
                i = next_line - 1;
            }
        }

        return sections;
    }

    static bool has_relevant_content(const std::vector<std::string>& section_lines)
    {
        for (const auto& line : section_lines)
        {
            std::string trimmed = trim_string(line);
            if (trimmed.empty()) { continue; }
            // Skip section headings (### or ####)
            if (trimmed.size() >= 3 && trimmed[0] == '#' && trimmed[1] == '#') { continue; }
            // Skip category-like links
            if (trimmed.find("[Category:") != std::string::npos) { continue; }
            if (trimmed.find("[Pages using deprecated") != std::string::npos) { continue; }
            // Skip language links
            if (trimmed.size() >= 4 && trimmed[0] == '-' && trimmed[1] == ' ' &&
                trimmed[2] == '[' && trimmed.find("cppreference.com/cpp/") != std::string::npos) { continue; }
            if (trimmed.find("[[edit]]") != std::string::npos) { continue; }
            // Table rows, list items, code blocks, blockquotes are all relevant content
            return true;
        }
        return false;
    }

    static std::string trim_trailing_noise(const std::string& markdown)
    {
        const std::vector<std::string> lines = split_lines(markdown);

        if (lines.empty()) { return markdown; }

        // Find and preserve the title line
        std::string title_line;
        for (size_t i = 0; i < lines.size(); i++)
        {
            if (lines[i].size() >= 2 && lines[i][0] == '#' && lines[i][1] != '#')
            {
                title_line = lines[i];
                break;
            }
        }

        // Parse sections
        std::vector<Section> sections = parse_sections(lines);

        if (sections.empty()) { return markdown; }

        // Find the last relevant section from the end (with actual content)
        // The scan runs backwards, so the first hit is the last relevant section.
        // size_t throughout: the index walked back from the end, and the value
        // recorded, are the same number.
        std::optional<size_t> last_relevant;
        for (size_t offset = 0; offset < sections.size(); ++offset)
        {
            const size_t idx = sections.size() - 1 - offset;
            const auto& sec = sections[idx];
            if (sec.is_noise) { continue; }

            // Collect section lines to check for relevant content
            std::vector<std::string> sec_lines;
            for (size_t j = sec.start_line; j <= sec.end_line && j < lines.size(); j++)
            {
                if (!is_nav_heading(lines[j]) && !is_noise_line(lines[j]) &&
                    !is_nav_list_item(lines[j]) && !is_nav_table_row(lines[j]))
                {
                    sec_lines.push_back(lines[j]);
                }
            }

            if (has_relevant_content(sec_lines))
            {
                last_relevant = idx;
                break;
            }
        }

        // If all sections are noise or empty, return original
        if (!last_relevant.has_value()) { return markdown; }

        const size_t last_relevant_idx = *last_relevant;

        // Find the end line of the last relevant section
        size_t cutoff_line = sections[last_relevant_idx].end_line;

        // Collect lines: title + relevant sections up to cutoff
        std::string result;
        if (!title_line.empty())
        {
            result += title_line + "\n\n";
        }

        for (size_t i = 0; i <= last_relevant_idx; i++)
        {
            const auto& sec = sections[i];
            if (sec.is_noise) { continue; }

            // Only include lines up to the cutoff
            size_t end = std::min(sec.end_line, cutoff_line);
            if (end >= lines.size()) { end = lines.size() - 1; }

            for (size_t j = sec.start_line; j <= end && j < lines.size(); j++)
            {
                // Filter noise lines
                if (is_nav_heading(lines[j])) { continue; }
                if (is_noise_line(lines[j])) { continue; }
                if (is_nav_list_item(lines[j])) { continue; }
                if (is_nav_table_row(lines[j])) { continue; }

                result += lines[j] + "\n";
            }
            result += '\n';
        }

        return result;
    }

    std::string convert_html_to_markdown(const std::string& html)
    {
        html_md::Options opts;
        std::string markdown = html_md::htmlToMarkdown(html, opts);

        // Fix URLs
        markdown = fix_urls(markdown);

        // Fix MathJax/LaTeX patterns
        markdown = fix_mathjax(markdown);

        // Repair html_md's one-backtick code fences before anything reads the
        // document structurally: from here on, a fenced line is code, not prose.
        markdown = repair_code_fences(markdown);

        const std::vector<std::string> lines = split_lines(markdown);

        // Find all ### section headings, ignoring any that are inside a code block.
        std::vector<size_t> section_indices;
        bool in_code = false;
        for (size_t i = 0; i < lines.size(); i++)
        {
            if (is_fence(lines[i]))
            {
                in_code = !in_code;
                continue;
            }

            if (!in_code && lines[i].size() >= 6 && lines[i].starts_with("### "))
            {
                section_indices.push_back(i);
            }
        }

        if (section_indices.empty())
        {
            return "";
        }

        // Find the title from the first # heading
        std::string title = "cppreference page";
        for (const auto& text_line : lines)
        {
            if (text_line.size() >= 2 && text_line[0] == '#' && text_line[1] != '#')
            {
                title = text_line.substr(2);
                break;
            }
        }

        // Find the first useful section (Template parameters)
        size_t first_section = 0;
        for (size_t idx : section_indices)
        {
            if (lines[idx].find("Template parameters") != std::string::npos)
            {
                first_section = idx;
                break;
            }
        }

        // Extract content from first useful section to end
        std::ostringstream output;
        output << "# " << title << "\n\n";

        in_code = false;
        for (size_t i = first_section; i < lines.size(); i++)
        {
            const auto& cur_line = lines[i];

            // Inside a code block every line is content. The noise rules below match
            // shapes that appear in C++ -- a line starting with '-' and a bracket --
            // and silently deleting one corrupts the example.
            const bool fence_here = is_fence(cur_line);
            const bool keep_verbatim = in_code || fence_here;

            if (!keep_verbatim)
            {
                // Skip noise lines
                if (is_nav_heading(cur_line)) { continue; }
                if (is_noise_line(cur_line)) { continue; }
                if (is_nav_list_item(cur_line)) { continue; }
                if (is_nav_table_row(cur_line)) { continue; }
            }

            output << cur_line << "\n";

            if (fence_here) { in_code = !in_code; }
        }

        markdown = output.str();

        // Trim trailing noise sections (See also, External links, References, Categories)
        markdown = trim_trailing_noise(markdown);

        // Fix C++ spacing
        markdown = fix_cpp_spacing(markdown);

        // Dead link targets, then the whitespace and outline repairs, then the
        // layout: one blank line between blocks, blank lines around fences, and a
        // single newline at the end. The layout pass is fence-aware, which the
        // string-level collapse it replaces was not -- it could swallow a blank line
        // that belongs inside an example.
        markdown = fence_unmarked_code(markdown);
        markdown = fix_empty_links(markdown);
        markdown = fix_angle_bracket_labels(markdown);
        markdown = unwrap_citation_links(markdown);
        markdown = tidy_text_lines(markdown);
        markdown = fix_list_structure(markdown);

        // Tables last among the structural passes: the repair needs the rows the
        // converter wrote, and the headings it recovers have to be in place before
        // the outline is renumbered or the in-page anchors are derived from it.
        markdown = repair_tables(markdown);
        markdown = renumber_headings(markdown);
        markdown = fix_in_page_links(markdown);

        return finalize_markdown_layout(markdown);
    }
} // namespace cppreference::parser
