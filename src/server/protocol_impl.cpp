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

// Module implementation unit for cppreference.protocol.
//
// It declares and defines nothing. The three types in this module — Era,
// RequestContext, RequestHeaders — are values the seam reads, so each is complete
// inside its own interface partition and there is no out-of-line code to write.
//
// The file exists because a library target needs a source of its own: the
// partitions go in through the CXX_MODULES file set, and CMake (policy CMP0211)
// forbids listing one file in both places. An empty implementation unit is the
// honest way to satisfy that — it is compiled, it belongs to the module, and it
// contributes nothing — rather than hiding the module in an INTERFACE target that
// cannot build the interface it names.

module cppreference.protocol;
