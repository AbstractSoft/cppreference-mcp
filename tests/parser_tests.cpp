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

using namespace cppreference::parser;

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
