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

import cppreference.config;

#include "server/server.hpp"
#include <filesystem>
#include <iostream>
#include <system_error>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

namespace
{
    // Empty when the platform call cannot report the executable's location.
    std::filesystem::path get_exe_dir()
    {
#if defined(__APPLE__)
        char path[PATH_MAX];
        uint32_t size = sizeof(path);
        if (_NSGetExecutablePath(path, &size) == 0)
        {
            return std::filesystem::path{path}.parent_path();
        }
#elif defined(__linux__)
        char path[PATH_MAX];
        ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
        if (len != -1)
        {
            path[len] = '\0';
            return std::filesystem::path{path}.parent_path();
        }
#endif
        return {};
    }

    // The config.json that belongs to this executable, or an empty path meaning
    // "no file — use the defaults".
    //
    // Beside the binary is the only place it is looked for. A working directory is
    // not a configuration decision, so reading from one would make the same binary
    // behave differently depending on how it happened to be launched.
    std::filesystem::path find_config_file()
    {
        const auto exe_dir = get_exe_dir();
        if (exe_dir.empty())
        {
            std::cerr << "Warning: cannot locate the executable, starting with defaults\n";
            return {};
        }

        // operator/ keeps the separator bookkeeping to itself: the binary's
        // directory plus the file name, whatever platform either came from.
        auto config_file = exe_dir / "config.json";

        // The error_code overload because this runs outside main's try, where the
        // throwing one would terminate the process instead of reporting a reason.
        std::error_code inspected;
        if (std::filesystem::exists(config_file, inspected))
        {
            return config_file;
        }

        // Absence is the normal case for a binary shipped without a config file; a
        // path that cannot be inspected is not, so the two say different things.
        if (inspected)
        {
            std::cerr << "Warning: cannot inspect " << config_file.string() << ": "
                << inspected.message() << ", starting with defaults\n";
        }
        else
        {
            std::cerr << "Warning: no config.json at " << config_file.string()
                << ", starting with defaults\n";
        }

        return {};
    }

    // The configuration this process runs on: the config.json beside the executable,
    // or the defaults when it is not there.
    //
    // A missing file is not a failure — every section and key has a default, which is
    // what an empty document yields, and find_config_file() has already said which
    // path it looked at. A file that is present but cannot be read or parsed throws,
    // because the operator meant to configure this process and something about it is
    // wrong; main reports that and stops.
    cppreference::config::Config load_configuration()
    {
        const auto config_file = find_config_file();

        if (config_file.empty())
        {
            return cppreference::config::Config{};
        }

        return cppreference::config::Config{config_file.string()};
    }
} // namespace

int main()
{
    try
    {
        cppreference::server::Server server{load_configuration()};
        server.run();
    }
    catch (const std::exception& e)
    {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
