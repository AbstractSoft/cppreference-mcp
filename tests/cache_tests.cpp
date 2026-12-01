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

// Both layers are modules now, and this file imports each of them directly rather
// than letting one reach the other: it names db::SqliteDb in the fixtures that
// build stores by hand, and cache::Cache in the tests above them.
import cppreference.cache;
import cppreference.db;

#include "gtest/gtest.h"

// The module keeps sqlite3.h to its own implementation unit — that is the whole
// point of the pimpl — so a consumer that wants the C API asks for it directly.
// These fixtures do: they build stores by hand, with a trigger that aborts inserts
// and a view where a table is expected, to reach the command-failure paths that a
// well-formed database cannot produce.
#include <sqlite3.h>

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

    // A BEFORE INSERT trigger that always aborts makes a write fail at step time
    // while every statement still prepares. That is what a *command* failure needs:
    // SQLite rejects a write against a view during prepare, so a view breaks the
    // constructor instead (see the view-backed fixture below).
    std::filesystem::path write_blocked_store(const std::filesystem::path& path)
    {
        sqlite3* db = nullptr;
        if (sqlite3_open(path.string().c_str(), &db) != SQLITE_OK)
        {
            sqlite3_close(db);
            return {};
        }

        const char* script =
            "CREATE TABLE cache (key TEXT PRIMARY KEY, content TEXT NOT NULL, expires_at INTEGER NOT NULL);"
            "CREATE TRIGGER block_inserts BEFORE INSERT ON cache"
            " BEGIN SELECT RAISE(ABORT, 'blocked by test trigger'); END;";

        if (sqlite3_exec(db, script, nullptr, nullptr, nullptr) != SQLITE_OK)
        {
            sqlite3_close(db);
            return {};
        }

        sqlite3_close(db);
        return path;
    }

    // A view named `cache`: the schema statement and the read queries are fine,
    // but a write statement cannot even be prepared against it, so the store
    // refuses to come up at all.
    std::filesystem::path write_view_backed_store(const std::filesystem::path& path)
    {
        sqlite3* db = nullptr;
        if (sqlite3_open(path.string().c_str(), &db) != SQLITE_OK)
        {
            sqlite3_close(db);
            return {};
        }

        if (sqlite3_exec(db,
                         "CREATE VIEW cache AS SELECT 'seed' AS key, 'content' AS content,"
                         " 999999999999 AS expires_at",
                         nullptr, nullptr, nullptr) != SQLITE_OK)
        {
            sqlite3_close(db);
            return {};
        }

        sqlite3_close(db);
        return path;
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

// The interface shape is the contract: queries answer, commands act and report
// only by throwing. A bool creeping back onto any of these is the regression
// this catches, at compile time, before a caller can ignore it.
TEST(SqliteDbContract, QueriesAnswerAndCommandsReturnVoid)
{
    static_assert(std::is_void_v<decltype(std::declval<const db::SqliteDb&>().put("k", "v", 1))>);
    static_assert(std::is_void_v<decltype(std::declval<const db::SqliteDb&>().put_meta("k", "v"))>);
    static_assert(std::is_void_v<decltype(std::declval<const db::SqliteDb&>().clear())>);
    static_assert(std::is_void_v<decltype(std::declval<const db::SqliteDb&>().vacuum())>);
    static_assert(std::is_void_v<decltype(std::declval<const db::SqliteDb&>().evict_expired())>);
    static_assert(std::is_void_v<decltype(std::declval<const db::SqliteDb&>().evict_oldest(1))>);

    static_assert(
        std::is_same_v<decltype(std::declval<const db::SqliteDb&>().get("k")), std::optional<std::string>>);
    static_assert(std::is_same_v<decltype(std::declval<const db::SqliteDb&>().get_meta("k")),
                                 std::optional<std::string>>);
    static_assert(std::is_same_v<decltype(std::declval<const db::SqliteDb&>().row_count()), std::size_t>);
    static_assert(std::is_same_v<decltype(std::declval<const db::SqliteDb&>().size_bytes()), std::size_t>);

    static_assert(std::is_base_of_v<std::runtime_error, db::SqliteError>);
    SUCCEED();
}

TEST_F(SqliteDbTest, PutThenGetReturnsTheStoredValue)
{
    // Regression: get() reset the statement before reading the column, which
    // invalidated the pointer and made every lookup a miss.
    db::SqliteDb db{path_.string()};
    db.put("page:cpp/container/vector", "hello", 300);

    const auto value = db.get("page:cpp/container/vector");
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(*value, "hello");
}

TEST_F(SqliteDbTest, MissingKeyAnswersNulloptRatherThanFailing)
{
    // Absence is an answer. If this threw, the server could not tell "not cached"
    // from "the store is broken" -- and a throw here fails the test on its own,
    // which is what the no-throw half used to assert.
    db::SqliteDb db{path_.string()};
    EXPECT_FALSE(db.get("page:absent").has_value());
}

TEST_F(SqliteDbTest, ExpiredEntryIsNotReturned)
{
    db::SqliteDb db{path_.string()};
    db.put("page:expired", "stale", -1);
    EXPECT_FALSE(db.get("page:expired").has_value());
}

TEST_F(SqliteDbTest, RowCountAndSizeReflectStoredRows)
{
    // Regression: size_bytes() and row_count() had the same reset-before-read bug,
    // so cache eviction could never see the store grow.
    db::SqliteDb db{path_.string()};
    EXPECT_EQ(db.row_count(), 0u);
    // An empty database still has schema pages, so this only asserts that the
    // value is readable at all (the bug made it a constant 0).
    EXPECT_GT(db.size_bytes(), 0u);

    db.put("page:a", std::string(4096, 'x'), 300);
    EXPECT_EQ(db.row_count(), 1u);
    EXPECT_GT(db.size_bytes(), 0u);
}

TEST_F(SqliteDbTest, EvictExpiredDropsStaleRows)
{
    db::SqliteDb db{path_.string()};
    db.put("page:stale", "value", -1);
    db.evict_expired();
    EXPECT_EQ(db.row_count(), 0u);
}

TEST_F(SqliteDbTest, MetaRoundTripsAndOutlivesClear)
{
    db::SqliteDb db{path_.string()};

    // A store that has never recorded anything answers "absent", which is the
    // first run over a database file written before the meta table existed.
    EXPECT_FALSE(db.get_meta("converter_format_version").has_value());

    db.put("page:a", "value", 300);
    db.put_meta("converter_format_version", "1");
    db.clear();

    // clear() drops cached pages and nothing else: the meta row describes the
    // store, and dropping it too would make the next run clear the store again.
    EXPECT_EQ(db.row_count(), 0u);
    EXPECT_FALSE(db.get("page:a").has_value());

    const std::optional<std::string> version = db.get_meta("converter_format_version");
    ASSERT_TRUE(version.has_value());
    EXPECT_EQ(*version, "1");
}

// The reason Cache::ensure_format_version() vacuums rather than only clearing: a
// DELETE frees pages inside the file and leaves the file the size it was, and the
// size every write is measured against is the file.
TEST_F(SqliteDbTest, ClearLeavesTheFileSizeAndVacuumReclaimsIt)
{
    db::SqliteDb db{path_.string()};

    const std::string body(20 * 1024, 'x');
    for (int row = 0; row < 100; ++row)
    {
        db.put("page:" + std::to_string(row), body, 300);
    }

    const std::size_t grown = db.size_bytes();
    ASSERT_GT(grown, 100u * 1024u) << "the fixture never grew the store";

    db.clear();
    EXPECT_EQ(db.row_count(), 0u);
    EXPECT_GE(db.size_bytes(), grown / 2) << "DELETE should not have shrunk the file";

    db.vacuum();

    EXPECT_LT(db.size_bytes(), grown / 4);
    EXPECT_EQ(db.row_count(), 0u);
}

TEST_F(SqliteDbTest, EvictOldestRemovesTheRequestedCount)
{
    db::SqliteDb db{path_.string()};
    db.put("page:old", "1", 0);   // expires immediately, so it is the oldest
    db.put("page:middle", "2", 300);
    db.put("page:new", "3", 100000);

    db.evict_oldest(2);

    EXPECT_EQ(db.row_count(), 1u);
    EXPECT_TRUE(db.get("page:new").has_value());
}

TEST_F(SqliteDbTest, BlockedWriteThrowsSqliteError)
{
    // The command failed, so it must say so. The old bool meant a caller that
    // ignored the return treated exactly this as a successful write.
    const auto path = write_blocked_store(unique_db_path("cppref-sqlite-blocked"));
    ASSERT_FALSE(path.empty());

    db::SqliteDb db{path.string()};

    std::optional<db::SqliteError> caught;
    try
    {
        db.put("page:x", "y", 300);
        FAIL() << "expected SqliteError from a blocked insert";
    }
    catch (const db::SqliteError& error)
    {
        caught = error;
    }

    ASSERT_TRUE(caught.has_value());
    EXPECT_EQ(caught->operation(), "put");
    EXPECT_NE(caught->code(), SQLITE_OK);
    EXPECT_NE(std::string{caught->what()}.find("blocked by test trigger"), std::string::npos);

    // A failed command leaves the row absent: the trigger aborts the statement, so
    // nothing half-written is visible afterwards.
    EXPECT_FALSE(db.get("page:x").has_value());

    remove_db(path);
}

TEST_F(SqliteDbTest, ViewBackedSchemaThrowsFromTheConstructor)
{
    // There is no such thing as a half-built handle. A write statement cannot be
    // prepared against a view, so the store refuses to open rather than hand back
    // an object whose commands would all fail.
    const auto path = write_view_backed_store(unique_db_path("cppref-sqlite-view"));
    ASSERT_FALSE(path.empty());

    std::optional<db::SqliteError> caught;
    try
    {
        db::SqliteDb db{path.string()};
        FAIL() << "expected SqliteError for a view-backed schema";
    }
    catch (const db::SqliteError& error)
    {
        caught = error;
    }

    ASSERT_TRUE(caught.has_value());
    EXPECT_EQ(caught->operation(), "prepare put");

    remove_db(path);
}

TEST_F(SqliteDbTest, UnopenablePathThrowsFromTheConstructor)
{
    // There is no such thing as a half-built handle: construction either yields a
    // usable database or reports why it could not.
    const auto path = std::filesystem::temp_directory_path() / "cppref-no-such-dir-here" / "leaf.db";

    std::optional<db::SqliteError> caught;
    try
    {
        db::SqliteDb db{path.string()};
        FAIL() << "expected SqliteError for a path under a missing directory";
    }
    catch (const db::SqliteError& error)
    {
        caught = error;
    }

    ASSERT_TRUE(caught.has_value());
    EXPECT_EQ(caught->operation(), "open");
}

TEST_F(SqliteDbTest, ErrorCarriesOperationCodeAndText)
{
    const db::SqliteError error{"prepare put", SQLITE_ERROR, "no such table: cache"};

    EXPECT_EQ(error.operation(), "prepare put");
    EXPECT_EQ(error.code(), SQLITE_ERROR);
    const std::string text{error.what()};
    EXPECT_NE(text.find("prepare put"), std::string::npos);
    EXPECT_NE(text.find("no such table: cache"), std::string::npos);
    EXPECT_NE(text.find(std::to_string(SQLITE_ERROR)), std::string::npos);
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

TEST(SqliteDbContract, CacheFollowsTheSameSplit)
{
    static_assert(std::is_void_v<decltype(std::declval<const cache::Cache&>().put("k", "v"))>);
    static_assert(
        std::is_same_v<decltype(std::declval<const cache::Cache&>().get("k")), std::optional<std::string>>);
    SUCCEED();
}

TEST_F(CacheTest, RoundTripThroughCacheLayer)
{
    cache::Cache cache{path_.string(), 300, 50};
    cache.put("page:cpp/container/map", "content");

    const auto value = cache.get("page:cpp/container/map");
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(*value, "content");
}

// The store holds conversion output, not pages. A row written by an older converter
// is not old data: it is output this build would no longer produce, and the client
// has no way to tell it from a fresh answer.
TEST_F(CacheTest, AStoreFromAnotherConverterIsCleared)
{
    {
        cache::Cache older{path_.string(), 300, 50, 50, "1"};
        older.put("page:cpp/container/map", "markdown from the old passes");
    }

    const cache::Cache newer{path_.string(), 300, 50, 50, "2"};

    EXPECT_FALSE(newer.get("page:cpp/container/map").has_value());
}

TEST_F(CacheTest, AStoreFromTheSameConverterKeepsItsRows)
{
    {
        cache::Cache first{path_.string(), 300, 50, 50, "7"};
        first.put("page:kept", "content");
    }

    const cache::Cache second{path_.string(), 300, 50, 50, "7"};

    ASSERT_TRUE(second.get("page:kept").has_value());
    EXPECT_FALSE(second.cleared_on_open());
}

// A store that was cleared should not stay the size it was when it was full: every
// later write measures the file, so an emptied-but-unreclaimed store reads as full
// and evicts the rows that come after it, for as long as their TTL lasts.
TEST_F(CacheTest, AStoreClearedForANewConverterIsReclaimedNotLeftFull)
{
    {
        cache::Cache older{path_.string(), 300, 50, 50, "1"};

        const std::string body(20 * 1024, 'x');
        for (int row = 0; row < 100; ++row)
        {
            older.put("page:" + std::to_string(row), body);
        }
    }

    db::SqliteDb grown{path_.string()};
    const std::size_t before = grown.size_bytes();
    ASSERT_GT(before, 100u * 1024u) << "the fixture never grew the store";
    ASSERT_EQ(grown.row_count(), 100u);

    const cache::Cache newer{path_.string(), 300, 50, 50, "2"};

    EXPECT_TRUE(newer.cleared_on_open());
    EXPECT_EQ(grown.row_count(), 0u);
    EXPECT_LT(grown.size_bytes(), before / 4) << "the rows went but the file stayed";
}

// A row written before the version was ever recorded is as suspect as one that
// names a different converter. The url-decoding change is why: an old key such as
// `page:cpp/language/user_literal%23Standard_library` would otherwise stay readable.
TEST_F(CacheTest, AStoreWithNoRecordedConverterIsCleared)
{
    {
        // A row and no meta row: the shape of every database file written before
        // this check existed.
        db::SqliteDb db{path_.string()};
        db.put("page:unversioned", "content", 300);
    }

    const cache::Cache current{path_.string(), 300, 50, 50, "3"};

    EXPECT_FALSE(current.get("page:unversioned").has_value());
}

TEST_F(CacheTest, AbsentKeyAnswersNullopt)
{
    const cache::Cache cache{path_.string(), 300, 50};
    EXPECT_FALSE(cache.get("page:never-written").has_value());
}

// The lookup is a read. It has to be callable through a const reference, and the
// periodic cleanup it may trigger belongs to it, not to a separate lock
// acquisition.
TEST_F(CacheTest, GetIsCallableOnAConstCache)
{
    static_assert(std::is_same_v<decltype(&cache::Cache::get),
                                 std::optional<std::string> (cache::Cache::*)(std::string_view) const>);

    cache::Cache cache{path_.string(), 300, 50};
    cache.put("page:const-read", "content");

    const cache::Cache& read_only = cache;

    // Past the default check interval of 50, so the eviction branch runs on the
    // last iteration and the entry is still there afterwards.
    for (int call = 0; call < 51; ++call)
    {
        const auto value = read_only.get("page:const-read");
        ASSERT_TRUE(value.has_value()) << "call " << call;
        EXPECT_EQ(*value, "content");
    }
}

// Readers and one writer under the same mutex: the regression this guards is the
// gap that used to sit between the eviction lock and the read lock.
TEST_F(CacheTest, ConcurrentReadersAndWriterSerialise)
{
    cache::Cache cache{path_.string(), 300, 50};
    cache.put("page:seed", "seeded");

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
            try
            {
                cache.put("page:written-" + std::to_string(entry), "content");
            }
            catch (const std::exception&)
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

    for (int entry = 0; entry < 50; ++entry)
    {
        EXPECT_TRUE(cache.get("page:written-" + std::to_string(entry)).has_value()) << entry;
    }
}

TEST_F(CacheTest, ZeroCheckIntervalIsClampedNotDividedBy)
{
    // A zero interval used to reach `count % interval`, which is undefined
    // behavior and a crash on most platforms.
    cache::Cache cache{path_.string(), 300, 50, 0};
    cache.put("page:k", "v");
    EXPECT_NO_THROW(cache.get("page:k"));
    EXPECT_EQ(cache.get("page:k").value_or(""), "v");
}

TEST_F(CacheTest, OversizedStoreEvictsUnderPressure)
{
    // 1 MB cap, roughly 2 MB of content. This is also the guard against the old
    // "delete one row, re-read the file size, loop" shape, which could never
    // finish because a DELETE does not shrink a SQLite file.
    //
    // Which rows go is not asserted beyond the survivor count: Cache gives every
    // row the same TTL, so the expires_at ordering has ties and SQLite may break
    // them either way. Which row always survives is the last one written, since
    // eviction runs before the insert.
    cache::Cache cache{path_.string(), 300, 1};
    const std::string body(256 * 1024, 'x');

    for (int entry = 0; entry < 8; ++entry)
    {
        cache.put("page:" + std::to_string(entry), body);
    }

    size_t survivors = 0;
    for (int entry = 0; entry < 7; ++entry)
    {
        if (cache.get("page:" + std::to_string(entry)).has_value())
        {
            ++survivors;
        }
    }

    EXPECT_LT(survivors, 7u) << "nothing was evicted despite doubling the cap";
    EXPECT_TRUE(cache.get("page:7").has_value());
}

TEST_F(CacheTest, WriteFailurePropagatesAsSqliteError)
{
    const auto path = write_blocked_store(unique_db_path("cppref-cache-blocked"));
    ASSERT_FALSE(path.empty());

    const cache::Cache cache{path.string(), 300, 50};

    // Reads still work against the same store, so this is a command failing and
    // not the object being unusable. A throw from get() would fail the test by
    // itself, so there is nothing to swallow here.
    EXPECT_FALSE(cache.get("page:whatever").has_value());
    EXPECT_THROW(cache.put("page:x", "y"), db::SqliteError);

    remove_db(path);
}

TEST_F(CacheTest, UnusableStoreThrowsFromTheConstructor)
{
    const auto path = write_view_backed_store(unique_db_path("cppref-cache-view"));
    ASSERT_FALSE(path.empty());

    // Written with a try/catch rather than EXPECT_THROW: the constructor's own
    // argument list contains commas, which the macro would read as its own
    // argument separators.
    bool threw = false;
    try
    {
        const cache::Cache cache{path.string(), 300, 50};
        (void)cache;
    }
    catch (const db::SqliteError&)
    {
        threw = true;
    }

    EXPECT_TRUE(threw) << "a store whose statements cannot be prepared must not construct";

    remove_db(path);
}
