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

export module cppreference.protocol:era;

namespace cppreference::server
{
    // Which revision a request is being served under. The transport consults this
    // to pick the HTTP status, because the two eras disagree about whether an
    // error may travel on a non-2xx response.
    //
    // This is the piece of the protocol the transport can be argued about without
    // mentioning JSON at all, which is why it belongs to the module and not to the
    // seam above it.
    export enum class Era
    {
        Modern,  // per-request params._meta, stateless
        Legacy,  // initialize handshake
        Unknown  // the body never named a revision: framing failures only
    };
} // namespace cppreference::server
