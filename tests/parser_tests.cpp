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

import cppreference.parser;

#include "gtest/gtest.h"

#include <sstream>
#include <string>
#include <vector>

using namespace cppreference::parser;

namespace
{
    // Fence counting needs the lines, and the test file is not the place to import a
    // module-internal helper for it.
    std::vector<std::string> split_lines_for_test(const std::string& text)
    {
        std::vector<std::string> lines;
        std::istringstream stream(text);
        std::string line;

        while (std::getline(stream, line)) { lines.push_back(line); }

        return lines;
    }
} // namespace

// ── fix_urls ────────────────────────────────────────────────────────────────

TEST(ParserTest, FixUrls_RewritesRelativeLink) {
    auto result = fix_urls("[vector](</cpp/container/vector>)");
    EXPECT_EQ(result, "[vector](<https://www.cppreference.com/cpp/container/vector>)");
}

TEST(ParserTest, FixUrls_MultipleLinks) {
    auto result = fix_urls("[a](</cpp/a>) and [b](</cpp/b>)");
    EXPECT_EQ(result, "[a](<https://www.cppreference.com/cpp/a>) and [b](<https://www.cppreference.com/cpp/b>)");
}

TEST(ParserTest, FixUrls_AbsoluteUrlUntouched) {
    auto result = fix_urls("[ext](<https://example.com/page>)");
    EXPECT_EQ(result, "[ext](<https://example.com/page>)");
}

TEST(ParserTest, FixUrls_NoLinks) {
    auto result = fix_urls("plain text with no links");
    EXPECT_EQ(result, "plain text with no links");
}

TEST(ParserTest, FixUrls_LinkWithFragment) {
    auto result = fix_urls("[sec](</cpp/container/vector#Member_functions>)");
    EXPECT_EQ(result, "[sec](<https://www.cppreference.com/cpp/container/vector#Member_functions>)");
}

TEST(ParserTest, FixUrls_NonRelativeTargetUntouched) {
    auto result = fix_urls("[a](<relative-target>)");
    EXPECT_EQ(result, "[a](<relative-target>)");
}

// ── fix_cpp_spacing ─────────────────────────────────────────────────────────

TEST(ParserTest, FixCppSpacing_InsertsSpaceBeforeUppercase) {
    auto result = fix_cpp_spacing("templateMyType");
    EXPECT_EQ(result, "template MyType");
}

TEST(ParserTest, FixCppSpacing_ClassKeyword) {
    auto result = fix_cpp_spacing("classMyType");
    EXPECT_EQ(result, "class MyType");
}

TEST(ParserTest, FixCppSpacing_DoesNotCorruptClassical) {
    auto result = fix_cpp_spacing("classical");
    EXPECT_EQ(result, "classical");
}

TEST(ParserTest, FixCppSpacing_DoesNotCorruptTemplates) {
    auto result = fix_cpp_spacing("templates");
    EXPECT_EQ(result, "templates");
}

TEST(ParserTest, FixCppSpacing_DoesNotCorruptClassification) {
    auto result = fix_cpp_spacing("classification");
    EXPECT_EQ(result, "classification");
}

TEST(ParserTest, FixCppSpacing_NamespaceKeyword) {
    auto result = fix_cpp_spacing("namespacestd");
    EXPECT_EQ(result, "namespace std");
}

TEST(ParserTest, FixCppSpacing_AlreadySpaced) {
    auto result = fix_cpp_spacing("template <class T>");
    EXPECT_EQ(result, "template <class T>");
}

TEST(ParserTest, FixCppSpacing_UsingKeyword) {
    auto result = fix_cpp_spacing("usingnamespace");
    EXPECT_EQ(result, "using namespace");
}

TEST(ParserTest, FixCppSpacing_TypedefKeyword) {
    auto result = fix_cpp_spacing("typedefint");
    EXPECT_EQ(result, "typedef int");
}

TEST(ParserTest, FixCppSpacing_KeywordAtStartOfLine) {
    auto result = fix_cpp_spacing("classFoo\nbar");
    EXPECT_EQ(result, "class Foo\nbar");
}

TEST(ParserTest, FixCppSpacing_KeywordAfterSpace) {
    auto result = fix_cpp_spacing("a classFoo b");
    EXPECT_EQ(result, "a class Foo b");
}

