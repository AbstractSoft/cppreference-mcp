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

export module cppreference.client:retry_budget;

namespace cppreference::client
{
    // A tool call may spend this many per-request timeouts on HTTP attempts,
    // retries and backoff together. The retry loops stop as soon as another
    // attempt would not fit, so a backed-off request cannot outlive the wait its
    // caller committed to.
    export inline constexpr int request_budget_timeouts = 5;

    // The caller waits one timeout longer than the client's own budget: the
    // client then reports the failure itself, and the caller's timeout stays the
    // last resort for a request that wedged inside cpp-httplib.
    export inline constexpr int caller_wait_timeouts = request_budget_timeouts + 1;

    // True when waiting out `backoff` and then running one more full request still
    // ends before `deadline`. Split out from RetryBudget so it can be tested
    // against fixed time points instead of a wall clock.
    export [[nodiscard]] bool fits_before_deadline(
        std::chrono::steady_clock::time_point now,
        std::chrono::steady_clock::time_point deadline,
        std::chrono::milliseconds request_timeout,
        std::chrono::milliseconds backoff);

    // Wall-clock budget for a single Client call, started when the call starts.
    export class RetryBudget
    {
    public:
        // request_timeout * request_budget_timeouts.
        explicit RetryBudget(std::chrono::seconds request_timeout);

        // Same budget with an explicit window. Production calls use the ctor
        // above; tests pass a window short enough to exercise the deadline
        // arithmetic without waiting out five real timeouts.
        RetryBudget(std::chrono::seconds request_timeout, std::chrono::milliseconds total);

        // False once a backoff of `backoff` plus one more attempt would cross the
        // deadline. The callers return their failure on false instead of sleeping.
        [[nodiscard]] bool has_room_for(std::chrono::milliseconds backoff) const;

    private:
        std::chrono::milliseconds request_timeout_;
        std::chrono::steady_clock::time_point deadline_;
    };
} // namespace cppreference::client
