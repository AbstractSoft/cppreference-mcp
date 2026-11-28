#include "gtest/gtest.h"

#include "cache/cache.hpp"
#include "db/sqlite_db.hpp"

#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <type_traits>
#include <vector>

using namespace cppreference;

namespace
{
    std::filesystem::path unique_db_path(const char* prefix)
    {
        static int counter = 0;
        return std::filesystem::temp_directory_path() /
               (std::string{prefix} + "-" + std::to_string(::getpid()) + "-" +
                std::to_string(++counter) + ".db");
    }

    void remove_db(const std::filesystem::path& path)
    {
        std::error_code error;
        std::filesystem::remove(path, error);
        std::filesystem::remove(path.string() + "-wal", error);
        std::filesystem::remove(path.string() + "-shm", error);
    }
} // namespace

class SqliteDbTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        path_ = unique_db_path("cppref-sqlite");
    }

    void TearDown() override
    {
        remove_db(path_);
    }

    std::filesystem::path path_;
};

TEST_F(SqliteDbTest, PutThenGetReturnsTheStoredValue)
{
    // Regression: get() reset the statement before reading the column, which
    // invalidated the pointer and made every lookup a miss.
    db::SqliteDb db{path_.string()};
    ASSERT_TRUE(db.put("page:cpp/container/vector", "hello", 300));

    const auto value = db.get("page:cpp/container/vector");
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(*value, "hello");
}

TEST_F(SqliteDbTest, MissingKeyReturnsNullopt)
{
    db::SqliteDb db{path_.string()};
    EXPECT_FALSE(db.get("page:absent").has_value());
}

TEST_F(SqliteDbTest, ExpiredEntryIsNotReturned)
{
    db::SqliteDb db{path_.string()};
    ASSERT_TRUE(db.put("page:expired", "stale", -1));
    EXPECT_FALSE(db.get("page:expired").has_value());
}

TEST_F(SqliteDbTest, RowCountAndSizeReflectStoredRows)
{
    // Regression: size_bytes() and row_count() had the same reset-before-read
    // bug, so cache eviction could never see the database grow.
    db::SqliteDb db{path_.string()};
    EXPECT_EQ(db.row_count(), 0u);
    // An empty database still has schema pages, so this only asserts that the
    // value is readable at all (the bug made it a constant 0).
    EXPECT_GT(db.size_bytes(), 0u);

    ASSERT_TRUE(db.put("page:a", std::string(4096, 'x'), 300));
    EXPECT_EQ(db.row_count(), 1u);
    EXPECT_GT(db.size_bytes(), 0u);

    ASSERT_TRUE(db.remove("page:a"));
    EXPECT_EQ(db.row_count(), 0u);
}

TEST_F(SqliteDbTest, RemoveDeletesTheEntry)
{
    db::SqliteDb db{path_.string()};
    ASSERT_TRUE(db.put("page:removed", "value", 300));
    ASSERT_TRUE(db.remove("page:removed"));
    EXPECT_FALSE(db.get("page:removed").has_value());
}

TEST_F(SqliteDbTest, EvictExpiredDropsStaleRows)
{
    db::SqliteDb db{path_.string()};
    ASSERT_TRUE(db.put("page:stale", "value", -1));
    ASSERT_TRUE(db.evict_expired());
    EXPECT_EQ(db.row_count(), 0u);
}

class CacheTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        path_ = unique_db_path("cppref-cache");
    }

    void TearDown() override
    {
        remove_db(path_);
    }

    std::filesystem::path path_;
};

TEST_F(CacheTest, RoundTripThroughCacheLayer)
{
    cache::Cache cache{path_.string(), 300, 50};
    ASSERT_TRUE(cache.put("page:cpp/container/map", "content"));

    const auto value = cache.get("page:cpp/container/map");
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(*value, "content");
}

TEST_F(CacheTest, SizeAndRowCountAreVisibleThroughCacheLayer)
{
    cache::Cache cache{path_.string(), 300, 50};
    ASSERT_TRUE(cache.put("page:x", std::string(8192, 'y')));

    EXPECT_EQ(cache.row_count(), 1u);
    EXPECT_GT(cache.size_bytes(), 0u);
}

TEST_F(CacheTest, RemoveThroughCacheLayer)
{
    cache::Cache cache{path_.string(), 300, 50};
    ASSERT_TRUE(cache.put("page:x", "value"));
    ASSERT_TRUE(cache.remove("page:x"));
    EXPECT_FALSE(cache.get("page:x").has_value());
}

// The lookup is a read. It has to be callable through a const reference, and
// the periodic cleanup it may trigger belongs to it, not to a separate lock
// acquisition.
TEST_F(CacheTest, GetIsCallableOnAConstCache)
{
    static_assert(std::is_same_v<decltype(&cache::Cache::get),
                                 std::optional<std::string> (cache::Cache::*)(std::string_view) const>);

    cache::Cache cache{path_.string(), 300, 50};
    ASSERT_TRUE(cache.put("page:const-read", "content"));

    const cache::Cache& read_only = cache;

    // Past the default check interval of 50, so the eviction branch runs on the
    // last iteration and the entry is still there afterwards.
    for (int call = 0; call < 51; ++call)
    {
        const auto value = read_only.get("page:const-read");
        ASSERT_TRUE(value.has_value()) << "call " << call;
        EXPECT_EQ(*value, "content");
    }

    EXPECT_EQ(cache.row_count(), 1u);
}

// Readers and one writer under the same mutex: the regression this guards is
// the gap that used to sit between the eviction lock and the read lock.
TEST_F(CacheTest, ConcurrentReadersAndWriterSerialise)
{
    cache::Cache cache{path_.string(), 300, 50};
    ASSERT_TRUE(cache.put("page:seed", "seeded"));

    std::atomic_flag failed{};
    std::vector<std::thread> workers;

    for (int reader = 0; reader < 4; ++reader)
    {
        workers.emplace_back([&cache, &failed]
        {
            for (int call = 0; call < 250; ++call)
            {
                if (!cache.get("page:seed").has_value())
                {
                    failed.test_and_set();
                }
            }
        });
    }

    workers.emplace_back([&cache, &failed]
    {
        for (int entry = 0; entry < 50; ++entry)
        {
            if (!cache.put("page:written-" + std::to_string(entry), "content"))
            {
                failed.test_and_set();
            }
        }
    });

    for (auto& worker : workers)
    {
        worker.join();
    }

    EXPECT_FALSE(failed.test_and_set());
    EXPECT_EQ(cache.row_count(), 51u);
}