TEST(ParserTest, FixCppSpacing_DoesNotSplitMidWord) {
    EXPECT_EQ(fix_cpp_spacing("myclassFoo"), "myclassFoo");
    EXPECT_EQ(fix_cpp_spacing("reusingFoo"), "reusingFoo");
}

// ── fix_mathjax ─────────────────────────────────────────────────────────────

TEST(ParserTest, FixMathjax_RemovesScriptsizePattern) {
    // In actual markdown, LaTeX appears as \\(\\scriptsize N\\) (double backslashes)
    auto result = fix_mathjax("Given \\\\(\\\\scriptsize N\\\\)N as distance");
    EXPECT_EQ(result.find("scriptsize"), std::string::npos);
}

TEST(ParserTest, FixMathjax_PreservesRenderedText) {
    auto result = fix_mathjax("Given \\\\(\\\\scriptsize N\\\\)N as distance");
    EXPECT_NE(result.find("N"), std::string::npos);
}

TEST(ParserTest, FixMathjax_RemovesOComplexity) {
    auto result = fix_mathjax("\\\\(\\\\scriptsize O(N \\\\cdot \\\\log(N))\\\\)O(N·log(N))");
    EXPECT_EQ(result.find("scriptsize"), std::string::npos);
    EXPECT_NE(result.find("O(N·log(N))"), std::string::npos);
}

TEST(ParserTest, FixMathjax_NoLaTeX) {
    auto result = fix_mathjax("plain text without any latex");
    EXPECT_EQ(result, "plain text without any latex");
}

TEST(ParserTest, FixMathjax_DropsStandaloneLatexLine) {
    auto result = fix_mathjax("\\\\(\\\\scriptsize O\\\\)");
    EXPECT_TRUE(result.empty());
}

TEST(ParserTest, FixMathjax_DropsStandaloneLatexLineWithSpaces) {
    auto result = fix_mathjax("\\\\(\\\\scriptsize O(N) \\\\)");
    EXPECT_TRUE(result.empty());
}

TEST(ParserTest, FixMathjax_RemovesInlineLatexAndTrailingSpace) {
    auto result = fix_mathjax("\\\\(\\\\scriptsize X\\\\) text");
    EXPECT_EQ(result, "text");
}

TEST(ParserTest, FixMathjax_JoinsSplitParenthesis) {
    auto result = fix_mathjax("O(N2\n)");
    EXPECT_EQ(result, "O(N2)");
}

TEST(ParserTest, FixMathjax_RemovesStandaloneDelimiters) {
    auto result = fix_mathjax("a \\\\( b \\\\) c");
    EXPECT_EQ(result, "a  b  c");
}

// ── convert_html_to_markdown (edge cases) ───────────────────────────────────

TEST(ParserTest, Convert_EmptyHtml) {
    auto result = convert_html_to_markdown("");
    EXPECT_TRUE(result.empty());
}

TEST(ParserTest, Convert_NoSections) {
    const char* html = R"(<html><body><p>Just a paragraph</p></body></html>)";
    auto result = convert_html_to_markdown(html);
    EXPECT_TRUE(result.empty());
}

TEST(ParserTest, Convert_OnlyTitle) {
    const char* html = R"(<html><body><h1>std::test</h1></body></html>)";
    auto result = convert_html_to_markdown(html);
    EXPECT_TRUE(result.empty());
}

TEST(ParserTest, Convert_ExtractsSectionsAndTrimsNoise) {
    const char* html = R"(
<html><body>
<h1>std::vector</h1>
<h3>Template parameters</h3>
<p>The type of the elements.</p>
<h3>Member functions</h3>
<table>
<tr><th>Name</th><th>Description</th></tr>
<tr><td>push_back</td><td>Adds an element</td></tr>
</table>
<h3>Example</h3>
<pre><code>std::vector&lt;int&gt; v;</code></pre>
<h3>See also</h3>
<ul><li>std::array</li></ul>
</body></html>)";

    auto result = convert_html_to_markdown(html);

    EXPECT_NE(result.find("# std::vector"), std::string::npos);
    EXPECT_NE(result.find("Template parameters"), std::string::npos);
    EXPECT_NE(result.find("push_back"), std::string::npos);
    EXPECT_NE(result.find("std::vector<int> v;"), std::string::npos);
    EXPECT_EQ(result.find("See also"), std::string::npos);
    EXPECT_EQ(result.find("std::array"), std::string::npos);
}

