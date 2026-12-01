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

#include "gtest/gtest.h"
#include "server/file_dump.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <type_traits>

using namespace cppreference::server;

namespace
{
    std::filesystem::path unique_dump_directory()
    {
        static int counter = 0;
        return std::filesystem::temp_directory_path() /
               ("cppref-dumps-" + std::to_string(::getpid()) + "-" + std::to_string(++counter));
    }

    std::string read_file(const std::filesystem::path& path)
    {
        std::ifstream in{path};
        std::ostringstream body;
        body << in.rdbuf();
        return body.str();
    }

    std::size_t entry_count(const std::filesystem::path& directory)
    {
        std::size_t count = 0;
        for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator{directory})
        {
            ++count;
        }

        return count;
    }
} // namespace

class FileDumpTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        directory_ = unique_dump_directory();
    }

    void TearDown() override
    {
        std::error_code error;
        std::filesystem::remove_all(directory_, error);
    }

    std::filesystem::path directory_;
};

// The interface shape is the contract, the same one SqliteDb is held to: queries
// answer, commands act and report only by throwing. A count or a path creeping back
// onto a command is the regression this catches, at compile time, before a caller can
// ignore it and read a failed dump as a successful one.
TEST(FileDumpContract, QueriesAnswerAndCommandsReturnVoid)
{
    static_assert(std::is_void_v<decltype(file_dump::reset(std::declval<const std::filesystem::path&>()))>);
    static_assert(std::is_void_v<decltype(file_dump::write(std::declval<const std::filesystem::path&>(),
                                                           "title", "markdown", "html"))>);

    static_assert(std::is_same_v<decltype(file_dump::markdown_path(
                                     std::declval<const std::filesystem::path&>(), "title")),
                                 std::filesystem::path>);
    static_assert(std::is_same_v<decltype(file_dump::html_path(
                                     std::declval<const std::filesystem::path&>(), "title")),
                                 std::filesystem::path>);

    static_assert(std::is_base_of_v<std::runtime_error, file_dump::FileDumpError>);
    SUCCEED();
}

TEST_F(FileDumpTest, QueriesNameTheFilesTheCommandWrites)
{
    // The log line names a dump, and it reads that from a query rather than from the
    // write that produced it.
    EXPECT_EQ(file_dump::markdown_path(directory_, "cpp/container/map").filename().string(),
              "cpp_container_map.md");
    EXPECT_EQ(file_dump::html_path(directory_, "cpp/container/map").filename().string(),
              "cpp_container_map.html");
    EXPECT_EQ(file_dump::markdown_path(directory_, "std::atomic").parent_path(), directory_);
}

TEST_F(FileDumpTest, WritePutsTheMarkdownAndTheHtmlBesideIt)
{
    std::filesystem::create_directories(directory_);

    file_dump::write(directory_, "cpp/container/map", "# std::map\n", "<html>map</html>");

    // The title carries the path separator the site uses, so it becomes a file name
    // rather than a directory that does not exist.
    EXPECT_EQ(read_file(file_dump::markdown_path(directory_, "cpp/container/map")), "# std::map\n");
    EXPECT_EQ(read_file(file_dump::html_path(directory_, "cpp/container/map")), "<html>map</html>");
}

TEST_F(FileDumpTest, WriteOmitsTheHtmlWhenThePageCameFromTheCache)
{
    // The cache stores converted markdown, not the page, so a cache hit has no HTML.
    // The .md is still written -- that is the output being inspected -- and the
    // missing .html must not stop it.
    std::filesystem::create_directories(directory_);

    file_dump::write(directory_, "cpp/utility/optional", "# std::optional\n", "");

    EXPECT_EQ(read_file(file_dump::markdown_path(directory_, "cpp/utility/optional")),
              "# std::optional\n");
    EXPECT_FALSE(std::filesystem::exists(file_dump::html_path(directory_, "cpp/utility/optional")));
    EXPECT_EQ(entry_count(directory_), 1u);
}

TEST_F(FileDumpTest, WriteReplacesAnEarlierDumpOfTheSamePage)
{
    std::filesystem::create_directories(directory_);
    file_dump::write(directory_, "cpp/container/map", "old output", "old html");
    file_dump::write(directory_, "cpp/container/map", "new output", "new html");

    EXPECT_EQ(read_file(file_dump::markdown_path(directory_, "cpp/container/map")), "new output");
    EXPECT_EQ(entry_count(directory_), 2u);
}

