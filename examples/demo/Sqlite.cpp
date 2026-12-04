#include "Sqlite.h"

#include <filesystem>
#include "sqlite3.h"

namespace bizzbee {
namespace fs = std::filesystem;

Sqlite::~Sqlite() {
	close();
}

bool Sqlite::open(const std::string& path) {
	close();
	m_error.clear();
	const fs::path file(path);
	if (file.has_parent_path()) {
		std::error_code ec;
		fs::create_directories(file.parent_path(), ec);
		if (ec) {
			m_error = "create_directories: " + ec.message();
			return false;
		}
	}
	const int rc = sqlite3_open_v2(path.c_str(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
	if (rc != SQLITE_OK) {
		m_error = m_db ? sqlite3_errmsg(m_db) : sqlite3_errstr(rc);
		close();
		return false;
	}
	return exec("PRAGMA foreign_keys = ON");
}

void Sqlite::close() {
	if (m_db) {
		sqlite3_close(m_db);
		m_db = nullptr;
	}
}

bool Sqlite::exec(const std::string& sql) {
	return exec(sql, {});
}

bool Sqlite::exec(const std::string& sql, const std::vector<SqlValue>& binds) {
	return step(sql, binds, false, nullptr);
}

bool Sqlite::query(const std::string& sql, std::vector<SqlRow>& out) {
	return query(sql, {}, out);
}

bool Sqlite::query(const std::string& sql, const std::vector<SqlValue>& binds, std::vector<SqlRow>& out) {
	out.clear();
	return step(sql, binds, true, &out);
}

std::int64_t Sqlite::lastInsertId() const {
	return m_db ? sqlite3_last_insert_rowid(m_db) : 0;
}

bool Sqlite::step(const std::string& sql, const std::vector<SqlValue>& binds, bool collect, std::vector<SqlRow>* out) {
	m_error.clear();
	if (!m_db) {
		m_error = "database is not open";
		return false;
	}
	sqlite3_stmt* stmt = nullptr;
	int rc = sqlite3_prepare_v2(m_db, sql.c_str(), -1, &stmt, nullptr);
	if (rc != SQLITE_OK) {
		m_error = sqlite3_errmsg(m_db);
		return false;
	}
	const int expected = sqlite3_bind_parameter_count(stmt);
	if ((int)binds.size() != expected) {
		m_error = "bind count mismatch";
		sqlite3_finalize(stmt);
		return false;
	}
	for (int i = 0; i < expected; ++i) {
		const SqlValue& v = binds[(size_t)i];
		rc = v.isInt ? sqlite3_bind_int64(stmt, i + 1, v.integer)
					 : sqlite3_bind_text(stmt, i + 1, v.text.c_str(), -1, SQLITE_TRANSIENT);
		if (rc != SQLITE_OK) {
			m_error = sqlite3_errmsg(m_db);
			sqlite3_finalize(stmt);
			return false;
		}
	}
	while (true) {
		rc = sqlite3_step(stmt);
		if (rc == SQLITE_ROW) {
			if (collect && out) {
				SqlRow row;
				const int n = sqlite3_column_count(stmt);
				row.cols.reserve((size_t)n);
				for (int c = 0; c < n; ++c) {
					const unsigned char* text = sqlite3_column_text(stmt, c);
					row.cols.emplace_back(text ? (const char*)text : "");
				}
				out->push_back(std::move(row));
			}
			continue;
		}
		if (rc == SQLITE_DONE) {
			sqlite3_finalize(stmt);
			return true;
		}
		m_error = sqlite3_errmsg(m_db);
		sqlite3_finalize(stmt);
		return false;
	}
}

} // namespace bizzbee