TEST(ParserTest, Convert_RemovesNavigationNoise) {
    const char* html = R"(
<html><body>
<h1>std::test</h1>
<h3>Template parameters</h3>
<p>Relevant text.</p>
<h5>Navigation</h5>
<ul>
<li>Support us</li>
<li>Recent changes</li>
</ul>
<p>In other languages</p>
<p>[Categories]</p>
<p>[[edit]]</p>
<h3>Example</h3>
<pre><code>int x;</code></pre>
</body></html>)";

    auto result = convert_html_to_markdown(html);

    EXPECT_NE(result.find("Relevant text."), std::string::npos);
    EXPECT_EQ(result.find("Support us"), std::string::npos);
    EXPECT_EQ(result.find("Recent changes"), std::string::npos);
    EXPECT_EQ(result.find("In other languages"), std::string::npos);
    EXPECT_EQ(result.find("[Categories]"), std::string::npos);
    EXPECT_EQ(result.find("[[edit]]"), std::string::npos);
}

TEST(ParserTest, Convert_RewritesRelativeLinks) {
    const char* html = R"(
<html><body>
<h1>std::test</h1>
<h3>Template parameters</h3>
<p>See <a href="/cpp/container/vector">vector</a>.</p>
</body></html>)";

    auto result = convert_html_to_markdown(html);

    EXPECT_NE(result.find("https://www.cppreference.com/cpp/container/vector"),
              std::string::npos);
}

TEST(ParserTest, Convert_RendersListsQuotesAndTables) {
    const char* html = R"(
<html><body>
<h1>Page</h1>
<h3>Notes</h3>
<blockquote><p>Quoted text</p></blockquote>
<ul><li>First item</li><li>Second item</li></ul>
<table>
<tr><th>Key</th><th>Value</th></tr>
<tr><td>A</td><td>B</td></tr>
</table>
</body></html>)";

    auto result = convert_html_to_markdown(html);

    EXPECT_NE(result.find("> Quoted text"), std::string::npos);
    EXPECT_NE(result.find("- First item"), std::string::npos);
    EXPECT_NE(result.find("| Key"), std::string::npos);
    EXPECT_NE(result.find("| A"), std::string::npos);
}

TEST(ParserTest, Convert_TrimsTrailingNoiseSections) {
    const char* html = R"(
<html><body>
<h1>Page</h1>
<h3>Template parameters</h3>
<p>Body.</p>
<h3>Example</h3>
<pre><code>int x;</code></pre>
<h3>References</h3>
<p>Reference text.</p>
<h3>External links</h3>
<p>Link text.</p>
</body></html>)";

    auto result = convert_html_to_markdown(html);

    EXPECT_NE(result.find("Body."), std::string::npos);
    EXPECT_NE(result.find("int x;"), std::string::npos);
    EXPECT_EQ(result.find("Reference text."), std::string::npos);
    EXPECT_EQ(result.find("Link text."), std::string::npos);
}

TEST(ParserTest, FixMathjax_DropsStandaloneLatexWithoutSpaces) {
    auto result = fix_mathjax("\\\\(\\\\scriptsizeX\\\\)");
    EXPECT_TRUE(result.empty());
}

TEST(ParserTest, FixMathjax_LeavesUnclosedPatternIntact) {
    auto result = fix_mathjax(R"(before \\(\\scriptsize X)");
    EXPECT_EQ(result, R"(before \\scriptsize X)");
}

TEST(ParserTest, Convert_FiltersNavigationTableRows) {
    const char* html = R"(
<html><body>
<h1>Page</h1>
<h3>Notes</h3>
<table>
<tr><td><a href="/cpp/container/vector">cpp/container/vector</a></td></tr>
</table>
<h3>Example</h3>
<pre><code>int x;</code></pre>
</body></html>)";

    auto result = convert_html_to_markdown(html);

    EXPECT_EQ(result.find("cpp/container/vector"), std::string::npos);
    EXPECT_NE(result.find("int x;"), std::string::npos);
}

TEST(ParserTest, Convert_TrimsTrailingSectionWithoutRelevantContent) {
    const char* html = R"(
<html><body>
<h1>Page</h1>
<h3>Template parameters</h3>
<p>Body.</p>
<h3>Example</h3>
<pre><code>int x;</code></pre>
<h3>Notes</h3>
<p>[Categories]</p>
</body></html>)";

    auto result = convert_html_to_markdown(html);

    EXPECT_NE(result.find("Body."), std::string::npos);
    EXPECT_NE(result.find("int x;"), std::string::npos);
    EXPECT_EQ(result.find("Notes"), std::string::npos);
}

