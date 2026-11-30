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

module;

#include <cstddef>
#include <string_view>

export module cppreference.config:numeric_setting;

namespace cppreference::config
{
    // One validated numeric setting: the key a config file may leave out, the
    // default that fills it, and the range a written value has to land in.
    //
    // They share a type because they share a fate -- a default outside its own
    // bounds is a startup failure no file can write away. Keeping the three
    // together is what lets the seeding, the bounds check and the error text all
    // come from one row instead of three places that can disagree.
    //
    // Bounds are size_t to match the config fields: comparing a signed field
    // against an unsigned bound would convert the field and let an out-of-range
    // value through. Upper bounds are not optional either, and not only because
    // they are the only thing standing between a file and a TTL of a hundred
    // years. They used to be the sole defence against a negative number too: the
    // library read it as a signed integer and cast it into the unsigned field, so
    // -5 arrived as a huge size_t. It checks the fit against the target type now,
    // so a negative is refused on the read -- a lower-bound-only row would still
    // accept every oversized positive.
    //
    // A partition the primary imports without re-exporting: the row type belongs
    // to the loader's table, not to what a caller of Config can name.
    export struct NumericSetting
    {
        std::string_view key;
        size_t default_value;
        size_t min_value;
        size_t max_value;
    };
} // namespace cppreference::config
