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

export module cppreference.config:defaults_only;

namespace cppreference::config
{
    // Selects the Config construction that reads no file at all. A server started
    // without a config.json gets every default, which is exactly what an empty
    // document produces, so the two paths cannot drift apart.
    export struct DefaultsOnly
    {
    };
} // namespace cppreference::config
