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

#include <string>

export module cppreference.parser:html_to_md;

namespace cppreference::parser
{
    // HTML in, markdown out: the layer's single entry point, and the only one the
    // server calls. Everything it does on the way — the url rewrite, the keyword
    // spacing, the MathJax pass, the noise filtering and the section trimming — is
    // an implementation detail of the module.
    //
    // The named passes below are exported because the parser suite tests each one on
    // its own; a bug in a single pass is invisible in the whole-page output, and
    // re-testing the whole page once per pass would not make it any easier to find.
    // They are not part of what a consumer is meant to reach for.
    export std::string convert_html_to_markdown(const std::string& html);

    export std::string fix_urls(const std::string& input);
    export std::string fix_cpp_spacing(const std::string& input);
    export std::string fix_mathjax(const std::string& input);

    // The validity passes, in the order convert_html_to_markdown applies them.
    export std::string repair_code_fences(const std::string& input);
    export std::string fence_unmarked_code(const std::string& input);
    export std::string fix_empty_links(const std::string& input);
    export std::string fix_angle_bracket_labels(const std::string& input);
    export std::string unwrap_citation_links(const std::string& input);
    export std::string tidy_text_lines(const std::string& input);
    export std::string fix_list_structure(const std::string& input);
    export std::string repair_tables(const std::string& input);
    export std::string renumber_headings(const std::string& input);
    export std::string fix_in_page_links(const std::string& input);
    export std::string finalize_markdown_layout(const std::string& input);
} // namespace cppreference::parser