// The reason the reset exists: a page served from the cache is not converted again,
// so without it the directory keeps output from a build that is no longer running,
// with nothing to tell the two apart.
TEST_F(FileDumpTest, ResetLeavesTheDirectoryEmptyAndKeepsIt)
{
    std::filesystem::create_directories(directory_);
    file_dump::write(directory_, "cpp/container/map", "old output", "old html");
    file_dump::write(directory_, "cpp/container/vector", "old output", "old html");
    ASSERT_EQ(entry_count(directory_), 4u);

    file_dump::reset(directory_);

    EXPECT_TRUE(std::filesystem::exists(directory_));
    EXPECT_TRUE(std::filesystem::is_directory(directory_));
    EXPECT_EQ(entry_count(directory_), 0u);
}

TEST_F(FileDumpTest, ResetCreatesADirectoryThatDoesNotExistYet)
{
    // First run: nothing to remove, and the directory has to exist afterwards or the
    // first conversion writes into nothing.
    file_dump::reset(directory_);

    EXPECT_TRUE(std::filesystem::is_directory(directory_));
}

TEST_F(FileDumpTest, WriteNamesTheFileItCouldNotCreate)
{
    // A directory that does not exist is the ordinary way this fails, and it must not
    // be silent: a stream that cannot open answers every insertion with silence, so
    // the dump would simply be missing from the directory whose job is to hold it.
    const std::filesystem::path missing = directory_ / "not-there";

    try
    {
        file_dump::write(missing, "cpp/container/map", "markdown", "html");
        FAIL() << "expected FileDumpError for an unwritable directory";
    }
    catch (const file_dump::FileDumpError& error)
    {
        EXPECT_EQ(error.operation(), "write");
        EXPECT_EQ(error.path(), missing / "cpp_container_map.md");
        EXPECT_NE(std::string{error.what()}.find("cpp_container_map.md"), std::string::npos);
    }
}

TEST_F(FileDumpTest, ResetRefusesARelativePath)
{
    // A relative path resolves against whoever started the process. Writing dumps
    // there is a quirk; deleting a tree there is someone else's work.
    try
    {
        file_dump::reset("files");
        FAIL() << "expected FileDumpError for a relative path";
    }
    catch (const file_dump::FileDumpError& error)
    {
        EXPECT_EQ(error.operation(), "clear");
        EXPECT_EQ(error.path(), "files");
        EXPECT_NE(std::string{error.what()}.find("relative"), std::string::npos) << error.what();
    }
}

TEST_F(FileDumpTest, ResetRefusesASymbolicLinkAndLeavesTheTarget)
{
    // An operator may point files/ at a scratch volume. Unlinking the link and
    // putting a plain directory in its place would send every later dump somewhere
    // nobody is reading.
    std::filesystem::create_directories(directory_);
    const std::filesystem::path target = directory_ / "real";
    const std::filesystem::path link = directory_ / "linked";

    std::filesystem::create_directories(target);
    std::ofstream{target / "keep.md"} << "precious";
    std::filesystem::create_directory_symlink(target, link);

    try
    {
        file_dump::reset(link);
        FAIL() << "expected FileDumpError for a symbolic link";
    }
    catch (const file_dump::FileDumpError& error)
    {
        EXPECT_EQ(error.operation(), "clear");
        EXPECT_NE(std::string{error.what()}.find("symbolic link"), std::string::npos) << error.what();
    }

    // Nothing went: not the link, not the directory it points at, not its contents.
    EXPECT_TRUE(std::filesystem::is_symlink(std::filesystem::symlink_status(link)));
    EXPECT_TRUE(std::filesystem::exists(target / "keep.md"));
}

TEST_F(FileDumpTest, ResetRefusesAFileStandingInTheWay)
{
    std::filesystem::create_directories(directory_);
    const std::filesystem::path occupied = directory_ / "occupied";
    std::ofstream{occupied} << "not a directory";

    try
    {
        file_dump::reset(occupied);
        FAIL() << "expected FileDumpError for a path that is a file";
    }
    catch (const file_dump::FileDumpError& error)
    {
        EXPECT_NE(std::string{error.what()}.find("not a directory"), std::string::npos)
            << error.what();
    }

    EXPECT_TRUE(std::filesystem::exists(occupied));
}

TEST_F(FileDumpTest, ResetNamesTheDirectoryItCouldNotClear)
{
    // A path under something that is a file, not a directory: remove_all reports
    // ENOTDIR, and the operator learns which path could not be cleared rather than
    // that clearing failed somewhere.
    std::filesystem::create_directories(directory_);
    const std::filesystem::path occupied = directory_ / "occupied";
    std::ofstream{occupied} << "not a directory";

    const std::filesystem::path nested = occupied / "dumps";

    try
    {
        file_dump::reset(nested);
        FAIL() << "expected FileDumpError for a path that is not under a directory";
    }
    catch (const file_dump::FileDumpError& error)
    {
        EXPECT_EQ(error.operation(), "clear");
        EXPECT_EQ(error.path(), nested);
    }
}