// ── repair_code_fences ──────────────────────────────────────────────────────

TEST(ParserTest, RepairCodeFences_PromotesSingleBacktickFence) {
    // This is what html_md emits for a C++ example: one backtick where CommonMark
    // wants three, so the code below it is loose text.
    const std::string in = "Before\n`\n#include <vector>\nint main() {}\n`\nAfter\n";

    const std::string out = repair_code_fences(in);

    EXPECT_NE(out.find("```cpp\n#include <vector>"), std::string::npos) << out;
    EXPECT_NE(out.find("int main() {}\n```"), std::string::npos) << out;
    EXPECT_EQ(out.find("\n`\n"), std::string::npos) << out;
}

TEST(ParserTest, RepairCodeFences_LeavesValidFenceAlone) {
    const std::string in = "```cpp\nint x;\n```\n";

    EXPECT_EQ(repair_code_fences(in), in);
}

TEST(ParserTest, RepairCodeFences_ClosesAnUnterminatedBlock) {
    // Section extraction can cut a page between a fence and its partner; leaving it
    // open would swallow everything after it.
    const std::string out = repair_code_fences("`\nint x;\n");

    EXPECT_EQ(out, "```cpp\nint x;\n```\n");
}

TEST(ParserTest, RepairCodeFences_IgnoresBackticksInsideCode) {
    const std::string in = "```\na line with `inline` code\n```\n";

    EXPECT_EQ(repair_code_fences(in), in);
}

// ── fix_empty_links ─────────────────────────────────────────────────────────

TEST(ParserTest, FixEmptyLinks_KeepsTextDropsDeadTarget) {
    EXPECT_EQ(fix_empty_links("| [atomic_bool](<>) | yes |"), "| atomic_bool | yes |");
    EXPECT_EQ(fix_empty_links("[text]()"), "text");
    EXPECT_EQ(fix_empty_links("[text](< >)"), "text");
}

TEST(ParserTest, FixEmptyLinks_LeavesRealLinksAlone) {
    const std::string in = "[vector](<https://www.cppreference.com/cpp/container/vector>)";

    EXPECT_EQ(fix_empty_links(in), in);
}

TEST(ParserTest, FixEmptyLinks_HandlesLabelWithoutLink) {
    EXPECT_EQ(fix_empty_links("a [note] here"), "a [note] here");
}

// ── tidy_text_lines ─────────────────────────────────────────────────────────

TEST(ParserTest, TidyTextLines_StripsTrailingSpaceOutsideCode) {
    EXPECT_EQ(tidy_text_lines("prose   \nnext"), "prose\nnext");
}

TEST(ParserTest, TidyTextLines_ExpandsTabs) {
    EXPECT_EQ(tidy_text_lines("a\tb"), "a    b");
}

TEST(ParserTest, TidyTextLines_KeepsTrailingSpaceInsideCode) {
    // Trailing whitespace outside code is an accidental hard line break; inside a
    // fenced example it belongs to the code and stays.
    const std::string in = "```cpp\nint x;   \n```\n";

    EXPECT_EQ(tidy_text_lines(in), in);
}

TEST(ParserTest, TidyTextLines_ExpandsTabsInsideCodeToo) {
    // A tab is the same character wherever it appears, and the lint rule does not
    // exempt fenced blocks.
    EXPECT_EQ(tidy_text_lines("```cpp\na\tb\n```\n"), "```cpp\na    b\n```\n");
}

// ── fix_angle_bracket_labels ────────────────────────────────────────────────

TEST(ParserTest, FixAngleBracketLabels_PutsHeaderNamesInCodeSpans) {
    // The raw label is taken for an HTML tag, so the link renders with no text.
    EXPECT_EQ(fix_angle_bracket_labels("[<charconv>](<https://example.com/a>)"),
              "[`<charconv>`](<https://example.com/a>)");
}

TEST(ParserTest, FixAngleBracketLabels_LeavesCleanLabels) {
    const std::string in = "[std::from_chars](<https://example.com/a>)";

    EXPECT_EQ(fix_angle_bracket_labels(in), in);
}

TEST(ParserTest, FixAngleBracketLabels_DoesNotDoubleBacktick) {
    const std::string in = "[`<simd>`](<https://example.com/a>)";

    EXPECT_EQ(fix_angle_bracket_labels(in), in);
}

