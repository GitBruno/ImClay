#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct sqlite3;

namespace bizzbee {

struct SqlValue {
	bool isInt = false;
	std::int64_t integer = 0;
	std::string text;

	static SqlValue i(std::int64_t v) {
		SqlValue x;
		x.isInt = true;
		x.integer = v;
		return x;
	}
	static SqlValue t(std::string s) {
		SqlValue x;
		x.text = std::move(s);
		return x;
	}
};

struct SqlRow {
	std::vector<std::string> cols;
};

class Sqlite {
public:
	Sqlite() = default;
	~Sqlite();
	Sqlite(const Sqlite&) = delete;
	Sqlite& operator=(const Sqlite&) = delete;

	bool open(const std::string& path);
	void close();
	bool isOpen() const { return m_db != nullptr; }

	bool exec(const std::string& sql);
	bool exec(const std::string& sql, const std::vector<SqlValue>& binds);
	bool query(const std::string& sql, std::vector<SqlRow>& out);
	bool query(const std::string& sql, const std::vector<SqlValue>& binds, std::vector<SqlRow>& out);

	std::int64_t lastInsertId() const;
	const std::string& lastError() const { return m_error; }

private:
	bool step(const std::string& sql, const std::vector<SqlValue>& binds, bool collect, std::vector<SqlRow>* out);

	sqlite3* m_db = nullptr;
	std::string m_error;
};

} // namespace bizzbee
