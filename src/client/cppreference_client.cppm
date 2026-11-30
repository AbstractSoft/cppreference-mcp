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

export module cppreference.client;

// Primary module interface unit for the HTTP client layer: the client itself and
// the retry budget that bounds it.
//
// Both are exported, and for different reasons. RetryBudget and its two constants
// are part of what the server reads -- caller_wait_timeouts sizes the wait the
// thread pool commits to -- while the client's own shape is deliberately thinner
// than it used to be: no httplib type reaches past the implementation unit, so
// importing cppreference.client does not put cpp-httplib on a consumer's search
// path. The firewall target is what keeps that promise.

export import :retry_budget;
export import :client;
