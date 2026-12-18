#include "adapters/sqlite/Project.h"
#include <sqlite3.h>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace zx {
namespace {
namespace fs = std::filesystem;
using Db = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

// Files contain one transactionally consistent snapshot. Never store commands,
// prompts, executable code, absolute paths or triangulations in the document.
constexpr char metadata[] =
    "CREATE TABLE document(revision INTEGER NOT NULL,cursor INTEGER NOT NULL) STRICT";
constexpr char history[] =
    "CREATE TABLE history(position INTEGER PRIMARY KEY,profile INTEGER NOT NULL,"
    "length REAL NOT NULL,width REAL NOT NULL,thickness REAL NOT NULL,fillet REAL NOT NULL,"
    "holes INTEGER NOT NULL,diameter REAL NOT NULL,pitch REAL NOT NULL) STRICT";

void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid or unsupported Zirex project. File left unchanged.");
}

void check(sqlite3* db, int rc) {
    if (rc != SQLITE_OK)
        throw std::runtime_error(std::string("Project database: ") +
                                 (db ? sqlite3_errmsg(db) : sqlite3_errstr(rc)));
}

void exec(sqlite3* db, const char* sql) {
    check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

Db open(const fs::path& path, int mode) {
    const auto name = fs::absolute(path).u8string();
    require(name.find(char8_t{}) == std::u8string::npos);
    sqlite3* raw = nullptr;
    int rc = sqlite3_open_v2(reinterpret_cast<const char*>(name.c_str()), &raw,
                             mode | SQLITE_OPEN_NOFOLLOW, nullptr);
    Db handle(raw, sqlite3_close);
    check(raw, rc);
    check(raw, sqlite3_db_config(raw, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr));
    check(raw, sqlite3_db_config(raw, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, nullptr));
    sqlite3_limit(raw, SQLITE_LIMIT_LENGTH, 1024 * 1024);
    sqlite3_limit(raw, SQLITE_LIMIT_ATTACHED, 0);
    return handle;
}

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    check(db, sqlite3_prepare_v2(db, sql, -1, &raw, nullptr));
    return Statement(raw, sqlite3_finalize);
}

bool row(sqlite3_stmt* stmt) {
    int rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) return true;
    if (rc != SQLITE_DONE) check(sqlite3_db_handle(stmt), rc);
    return false;
}

sqlite3_int64 number(sqlite3_stmt* s, int i) {
    require(sqlite3_column_type(s, i) == SQLITE_INTEGER);
    return sqlite3_column_int64(s, i);
}

bool matches(sqlite3_stmt* stmt, std::string_view expected) {
    if (!row(stmt) || sqlite3_column_type(stmt, 0) != SQLITE_TEXT) return false;
    auto value = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    return value && std::string_view(value, sqlite3_column_bytes(stmt, 0)) == expected;
}

Document read(sqlite3* db) {
    auto id = prepare(db, "PRAGMA application_id");
    auto version = prepare(db, "PRAGMA user_version");
    require(row(id.get()) && number(id.get(), 0) == 0x5a495258); // ZIRX
    require(row(version.get()) && number(version.get(), 0) == 1);

    // Check layout before referring to any table, including on overwrite.
    auto schema = prepare(db, "SELECT sql FROM sqlite_schema ORDER BY name");
    require(matches(schema.get(), metadata) && matches(schema.get(), history) && !row(schema.get()));
    auto integrity = prepare(db, "PRAGMA quick_check(1)");
    require(matches(integrity.get(), "ok") && !row(integrity.get()));

    auto meta = prepare(db, "SELECT revision,cursor FROM document");
    require(row(meta.get()));
    const auto rev = number(meta.get(), 0), cursor = number(meta.get(), 1);
    require(rev >= 0 && cursor >= 0 && !row(meta.get()));
    Document::Snapshot data{static_cast<std::uint64_t>(rev), static_cast<std::size_t>(cursor), {}};
    auto records = prepare(db, "SELECT * FROM history ORDER BY position");
    auto s = records.get();
    while (row(s)) {
        require(data.states.size() < Document::historyLimit &&
                number(s, 0) == static_cast<sqlite3_int64>(data.states.size()));
        const auto shape = number(s, 1), count = number(s, 6);
        require((shape == 0 || shape == 1) && count >= 0 && count <= 64);
        auto mm = [s](int column) {
            require(sqlite3_column_type(s, column) == SQLITE_FLOAT);
            return sqlite3_column_double(s, column);
        };
        data.states.push_back({shape == 0 ? Part::Profile::Plate : Part::Profile::Cylinder,
                               mm(2), mm(3), mm(4), mm(5), static_cast<int>(count), mm(7), mm(8)});
    }
    return Document::restore(std::move(data));
}

