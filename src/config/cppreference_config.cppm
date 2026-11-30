export module cppreference.config;

// Primary module interface unit for configuration: the loader, the four section
// types it produces, and the tag that selects the no-file path.
//
// :numeric_setting is imported rather than re-exported. The row type behind the
// settings table belongs to the loader — a caller reads validated values out of a
// Config, never a range descriptor — and keeping it out of the exported surface is
// what stops the table's shape becoming someone else's contract.
//
// The configuration library itself is imported by the partitions that describe a
// binding, and the primary deliberately does not re-export it: an importer of
// cppreference.config gets section structs, not the JSON document they were read
// from. The link is PUBLIC all the same, because the section partitions' bodies
// name the library and a consumer's compiler has to be able to load its interface.

import :numeric_setting;
export import :defaults_only;
export import :cache_config;
export import :client_config;
export import :content_config;
export import :server_config;
export import :application_config;
export import :config;