TEST(ParserTest, FixAngleBracketLabels_RequiresALink) {
    // A bracketed angle pair in prose is a note, not a link; nothing to protect.
    const std::string in = "the <vector> header [see <algorithm>] here";

    EXPECT_EQ(fix_angle_bracket_labels(in), in);
}

// ── unwrap_citation_links ───────────────────────────────────────────────────

TEST(ParserTest, UnwrapCitationLinks_DropsDeadFootnoteAnchors) {
    // The references block is trimmed with the other trailing noise, so these point
    // at a target the delivered document does not contain.
    EXPECT_EQ(unwrap_citation_links("[1](<#cite_note-1>)"), "1");
    EXPECT_EQ(unwrap_citation_links("[\xe2\x86\x91](<#cite_ref-1>)"), "\xe2\x86\x91");
    EXPECT_EQ(unwrap_citation_links("[to top](<#top>)"), "to top");
}

TEST(ParserTest, UnwrapCitationLinks_KeepsLinksThatResolve) {
    const std::string in = "[Member types](<#Member_types>)";

    EXPECT_EQ(unwrap_citation_links(in), in);
}

TEST(ParserTest, UnwrapCitationLinks_LeavesExternalLinksAlone) {
    const std::string in = "[feature_test](<https://example.com/cpp/feature_test#cpp_lib_x>)";

    EXPECT_EQ(unwrap_citation_links(in), in);
}

TEST(ParserTest, UnwrapCitationLinks_ToleratesAnEmptyTarget) {
    // fix_empty_links normally runs first; this must not read past the end.
    EXPECT_EQ(unwrap_citation_links("[x](<>)"), "[x](<>)");
}

// ── renumber_headings ───────────────────────────────────────────────────────

TEST(ParserTest, RenumberHeadings_DropsSectionLevels) {
    // The document is written as "# title" plus the page's own "###" sections, which
    // skips two levels straight out of the gate.
    const std::string out = renumber_headings("# std::vector\n\n### Example\n\n#### Nested\n");

    EXPECT_NE(out.find("## Example"), std::string::npos) << out;
    EXPECT_NE(out.find("### Nested"), std::string::npos) << out;
    EXPECT_NE(out.find("# std::vector"), std::string::npos) << out;
}

TEST(ParserTest, RenumberHeadings_LeavesTitleAndProse) {
    const std::string in = "# Title\n\ntext about ### not a heading\n";

    EXPECT_EQ(renumber_headings(in), in);
}

TEST(ParserTest, RenumberHeadings_IgnoresHeadingsInsideCode) {
    const std::string in = "```cpp\n### not a heading\n```\n";

    EXPECT_EQ(renumber_headings(in), in);
}

// ── finalize_markdown_layout ────────────────────────────────────────────────

TEST(ParserTest, FinalizeLayout_OneBlankLineBetweenBlocks) {
    EXPECT_EQ(finalize_markdown_layout("a\n\n\n\nb\n"), "a\n\nb\n");
}

TEST(ParserTest, FinalizeLayout_EndsWithExactlyOneNewline) {
    EXPECT_EQ(finalize_markdown_layout("a\n\n\n"), "a\n");
    EXPECT_EQ(finalize_markdown_layout("a"), "a\n");
}

TEST(ParserTest, FinalizeLayout_BlankLinesAroundFences) {
    const std::string out = finalize_markdown_layout("text\n```cpp\nint x;\n```\nmore\n");

    EXPECT_NE(out.find("text\n\n```cpp"), std::string::npos) << out;
    EXPECT_NE(out.find("```\n\nmore"), std::string::npos) << out;
}

TEST(ParserTest, FinalizeLayout_KeepsBlankLineInsideCode) {
    const std::string in = "```cpp\nint a;\n\nint b;\n```\n";

    EXPECT_EQ(finalize_markdown_layout(in), in);
}

TEST(ParserTest, FinalizeLayout_EmptyInputStaysEmpty) {
    EXPECT_EQ(finalize_markdown_layout("\n\n\n"), "");
}

// ── the passes wired into the page conversion ───────────────────────────────

