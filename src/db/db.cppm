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

export module cppreference.db;

// Primary module interface unit for the storage layer. One partition per type,
// the same shape the configuration library uses, so the file-per-type rule this
// repo keeps for headers carries over into modules unchanged.
//
// :statement_guard is imported rather than re-exported on purpose. It is a detail
// of this module, and it names sqlite3_stmt* -- a type the C library owns. The
// firewall target proves what an importer can and cannot see: it compiles with no
// sqlite include directory, so the moment a sqlite type appears in an exported
// interface, that target stops building.

import :statement_guard;
export import :sqlite_error;
export import :sqlite_db;
