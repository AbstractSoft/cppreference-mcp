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

// Module implementation unit for cppreference.cache.
//
// There is nothing third-party to hide here: the layer below already turned sqlite
// into a module interface. What this unit keeps out of the interface is the
// definition of db::SqliteDb itself, so the destructor that frees the store is
// compiled once, in this translation unit, and not at every site that destroys a
// Cache.

module;

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

module cppreference.cache;

import cppreference.db;

namespace cppreference::cache
{
    namespace
    {
        // How many times the oldest row is older than the median is unknowable
        // here, so the eviction count is derived from bytes: cover the overage,
        // then take a tenth of the rows on top so the next write does not
        // immediately need this pass again.
        constexpr std::size_t headroom_percent = 10;

        // The meta key recording which converter wrote the rows. Renaming it would
        // make every existing store look written by an unknown build, which clears
        // the cache -- correct, but worth not doing by accident.
        constexpr std::string_view format_version_key = "converter_format_version";
    } // namespace

    Cache::Cache(std::string_view db_path, int64_t ttl_seconds, std::size_t max_size_mb,
                 std::size_t evict_check_interval, std::string_view format_version)
        : ttl_seconds_{ttl_seconds}
        , max_size_mb_{max_size_mb}
        , evict_check_interval_{std::max<std::size_t>(evict_check_interval, 1)}
        , format_version_{format_version}
        , db_{std::make_unique<db::SqliteDb>(db_path)}
    {
        ensure_format_version();
    }

    // Defined out of line for one destruction sequence shared by every importer
    // rather than an inline one per translation unit.
    Cache::~Cache() = default;

    std::optional<std::string> Cache::get(std::string_view key) const
    {
        std::lock_guard<std::mutex> lock{mutex_};

        if (++get_call_count_ % evict_check_interval_ == 0)
        {
            db_->evict_expired();
        }

        return db_->get(key);
    }

    void Cache::put(std::string_view key, std::string_view value) const
    {
        std::lock_guard<std::mutex> lock{mutex_};

        db_->evict_expired();
        enforce_size_limit();
        db_->put(key, value, ttl_seconds_);
    }

    void Cache::ensure_format_version() const
    {
        // A store with no recorded version was written before the check existed, so
        // its rows are as suspect as one that names a different converter. Both are
        // cleared: the pages are one request away, and serving conversion output
        // this build would no longer produce is the failure the client cannot see.
        const std::optional<std::string> stored = db_->get_meta(format_version_key);

        if (stored.has_value() && *stored == format_version_)
        {
            return;
        }

        db_->clear();
        db_->put_meta(format_version_key, format_version_);
        cleared_on_open_ = true;

        // The clear moves pages to the freelist and leaves page_count where it was,
        // and size_bytes() is page_count * page_size: an unreclaimed store reads as
        // full to every later write, which evicts the rows written after it for as
        // long as their TTL lasts. Measured 2026-12-01 in WAL mode on this schema:
        // 100 rows of 20 KB gave 503 pages and 2 060 288 bytes; DELETE alone changed
        // neither; VACUUM gave 3 pages and 12 288 bytes. One reclaim at startup is
        // what enforce_size_limit() declines to do mid-request.
        //
        // Its failure is the one error here left unpropagated, on purpose. The store
        // is correct without the reclaim -- it only holds its pages a while longer --
        // and a Cache that refuses to construct over a file-size optimization would
        // stop the server for something that has no effect on a single answer.
        try
        {
            db_->vacuum();
        }
        catch (const db::SqliteError&)
        {
        }
    }

    bool Cache::cleared_on_open() const noexcept
    {
        // Written by the constructor, read after it: nothing can hold the object
        // before construction finishes, so no synchronization is needed for a value
        // that never changes again.
        return cleared_on_open_;
    }

    void Cache::enforce_size_limit() const
    {
        if (max_size_mb_ == 0)
        {
            return;
        }

        const std::size_t max_bytes = max_size_mb_ * 1024ULL * 1024ULL;
        const std::size_t used_bytes = db_->size_bytes();

        if (used_bytes <= max_bytes)
        {
            return;
        }

        // The loop this replaces deleted one row at a time while the store still
        // measured over the limit -- a DELETE only frees pages inside the database,
        // it does not lower page_count, so an exhausted table left it spinning
        // forever. Counting first also means the size is read once rather than once
        // per row.
        const std::size_t rows = db_->row_count();

        if (rows == 0)
        {
            // Nothing stored, and nothing to reclaim without a VACUUM. Freeing the
            // pages is not this layer's decision to make mid-request.
            return;
        }

        const std::size_t overage_bytes = used_bytes - max_bytes;
        const std::size_t avg_row_bytes = std::max<std::size_t>(used_bytes / rows, 1);
        const std::size_t rows_for_overage = overage_bytes / avg_row_bytes + 1;
        const std::size_t headroom_rows = rows / headroom_percent;

        const std::size_t rows_to_evict = std::min(rows, rows_for_overage + headroom_rows);

        db_->evict_oldest(rows_to_evict);
    }
} // namespace cppreference::cache