TEST(ParserTest, Convert_FencesExampleCodeWithLanguage) {
    const char* html = R"(
<html><body>
<h1>std::vector</h1>
<h3>Template parameters</h3>
<p>Body.</p>
<h3>Example</h3>
<pre><code>#include &lt;vector&gt;
int main() { std::vector&lt;int&gt; v; }</code></pre>
</body></html>)";

    const std::string result = convert_html_to_markdown(html);

    EXPECT_NE(result.find("```cpp\n#include <vector>"), std::string::npos) << result;
    EXPECT_NE(result.find("## Example"), std::string::npos) << result;

    // Exactly two fence lines: the example is opened and closed, never left dangling,
    // and html_md's one-backtick marker is gone from the output entirely.
    int fences = 0;
    for (const auto& line : split_lines_for_test(result))
    {
        if (line.starts_with("```")) { ++fences; }
    }
    EXPECT_EQ(fences, 2) << result;
    EXPECT_EQ(result.find("\n`\n"), std::string::npos) << result;
}

TEST(ParserTest, Convert_OutputEndsWithNewline) {
    const char* html = "<html><body><h1>P</h1><h3>Template parameters</h3><p>Body.</p></body></html>";

    const std::string result = convert_html_to_markdown(html);

    ASSERT_FALSE(result.empty());
    EXPECT_EQ(result.back(), '\n');
    EXPECT_NE(result, std::string{}) << "every dump must end with exactly one newline";
}

// ── fence_unmarked_code ─────────────────────────────────────────────────────

TEST(ParserTest, FenceUnmarkedCode_FencesADirectiveRun) {
    // cppreference writes some declarations in plain <p> markup, so they arrive with
    // no fence at all and `#include <string>` parses as a heading.
    const std::string out = fence_unmarked_code("Before\n#include <vector>\n#include <string>\nAfter\n");

    EXPECT_NE(out.find("```cpp\n#include <vector>\n#include <string>\n```"), std::string::npos) << out;
    EXPECT_NE(out.find("Before\n\n```cpp"), std::string::npos) << out;
    EXPECT_NE(out.find("```\n\nAfter"), std::string::npos) << out;
}

TEST(ParserTest, FenceUnmarkedCode_FencesALoneDirective) {
    const std::string out = fence_unmarked_code("text\n#include <version>\nmore\n");

    EXPECT_NE(out.find("```cpp\n#include <version>\n```"), std::string::npos) << out;
}

TEST(ParserTest, FenceUnmarkedCode_LeavesProseThatEndsInSemicolon) {
    // A single line whose only code-like feature is a trailing ';' is prose, and
    // inventing a code block out of it is worse than the lint finding it would fix.
    const std::string in = "Note that the behaviour is undefined;\n";

    EXPECT_EQ(fence_unmarked_code(in), in);
}

TEST(ParserTest, FenceUnmarkedCode_LeavesFencedCodeAlone) {
    const std::string in = "```cpp\nint x;\n```\n";

    EXPECT_EQ(fence_unmarked_code(in), in);
}

TEST(ParserTest, FenceUnmarkedCode_FencesAStatementRun) {
    const std::string out = fence_unmarked_code("x\nstruct rank<T[]> : std::size_t {};\nconstexpr int k = 3;\ny\n");

    EXPECT_NE(out.find("```cpp\nstruct rank<T[]>"), std::string::npos) << out;
}

// ── the two behaviours the nested-label scan unlocked ───────────────────────

TEST(ParserTest, UnwrapCitationLinks_HandlesNestedFootnoteLabel) {
    EXPECT_EQ(unwrap_citation_links("[[1]](<#cite_note-1>)"), "[1]");
}

TEST(ParserTest, FixEmptyLinks_HandlesNestedLabel) {
    EXPECT_EQ(fix_empty_links("[[1]](<>)"), "[1]");
}

TEST(ParserTest, FinalizeLayout_BlankLineBeforeAGluedList) {
    // CommonMark folds items into the paragraph above them when no blank line
    // separates the two, so the list never becomes a list.
    const std::string out = finalize_markdown_layout("para\n- one\n- two\n");

    EXPECT_EQ(out, "para\n\n- one\n- two\n");
}

TEST(ParserTest, FinalizeLayout_NoBlankBetweenConsecutiveItems) {
    const std::string in = "- one\n- two\n";

    EXPECT_EQ(finalize_markdown_layout(in), in);
}