void write(const fs::path& path, const Document& doc, bool fresh) {
    auto conn = open(path, SQLITE_OPEN_READWRITE | (fresh ? SQLITE_OPEN_CREATE : 0));
    auto db = conn.get();
    // Closing a connection rolls back an unfinished transaction on any exception.
    exec(db, "PRAGMA synchronous=FULL; BEGIN IMMEDIATE");
    if (fresh) {
        exec(db, "PRAGMA application_id=0x5a495258; PRAGMA user_version=1");
        exec(db, metadata);
        exec(db, history);
    } else {
        read(db);
        exec(db, "DELETE FROM document; DELETE FROM history");
    }
    const auto data = doc.snapshot();
    auto meta = prepare(db, "INSERT INTO document VALUES(?,?)");
    check(db, sqlite3_bind_int64(meta.get(), 1, static_cast<sqlite3_int64>(data.revision)));
    check(db, sqlite3_bind_int64(meta.get(), 2, static_cast<sqlite3_int64>(data.cursor)));
    require(!row(meta.get()));
    auto records = prepare(db, "INSERT INTO history VALUES(?,?,?,?,?,?,?,?,?)");
    sqlite3_int64 sequence = 0;
    for (const auto& p : data.states) {
        auto s = records.get();
        check(db, sqlite3_bind_int64(s, 1, sequence++));
        check(db, sqlite3_bind_int(s, 2, p.profile == Part::Profile::Plate ? 0 : 1));
        check(db, sqlite3_bind_double(s, 3, p.length));
        check(db, sqlite3_bind_double(s, 4, p.width));
        check(db, sqlite3_bind_double(s, 5, p.thickness));
        check(db, sqlite3_bind_double(s, 6, p.fillet));
        check(db, sqlite3_bind_int(s, 7, p.holes));
        check(db, sqlite3_bind_double(s, 8, p.diameter));
        check(db, sqlite3_bind_double(s, 9, p.pitch));
        require(!row(s));
        check(db, sqlite3_reset(s));
    }
    exec(db, "COMMIT");
}

void requireProjectPath(const fs::path& path) {
    require(!path.empty() && fs::is_regular_file(fs::symlink_status(path)) &&
            fs::file_size(path) > 0 && fs::file_size(path) <= 16 * 1024 * 1024);
}
} // namespace

Document loadProject(const std::filesystem::path& path) {
    requireProjectPath(path);
    // A hot journal after interrupted COMMIT needs a writable handle for recovery.
    auto journal = path;
    journal += "-journal";
    auto db = open(path, fs::exists(journal) ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY);
    exec(db.get(), "BEGIN");
    return read(db.get());
}

void saveProject(const std::filesystem::path& path, const Document& doc) {
    require(!path.empty());
    if (fs::exists(fs::symlink_status(path))) {
        requireProjectPath(path);
        write(path, doc, false);
        return;
    }
    // Never expose a partly initialized first save. A sibling directory
    // keeps the rename on one filesystem and isolates temporary journals.
    const auto temp = path.parent_path() / (".zirex-save-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(temp)) throw std::runtime_error("Cannot stage project file.");
    const auto staged = temp / "document";
    try {
        write(staged, doc, true);
        require(!fs::exists(fs::symlink_status(path)));
        fs::rename(staged, path);
    } catch (...) {
        std::error_code ec;
        fs::remove_all(temp, ec);
        throw;
    }
    std::error_code ec;
    fs::remove(temp, ec);
}
} // namespace zx
