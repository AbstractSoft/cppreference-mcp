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
#include <optional>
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

        const std::vector<std::string> lines = split_lines(markdown);

        // Find all ### section headings
        std::vector<size_t> section_indices;
        for (size_t i = 0; i < lines.size(); i++)
        {
            if (lines[i].size() >= 6 && lines[i].starts_with("### "))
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

        for (size_t i = first_section; i < lines.size(); i++)
        {
            const auto& cur_line = lines[i];

            // Skip noise lines
            if (is_nav_heading(cur_line)) { continue; }
            if (is_noise_line(cur_line)) { continue; }
            if (is_nav_list_item(cur_line)) { continue; }
            if (is_nav_table_row(cur_line)) { continue; }

            output << cur_line << "\n";
        }

        markdown = output.str();

        // Trim trailing noise sections (See also, External links, References, Categories)
        markdown = trim_trailing_noise(markdown);

        // Fix C++ spacing
        markdown = fix_cpp_spacing(markdown);

        // Clean up extra blank lines (3+ -> 2)
        size_t pos = 0;
        while ((pos = markdown.find("\n\n\n", pos)) != std::string::npos)
        {
            markdown.replace(pos, 2, "\n\n");
            pos += 2;
        }

        // Remove whitespace-only lines (spaces/tabs/nb-spaces) but keep truly empty lines
        {
            std::vector<std::string> kept_lines;

            for (const auto& line : split_lines(markdown))
            {
                if (line.empty() || !trim_string(line).empty())
                {
                    kept_lines.push_back(line);
                }
            }

            markdown = join_lines(kept_lines);
        }

        // Trim trailing whitespace
        while (!markdown.empty() && (markdown.back() == ' ' || markdown.back() == '\n' || markdown.back() == '\r'))
        {
            markdown.pop_back();
        }

        return markdown;
    }
} // namespace cppreference::parser
