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
    std::string get_exe_dir()
    {
#if defined(__APPLE__)
        char path[PATH_MAX];
        uint32_t size = sizeof(path);
        if (_NSGetExecutablePath(path, &size) == 0)
        {
            return std::filesystem::path{path}.parent_path().string();
        }
#elif defined(__linux__)
        char path[PATH_MAX];
        ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
        if (len != -1)
        {
            path[len] = '\0';
            return std::filesystem::path{path}.parent_path().string();
        }
#endif
        return {};
    }
} // namespace

int main()
{
    std::string config_path = "config.json";

    // Prefer a config in the working directory, falling back to the one next
    // to the executable.
    if (!std::filesystem::exists(config_path))
    {
        if (auto exe_dir = get_exe_dir(); !exe_dir.empty())
        {
            if (auto fallback_path = exe_dir + "/" + config_path; std::filesystem::exists(fallback_path))
            {
                config_path = fallback_path;
            }
        }
    }

    try
    {
        // A missing config.json is not a failure: every section and key has a
        // default, so the server starts from those — the same values an empty
        // document yields — and logs the port it bound. A file that exists but
        // cannot be read stays fatal, because the operator meant to configure
        // this process and something about it is wrong.
        const cppreference::config::Config cfg = [&]
        {
            if (std::filesystem::exists(config_path))
            {
                return cppreference::config::Config{config_path};
            }

            std::cerr << "Warning: no config.json found, starting with defaults\n";

            return cppreference::config::Config{cppreference::config::DefaultsOnly{}};
        }();

        cppreference::server::Server server{cfg};
        server.run();
    }
    catch (const std::exception& e)
    {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
