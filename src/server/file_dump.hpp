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

#ifndef CPPREFERENCE_FILE_DUMP_HPP
#define CPPREFERENCE_FILE_DUMP_HPP

// Free functions in a header, like the admission rules in http_policy.hpp, and for
// the same reason: the file system is the seam, and a unit test can drive these
// against a temporary directory without a server, a socket or a page.
//
// Command query separation, the same split the storage layer is built on. The two
// queries answer where a dump lives and change nothing; the two commands act, return
// nothing, and report a failure by throwing FileDumpError. There is no count or path
// handed back from a command for a caller to ignore, and no bool to mistake for
// success.
#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace cppreference::server::file_dump
{
    // The dump directory's error channel: a reset that could not clear, or a write
    // that could not open the file. It names the operation and the path, because
    // "the dump is not there" is the one thing a reader of the log has to know which
    // file it is about.
    //
    // A stream that cannot open reports nothing at all — every insertion is silently
    // dropped — so the check that turns that into a throw belongs to this layer and
    // not to its caller.
    class FileDumpError : public std::runtime_error
    {
    public:
        FileDumpError(std::string_view operation, const std::filesystem::path& path,
                      std::string_view detail)
            : std::runtime_error{std::format("{} {}: {}", operation, path.string(), detail)}
            , operation_{operation}
            , path_{path}
        {
        }

        // What was being done, e.g. "clear" or "write".
        [[nodiscard]] const std::string& operation() const noexcept { return operation_; }

        // The file or directory the failure is about.
        [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

    private:
        std::string operation_;
        std::filesystem::path path_;
    };

    namespace detail
    {
        // The file name a title becomes: a page title carries the `/` and the spaces
        // of a path, and a dump written under its own title would land in a directory
        // that does not exist.
        inline std::string stem(const std::string_view title)
        {
            std::string name{title};
            std::ranges::replace(name, '/', '_');
            std::ranges::replace(name, ' ', '_');

            return name;
        }
    } // namespace detail

    // ── Queries ───────────────────────────────────────────────────────────────

    // Where the two dumps of a title go. These are the paths the commands write to,
    // which is what lets a log line name a file without the write handing one back.
    [[nodiscard]] inline std::filesystem::path markdown_path(const std::filesystem::path& directory,
                                                             const std::string_view title)
    {
        return directory / (detail::stem(title) + ".md");
    }

    [[nodiscard]] inline std::filesystem::path html_path(const std::filesystem::path& directory,
                                                         const std::string_view title)
    {
        return directory / (detail::stem(title) + ".html");
    }

    // ── Commands ──────────────────────────────────────────────────────────────

    // Empties the directory and leaves it in place, so it always describes one run.
    //
    // The dumps exist to be read straight after a conversion, and a directory that
    // mixes runs answers the wrong question: the output of a previous build sits
    // beside the current one with nothing to tell them apart. A page served from the
    // cache is not converted again, so nothing would ever replace those files.
    //
    // The directory itself is removed and recreated rather than emptied entry by
    // entry: one call, one failure mode, and it cannot leave a half-cleared tree
    // behind.
    //
    // It is also the only function here that deletes, so its precondition is stated
    // and checked rather than left to the caller: an absolute path whose final
    // component is a directory or nothing at all. Two shapes are refused, and both
    // are reachable through a configuration the operator wrote:
    //
    //   - a relative path, which resolves against whoever started the process rather
    //     than against the program. Writing there is a quirk; deleting there is
    //     someone else's directory tree;
    //   - a symbolic link, which an operator may well use to point `files/` at a
    //     scratch volume. `remove_all` on a link unlinks the link and leaves the
    //     target (measured: it returns 1, the target and its contents survive), so the
    //     reset would replace the link with a plain directory and the dumps would
    //     silently stop arriving where they are read from.
    inline void reset(const std::filesystem::path& directory)
    {
        std::error_code ignored;

        if (!directory.is_absolute())
        {
            throw FileDumpError{"clear", directory, "relative path refused"};
        }

        if (std::filesystem::symlink_status(directory, ignored).type() ==
            std::filesystem::file_type::symlink)
        {
            throw FileDumpError{"clear", directory, "symbolic link refused"};
        }

        if (std::filesystem::exists(directory, ignored) &&
            !std::filesystem::is_directory(directory, ignored))
        {
            throw FileDumpError{"clear", directory, "not a directory"};
        }

        try
        {
            std::filesystem::remove_all(directory);
            std::filesystem::create_directories(directory);
        }
        catch (const std::exception& e)
        {
            throw FileDumpError{"clear", directory, e.what()};
        }
    }

    // `<title>.md`, and `<title>.html` when there is a page to write. An empty html
    // is not a failure: a page served from the cache has none, because the store
    // holds the converted markdown rather than the page, and the `.md` is the output
    // being inspected either way.
    inline void write(const std::filesystem::path& directory, const std::string_view title,
                      const std::string_view markdown, const std::string_view html)
    {
        const auto write_file = [&](const std::filesystem::path& path, const std::string_view body)
        {
            std::ofstream out{path};
            out << body;

            if (!out)
            {
                throw FileDumpError{"write", path, "cannot open for writing"};
            }
        };

        try
        {
            write_file(markdown_path(directory, title), markdown);

            if (!html.empty())
            {
                write_file(html_path(directory, title), html);
            }
        }
        catch (const std::filesystem::filesystem_error& e)
        {
            throw FileDumpError{"write", directory, e.what()};
        }
    }
} // namespace cppreference::server::file_dump

#endif // CPPREFERENCE_FILE_DUMP_HPP