TEST(ParserTest, RepairCodeFences_SplitsAMarkerGluedToATableRow) {
    // html_md writes the closing backticks and then the markup that followed the
    // <pre>, so the closer never stands alone. Left as-is, every heading after this
    // point reads as code and the fence count never comes back in balance.
    const std::string in = "text\n`\nint x;\n` | [(since C++26)](<https://example.com>) |\nmore\n";

    const std::string out = repair_code_fences(in);

    EXPECT_NE(out.find("```cpp\nint x;\n```"), std::string::npos) << out;
    EXPECT_NE(out.find("| [(since C++26)](<https://example.com>) |"), std::string::npos) << out;

    int fences = 0;
    for (const auto& line : split_lines_for_test(out))
    {
        if (line.starts_with("```")) { ++fences; }
    }
    EXPECT_EQ(fences % 2, 0) << out;
}

TEST(ParserTest, RepairCodeFences_HeadingClosesAnOpenBlock) {
    // A heading is never inside an example, so trusting the structure over the
    // running marker count keeps one stray marker from swallowing the page.
    const std::string out = repair_code_fences("`\nint x;\n## Notes\n\nprose\n");

    EXPECT_NE(out.find("```\n## Notes"), std::string::npos) << out;
}

TEST(ParserTest, RepairCodeFences_DropsAMarkerWithNothingToFence) {
    // The other half of this block was trimmed away. Emitting it would open a block
    // that runs to the end of the document.
    const std::string out = repair_code_fences("prose\n`\n\n## Example\n");

    EXPECT_EQ(out.find("```"), std::string::npos) << out;
    EXPECT_NE(out.find("prose"), std::string::npos) << out;
}

TEST(ParserTest, RepairCodeFences_LeavesRawStringLiteralInCodeAlone) {
    // A line inside an example may legitimately start with a backtick; only a tail
    // that looks like a table row is treated as a glued marker.
    const std::string in = "```cpp\nauto s = R\"(a|b)\";\n```\n";

    EXPECT_EQ(repair_code_fences(in), in);
}

TEST(ParserTest, FixListStructure_JoinsABareMarkerWithItsText) {
    // cppreference builds description lists out of divs, so the converter writes the
    // marker on one line and the item on the next. That renders as an empty list item
    // followed by an unrelated paragraph.
    const std::string out = fix_list_structure("1)\nreplacement field without a format specification\n");

    EXPECT_EQ(out, "1) replacement field without a format specification\n") << out;
}

TEST(ParserTest, FixListStructure_KeepsConsecutiveItemsOneList) {
    // A blank line between two ordered items makes two lists, and the second restarts
    // its numbering, so the document loses the fact that these are one list.
    const std::string out = fix_list_structure("1) first\n\n2) second\n");

    EXPECT_EQ(out, "1) first\n2) second\n") << out;
}

TEST(ParserTest, FixListStructure_DedentsAnItemWithNoParent) {
    // An indented item under a flattened table row invents a nesting level the
    // document does not have, which is both wrong and a lint error.
    const std::string out = fix_list_structure("| - prose row\n  - nested item\n");

    EXPECT_NE(out.find("\n- nested item\n"), std::string::npos) << out;
}

TEST(ParserTest, FixListStructure_LeavesARealNestAlone) {
    const std::string in = "- outer\n  - inner\n";

    EXPECT_EQ(fix_list_structure(in), in);
}

TEST(ParserTest, FixListStructure_LeavesCodeAlone) {
    const std::string in = "```cpp\n1)\nint x;\n```\n";

    EXPECT_EQ(fix_list_structure(in), in);
}

// ── repair_tables ───────────────────────────────────────────────────────────

