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

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

export module cppreference.client:client;

namespace cppreference::client
{
    // cppreference.com over HTTP: the search page, then the rendered page behind
    // it. Retries on 429/503/522 inside a RetryBudget, so a call answers with its
    // own failure before the caller gives up waiting on it.
    //
    // The interface names no cpp-httplib type. That library's client is a
    // pointer-to-implementation held by impl, defined in the implementation unit,
    // and the mutex that guards it lives beside it -- one Client is shared by the
    // thread pool, and a Get() on the same httplib::Client from two threads is not
    // safe. Hiding the client also hides the ~Client() that would otherwise need it
    // complete at every destruction site, which is why the destructor is declared
    // here and defaulted there.
    // An href or a redirect's Location header as a page title: decoded, path only,
    // with no fragment or query. Exported for the suite the way the parser exports
    // its validity passes, because the shapes below are what leaked into cache keys.
    export std::string title_from_href(const std::string& href);

    export class Client
    {
    public:
        Client(std::string base_url, std::chrono::seconds timeout, std::size_t max_retries,
               std::size_t retry_delay_ms);
        ~Client();
        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;
        Client(Client&&) = delete;
        Client& operator=(Client&&) = delete;

        // The first </cpp/... path in the search results, and how many retries it
        // took to get there.
        std::pair<std::optional<std::string>, std::size_t> search(std::string_view query) const;

        // The rendered page behind a title, as HTML.
        std::optional<std::string> get_page_html(std::string_view title) const;

        // The wikitext of a page, through the MediaWiki revisions API. Declared and
        // defined, and called by nothing in this project or its tests — the page
        // content path goes to the rendered HTML instead. It is carried over
        // unchanged because a migration to modules is not the commit that decides
        // whether to delete a public entry point; that is a decision of its own.
        std::optional<std::string> get_page_content(std::string_view title) const;

    private:
        // The HTTP client and the lock that serializes its use.
        struct impl;

        std::string base_url_;
        std::chrono::seconds timeout_;
        std::size_t max_retries_;
        std::chrono::milliseconds retry_delay_;
        std::unique_ptr<impl> impl_;
    };
} // namespace cppreference::client
