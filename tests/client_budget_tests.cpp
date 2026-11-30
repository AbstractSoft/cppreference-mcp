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

// The retry budget is an exported part of the client module: two constants, the
// deadline predicate, and the budget class the client runs each call against.
import cppreference.client;

#include "gtest/gtest.h"

#include <chrono>

using namespace cppreference::client;
using namespace std::chrono_literals;

namespace
{
    // A fixed origin keeps the predicate independent of wall-clock time.
    const auto origin = std::chrono::steady_clock::time_point{};
} // namespace

// ── The deadline predicate ──────────────────────────────────────────────────

TEST(RetryBudgetTest, FitsWhenBackoffAndOneMoreAttemptEndBeforeTheDeadline)
{
    // 20 ms of backoff plus a 30 ms attempt ends at 50 ms of a 100 ms window.
    EXPECT_TRUE(fits_before_deadline(origin, origin + 100ms, 30ms, 20ms));
}

TEST(RetryBudgetTest, NoRoomWhenTheBackoffAloneCrossesTheDeadline)
{
    EXPECT_FALSE(fits_before_deadline(origin, origin + 100ms, 30ms, 100ms));
}

TEST(RetryBudgetTest, NoRoomWhenTheAttemptWouldFinishAfterTheDeadline)
{
    // The backoff fits; the attempt that follows it does not. Counting only the
    // sleep is what let a backed-off request outlive the caller's wait.
    EXPECT_FALSE(fits_before_deadline(origin, origin + 100ms, 60ms, 50ms));
}

TEST(RetryBudgetTest, FinishingExactlyOnTheDeadlineIsNoRoom)
{
    EXPECT_FALSE(fits_before_deadline(origin, origin + 100ms, 50ms, 50ms));
}

TEST(RetryBudgetTest, ZeroBackoffStillNeedsRoomForOneAttempt)
{
    EXPECT_TRUE(fits_before_deadline(origin, origin + 100ms, 50ms, 0ms));
    EXPECT_FALSE(fits_before_deadline(origin, origin + 40ms, 50ms, 0ms));
}

// ── The budget itself ───────────────────────────────────────────────────────

TEST(RetryBudgetTest, WideWindowAcceptsTheFirstBackoff)
{
    const RetryBudget budget{1s, 10min};
    EXPECT_TRUE(budget.has_room_for(50ms));
}

TEST(RetryBudgetTest, WindowShorterThanOneAttemptRefusesEverything)
{
    // A 30 ms window cannot hold a 1 s attempt even with no sleep in front of
    // it, so the retry loops give up at once.
    const RetryBudget budget{1s, 30ms};
    EXPECT_FALSE(budget.has_room_for(0ms));
}

TEST(RetryBudgetTest, WindowFromTheConfigurationCoversTheDocumentedAttempts)
{
    // The default window is request_budget_timeouts attempts of the timeout,
    // so the first attempt plus its backoff always fits while a trailing
    // attempt after that window never does.
    const RetryBudget budget{1s};
    EXPECT_TRUE(budget.has_room_for(0ms));
    EXPECT_FALSE(budget.has_room_for(std::chrono::seconds{request_budget_timeouts}));
}

TEST(RetryBudgetTest, ClientGivesUpBeforeTheCallerStopsWaiting)
{
    // The caller waits one timeout longer than the client's own budget, so a
    // worker never sleeps past the response it is no longer going to send.
    EXPECT_EQ(caller_wait_timeouts, request_budget_timeouts + 1);
    EXPECT_GT(caller_wait_timeouts, 1);
}