TEST(ParserTest, RepairTables_AddsTheDelimiterRowTheFormatRequires) {
    // html_md renders a <tbody> table as bare rows and never writes the delimiter
    // row, so a renderer takes the bars literally and the table becomes prose.
    const std::string out = repair_tables(
        "| first, last | the range of elements to sort |\n"
        "| r | the range of elements to sort |\n");

    EXPECT_NE(out.find("| --- | --- |"), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_KeepsALabelRowAsTheHeader) {
    const std::string out = repair_tables("| Type | Definition |\n| `value_type` | `T` |\n");

    EXPECT_NE(out.find("| Type | Definition |\n| --- | --- |\n"), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_DoesNotPromoteADataRow) {
    // cppreference writes no <th>, so the label row is a guess. A single row is
    // never one: there would be no body left under it.
    const std::string out = repair_tables("| T | element type |\n");

    EXPECT_NE(out.find("| | |\n"), std::string::npos) << out;
    EXPECT_EQ(out.find("| T | element type |\n| --- |"), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_DropsTheSeparatorColumn) {
    // Every description row carries a lone '-' between the term and its text. A real
    // table says that with the delimiter row, and the column renders as noise.
    const std::string out = repair_tables("| T | - | the type |\n| Extent | - | the count |\n");

    EXPECT_EQ(out.find("| - |"), std::string::npos) << out;
    EXPECT_NE(out.find("| T | the type |"), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_JoinsACellThatContinuesOnTheNextLine) {
    // A cell that held block content continues on the next line with no leading bar.
    // Left alone, the continuation becomes a paragraph outside the table.
    const std::string out = repair_tables("| [wait](<u>) \n(C++20) | blocks the thread |\n");

    EXPECT_NE(out.find("| [wait](<u>)<br>(C++20) | blocks the thread |"), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_PromotesAHeadingThatWasGluedIntoARow) {
    // The converter swallows the group headings cppreference puts between member
    // functions. A heading cannot live in a cell, so it closes the table above it.
    const std::string out = repair_tables("| a | b |\n| ##### Observers |\n| c | d |\n");

    EXPECT_NE(out.find("#### Observers"), std::string::npos) << out;
    EXPECT_EQ(out.find("##### Observers"), std::string::npos) << out;
    EXPECT_NE(out.find("| | |\n| --- | --- |\n| a | b |"), std::string::npos) << out;
    EXPECT_NE(out.find("#### Observers\n\n| | |\n| --- | --- |\n| c | d |"), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_KeepsABarInsideAMemberName) {
    // `operator|=` is one name. Splitting it makes three cells and loses the link.
    const std::string out = repair_tables("| [operator&=operator|=operator^=](<u>) | bitwise |\n");

    EXPECT_NE(out.find("operator\\|=operator^="), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_PadsARaggedRowSoNothingIsLost) {
    // GFM drops every cell past the delimiter row's count, and cppreference tables
    // are ragged: one row carries a version column that the others do not.
    const std::string out = repair_tables("| Type | Definition |\n| a | b | c |\n");

    EXPECT_NE(out.find("| Type | Definition | |"), std::string::npos) << out;
    EXPECT_NE(out.find("| a | b | c |"), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_DropsARowWithNoContent) {
    // The syntax diagrams are spaced with empty border rows, which would otherwise
    // become a one-column table of nothing.
    const std::string out = repair_tables("|  |\n");

    EXPECT_EQ(out.find('|'), std::string::npos) << out;
}

TEST(ParserTest, RepairTables_LeavesCodeAlone) {
    const std::string in = "```cpp\nauto s = \"a | b\";\n```\n";

    EXPECT_EQ(repair_tables(in), in);
}

TEST(ParserTest, FixInPageLinks_RewritesAMediaWikiAnchor) {
    // Headings in the delivered document produce GitHub-style anchors; the source's
    // underscores and capitalisation match nothing.
    const std::string out = fix_in_page_links("see [notes](<#Member_types>)\n\n## Member types\n");

    EXPECT_NE(out.find("[notes](<#member-types>)"), std::string::npos) << out;
}

TEST(ParserTest, FixInPageLinks_KeepsATitleOnTheTarget) {
    // The converter emits `(<#Notes> "notes")` more often than a bare target, and a
    // scanner that looks for `>)` gives up on the first one of those -- silently, on a
    // line where any earlier link has already been rewritten.
    const std::string out = fix_in_page_links("[a](<https://x/y> \"y\") then [b](<#Notes> \"notes\")\n\n## Notes\n");

    EXPECT_NE(out.find("[b](<#notes> \"notes\")"), std::string::npos) << out;
    EXPECT_NE(out.find("[a](<https://x/y> \"y\")"), std::string::npos) << out;
}

TEST(ParserTest, FixInPageLinks_UnwrapsALinkToATrimmedSection) {
    // The section was removed as noise, so no anchor matches. The words are the useful
    // part; the link is a dead end.
    const std::string out = fix_in_page_links("see [external links](<#External_links>) for more\n\n## Notes\n");

    EXPECT_NE(out.find("see external links for more"), std::string::npos) << out;
    EXPECT_EQ(out.find("[external links]"), std::string::npos) << out;
}

TEST(ParserTest, FixInPageLinks_LeavesAbsoluteLinksAndCodeAlone) {
    const std::string in = "[x](<https://en.cppreference.com/cpp/vector>)\n\n```cpp\nint* p;  // &a\n```\n";

    EXPECT_EQ(fix_in_page_links(in), in);
}
