#ifndef CPPREFERENCE_CACHE_HPP
#define CPPREFERENCE_CACHE_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "db/sqlite_db.hpp"

namespace cppreference::cache
{
    // Best-effort document cache over SQLite, safe to use from several threads.
    //
    // Command Query Separation, carried through from the layer below: get()
    // answers and put() acts, and neither hands back a bool that a caller can
    // drop. Storage failures arrive as db::SqliteError, which leaves the choice
    // of what to do about them to the caller -- a failed write does not have to
    // fail the request whose page is already in hand.
    class Cache
    {
    public:
        Cache(std::string_view db_path, int64_t ttl_seconds, std::size_t max_size_mb,
              std::size_t evict_check_interval = 50);
        ~Cache() = default;
        Cache(const Cache&) = delete;
        Cache& operator=(const Cache&) = delete;
        Cache(Cache&&) = delete;
        Cache& operator=(Cache&&) = delete;

        // Returns the stored value, or std::nullopt when nothing is stored under
        // key -- absent and expired are the same answer to a caller. Throws
        // db::SqliteError when the read itself could not run.
        std::optional<std::string> get(std::string_view key) const;

        // Stores value under key, replacing whatever was there, and trims the
        // store back inside max_size_mb first. Throws db::SqliteError when the row
        // could not be written.
        void put(std::string_view key, std::string_view value) const;

    private:
        // Brings the store back under max_size_mb_, evicting the oldest rows. The
        // count is computed once rather than deleted one row at a time, because the
        // size signal is the file, and DELETE does not shrink a file.
        void enforce_size_limit() const;

        int64_t ttl_seconds_;
        std::size_t max_size_mb_;
        std::size_t evict_check_interval_;
        std::unique_ptr<db::SqliteDb> db_;
        mutable std::mutex mutex_;
        // Mutable because it only samples how often to run a cleanup pass: which
        // call number this is says nothing about what the cache holds.
        mutable std::atomic<int64_t> get_call_count_{0};
    };
} // namespace cppreference::cache

#endif // CPPREFERENCE_CACHE_HPP
