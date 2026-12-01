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

export module cppreference.protocol;

// Primary module interface unit for the JSON-free half of the protocol: the era a
// request is served under, the mirrored streamable-HTTP headers a modern request
// must carry, and the seven facts the transport admission rules read.
//
// The dispatcher itself stays on the other side of this line for now. Protocol,
// ProtocolResponse, Verdict and the transport each carry a nlohmann::json through
// their signatures, and a module interface cannot export a type that only the
// global module fragment knows about — the same wall the configuration library hit
// and answered with an opaque view over its JSON. Until that firewall is designed,
// this module holds what needs no JSON, and the seam that does stays header-based
// and imports it.

export import :era;
export import :request_context;
export import :request_headers;
