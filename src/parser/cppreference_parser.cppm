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

export module cppreference.parser;

// Primary module interface unit for the HTML-to-markdown layer.
//
// The interface names std::string and nothing else. The converter this layer is
// built on — html_md, and gumbo behind it — appears only in the implementation
// unit, so a consumer of the parser needs neither of them on its include path and
// instantiates none of their templates. That is the same boundary the storage
// module keeps over sqlite, and the firewall target is what holds both to it.

export import :section;
export import :html_to_md;
