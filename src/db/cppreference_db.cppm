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
