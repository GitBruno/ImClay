#include "Outline.h"

#include <algorithm>
#include <cctype>
#include <ctime>

namespace bizzbee {

using V = SqlValue;

namespace {

bool containsI(const std::string& hay, const std::string& needle) {
	if (needle.empty()) {
		return true;
	}
	return std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
			   return std::tolower((unsigned char)a) == std::tolower((unsigned char)b);
		   }) != hay.end();
}

std::string trimCopy(const std::string& s) {
	size_t a = 0;
	while (a < s.size() && std::isspace((unsigned char)s[a])) {
		++a;
	}
	size_t b = s.size();
	while (b > a && std::isspace((unsigned char)s[b - 1])) {
		--b;
	}
	return s.substr(a, b - a);
}

int weekdayLocal(std::int64_t dayStart) {
	std::time_t t = (std::time_t)dayStart;
	std::tm local{};
#if defined(_WIN32)
	localtime_s(&local, &t);
#else
	localtime_r(&t, &local);
#endif
	return local.tm_wday;
}

} // namespace

std::int64_t nowUnix() {
	return (std::int64_t)std::time(nullptr);
}

std::int64_t startOfToday() {
	std::time_t t = std::time(nullptr);
	std::tm local{};
#if defined(_WIN32)
	localtime_s(&local, &t);
#else
	localtime_r(&t, &local);
#endif
	local.tm_hour = 0;
	local.tm_min = 0;
	local.tm_sec = 0;
	return (std::int64_t)std::mktime(&local);
}

std::int64_t endOfToday() {
	return startOfToday() + 86400;
}

std::int64_t dueToday() {
	return startOfToday() + 12 * 3600;
}

std::int64_t dueTomorrow() {
	return dueToday() + 86400;
}

std::int64_t dueWeekend() {
	const int w = weekdayLocal(startOfToday());
	int add = (6 - w + 7) % 7;
	return startOfToday() + add * 86400 + 12 * 3600;
}

std::int64_t dueNextWeek() {
	return dueToday() + 7 * 86400;
}

bool onOrBefore(std::int64_t ts, std::int64_t endExclusive) {
	return ts > 0 && ts < endExclusive;
}

bool isOverdue(std::int64_t ts) {
	return ts > 0 && ts < startOfToday();
}

const char* dateLabel(std::int64_t ts, const char* noneLabel) {
	if (ts <= 0) {
		return noneLabel;
	}
	if (isOverdue(ts)) {
		return "Overdue";
	}
	if (onOrBefore(ts, endOfToday())) {
		return "Today";
	}
	if (onOrBefore(ts, endOfToday() + 86400)) {
		return "Tomorrow";
	}
	if (onOrBefore(ts, endOfToday() + 7 * 86400)) {
		return "This week";
	}
	return "Later";
}

bool Outline::hasColumn(const std::string& name) {
	std::vector<SqlRow> info;
	if (!m_db.query("PRAGMA table_info(tasks)", info)) {
		return false;
	}
	for (const auto& row : info) {
		if (row.cols.size() > 1 && row.cols[1] == name) {
			return true;
		}
	}
	return false;
}

bool Outline::migrate() {
	if (!hasColumn("defer") && !m_db.exec("ALTER TABLE tasks ADD COLUMN defer INTEGER NOT NULL DEFAULT 0")) {
		return false;
	}
	if (!hasColumn("flagged") && !m_db.exec("ALTER TABLE tasks ADD COLUMN flagged INTEGER NOT NULL DEFAULT 0")) {
		return false;
	}
	if (!m_db.exec("CREATE TABLE IF NOT EXISTS tags ("
				   "id INTEGER PRIMARY KEY,"
				   "name TEXT NOT NULL UNIQUE COLLATE NOCASE)")) {
		return false;
	}
	if (!m_db.exec("CREATE TABLE IF NOT EXISTS task_tags ("
				   "task_id INTEGER NOT NULL,"
				   "tag_id INTEGER NOT NULL,"
				   "PRIMARY KEY (task_id, tag_id))")) {
		return false;
	}
	return true;
}

bool Outline::open(const std::string& path) {
	if (!m_db.open(path)) {
		return false;
	}
	if (!m_db.exec("CREATE TABLE IF NOT EXISTS tasks ("
				   "id INTEGER PRIMARY KEY,"
				   "parent_id INTEGER NOT NULL DEFAULT 0,"
				   "title TEXT NOT NULL DEFAULT '',"
				   "notes TEXT NOT NULL DEFAULT '',"
				   "done INTEGER NOT NULL DEFAULT 0,"
				   "due INTEGER NOT NULL DEFAULT 0,"
				   "sort INTEGER NOT NULL DEFAULT 0,"
				   "updated INTEGER NOT NULL DEFAULT 0,"
				   "defer INTEGER NOT NULL DEFAULT 0,"
				   "flagged INTEGER NOT NULL DEFAULT 0)")) {
		return false;
	}
	if (!migrate()) {
		return false;
	}
	if (!load()) {
		return false;
	}
	return seedTagsIfEmpty();
}

void Outline::close() {
	if (m_dirty) {
		save();
	}
	m_db.close();
}

void Outline::pullDraft(const Task& t) {
	m_draftTitle = t.title;
	m_draftNotes = t.notes;
	m_draftDone = t.done;
	m_draftFlagged = t.flagged;
	m_draftDue = t.due;
	m_draftDefer = t.defer;
}

void Outline::clearDraft() {
	m_selectedId = 0;
	m_draftTitle.clear();
	m_draftNotes.clear();
	m_draftDone = false;
	m_draftFlagged = false;
	m_draftDue = 0;
	m_draftDefer = 0;
	m_dirty = false;
}

bool Outline::load() {
	m_tasks.clear();
	std::vector<SqlRow> rows;
	if (!m_db.query("SELECT id, parent_id, title, notes, done, due, sort, updated, defer, flagged "
					"FROM tasks ORDER BY parent_id, sort, id",
					rows)) {
		return false;
	}
	for (const auto& row : rows) {
		if (row.cols.size() < 10) {
			continue;
		}
		Task t;
		t.id = std::stoi(row.cols[0]);
		t.parentId = std::stoi(row.cols[1]);
		t.title = row.cols[2];
		t.notes = row.cols[3];
		t.done = row.cols[4] != "0";
		t.due = row.cols[5].empty() ? 0 : std::stoll(row.cols[5]);
		t.sort = std::stoi(row.cols[6]);
		t.updated = row.cols[7].empty() ? 0 : std::stoll(row.cols[7]);
		t.defer = row.cols[8].empty() ? 0 : std::stoll(row.cols[8]);
		t.flagged = row.cols[9] != "0";
		m_tasks.push_back(std::move(t));
	}
	return loadTags() && loadTaskTags();
}

bool Outline::loadTags() {
	m_tags.clear();
	std::vector<SqlRow> rows;
	if (!m_db.query("SELECT id, name FROM tags ORDER BY name COLLATE NOCASE", rows)) {
		return false;
	}
	for (const auto& row : rows) {
		if (row.cols.size() < 2) {
			continue;
		}
		Tag tag;
		tag.id = std::stoi(row.cols[0]);
		tag.name = row.cols[1];
		m_tags.push_back(std::move(tag));
	}
	return true;
}

bool Outline::loadTaskTags() {
	for (auto& t : m_tasks) {
		t.tagIds.clear();
	}
	std::vector<SqlRow> rows;
	if (!m_db.query("SELECT task_id, tag_id FROM task_tags", rows)) {
		return false;
	}
	for (const auto& row : rows) {
		if (row.cols.size() < 2) {
			continue;
		}
		const int taskId = std::stoi(row.cols[0]);
		const int tagId = std::stoi(row.cols[1]);
		if (Task* t = const_cast<Task*>(find(taskId))) {
			t->tagIds.push_back(tagId);
		}
	}
	return true;
}

const Task* Outline::find(int id) const {
	for (const auto& t : m_tasks) {
		if (t.id == id) {
			return &t;
		}
	}
	return nullptr;
}

const Tag* Outline::findTag(int id) const {
	for (const auto& tag : m_tags) {
		if (tag.id == id) {
			return &tag;
		}
	}
	return nullptr;
}

bool Outline::taskHasTag(const Task& t, int tagId) const {
	return std::find(t.tagIds.begin(), t.tagIds.end(), tagId) != t.tagIds.end();
}

bool Outline::hasChildren(int id) const {
	for (const auto& t : m_tasks) {
		if (t.parentId == id) {
			return true;
		}
	}
	return false;
}

bool Outline::selectedHasTag(int tagId) const {
	const Task* t = find(m_selectedId);
	return t && taskHasTag(*t, tagId);
}

int Outline::tagUseCount(int tagId) const {
	int n = 0;
	for (const auto& t : m_tasks) {
		if (taskHasTag(t, tagId)) {
			++n;
		}
	}
	return n;
}

std::string Outline::tagSummary(const Task& t) const {
	std::string s;
	for (int id : t.tagIds) {
		if (const Tag* tag = findTag(id)) {
			if (!s.empty()) {
				s += "  ";
			}
			s += "@";
			s += tag->name;
		}
	}
	return s;
}

int Outline::nextSort(int parentId) const {
	int max = 0;
	for (const auto& t : m_tasks) {
		if (t.parentId == parentId && t.sort > max) {
			max = t.sort;
		}
	}
	return max + 1;
}

int Outline::previousSiblingId(int id) const {
	const Task* self = find(id);
	if (!self) {
		return 0;
	}
	int best = 0;
	int bestSort = -1;
	for (const auto& t : m_tasks) {
		if (t.parentId == self->parentId && t.id != id && t.sort <= self->sort && t.sort >= bestSort) {
			if (t.sort < self->sort || (t.sort == self->sort && t.id < id)) {
				best = t.id;
				bestSort = t.sort;
			}
		}
	}
	return best;
}

bool Outline::matchesSearch(const Task& t, const std::string& search) const {
	if (containsI(t.title, search) || containsI(t.notes, search)) {
		return true;
	}
	for (int id : t.tagIds) {
		if (const Tag* tag = findTag(id); tag && containsI(tag->name, search)) {
			return true;
		}
	}
	return false;
}

bool Outline::matches(const Task& t, View view, const std::string& search, bool showDone, int tagId) const {
	if (!matchesSearch(t, search)) {
		return false;
	}
	if (tagId != 0 && !taskHasTag(t, tagId)) {
		return false;
	}
	const std::int64_t todayEnd = endOfToday();
	const std::int64_t weekEnd = todayEnd + 7 * 86400;
	switch (view) {
	case View::Inbox:
		return t.parentId == 0 && !t.done;
	case View::Today:
		return !t.done && (t.flagged || onOrBefore(t.defer, todayEnd) || onOrBefore(t.due, todayEnd));
	case View::Forecast:
		return !t.done && (t.flagged || onOrBefore(t.defer, weekEnd) || onOrBefore(t.due, weekEnd));
	case View::Projects:
		return t.parentId == 0 && hasChildren(t.id) && (showDone || !t.done);
	case View::Done:
		return t.done;
	case View::Outline:
		return showDone || !t.done;
	}
	return true;
}

void Outline::walk(int parentId, int depth, View view, const std::string& search, bool showDone, int tagId,
				   std::vector<OutlineRow>& out) const {
	std::vector<const Task*> kids;
	for (const auto& t : m_tasks) {
		if (t.parentId == parentId) {
			kids.push_back(&t);
		}
	}
	std::sort(kids.begin(), kids.end(), [](const Task* a, const Task* b) {
		if (a->sort != b->sort) {
			return a->sort < b->sort;
		}
		return a->id < b->id;
	});
	for (const Task* t : kids) {
		const bool show = matches(*t, view, search, showDone, tagId);
		if (show) {
			out.push_back(OutlineRow{*t, depth});
		}
		if (view == View::Outline) {
			walk(t->id, depth + 1, view, search, showDone, tagId, out);
		} else if (view == View::Inbox && show) {
			walk(t->id, depth + 1, View::Outline, search, showDone, tagId, out);
		}
	}
}

std::vector<OutlineRow> Outline::visible(View view, const std::string& search, bool showDone, int tagId) const {
	std::vector<OutlineRow> out;
	if (view == View::Today || view == View::Forecast || view == View::Projects || view == View::Done) {
		for (const auto& t : m_tasks) {
			if (matches(t, view, search, true, tagId)) {
				out.push_back(OutlineRow{t, 0});
			}
		}
		if (view != View::Done) {
			std::sort(out.begin(), out.end(), [](const OutlineRow& a, const OutlineRow& b) {
				const Task& x = a.task;
				const Task& y = b.task;
				const auto rank = [](const Task& t) {
					if (isOverdue(t.due)) {
						return 0;
					}
					if (t.flagged || onOrBefore(t.defer, endOfToday()) || onOrBefore(t.due, endOfToday())) {
						return 1;
					}
					return 2;
				};
				const int rx = rank(x);
				const int ry = rank(y);
				if (rx != ry) {
					return rx < ry;
				}
				const auto soonest = [](const Task& t) {
					std::int64_t best = 0;
					if (t.due > 0) {
						best = t.due;
					}
					if (t.defer > 0 && (best == 0 || t.defer < best)) {
						best = t.defer;
					}
					return best;
				};
				const std::int64_t sx = soonest(x);
				const std::int64_t sy = soonest(y);
				if (sx != sy) {
					if (sx == 0) {
						return false;
					}
					if (sy == 0) {
						return true;
					}
					return sx < sy;
				}
				return x.id < y.id;
			});
		}
		return out;
	}
	walk(0, 0, view, search, showDone, tagId, out);
	return out;
}

int Outline::countVisible(View view, const std::string& search, bool showDone, int tagId) const {
	return (int)visible(view, search, showDone, tagId).size();
}

bool Outline::select(int id) {
	if (id == m_selectedId) {
		return true;
	}
	if (m_dirty && !save()) {
		return false;
	}
	m_selectedId = id;
	m_dirty = false;
	if (const Task* t = find(id)) {
		pullDraft(*t);
	} else {
		clearDraft();
	}
	return true;
}

bool Outline::addSibling() {
	if (m_dirty && !save()) {
		return false;
	}
	int parent = 0;
	if (const Task* t = find(m_selectedId)) {
		parent = t->parentId;
	}
	const int sort = nextSort(parent);
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) "
				   "VALUES (?, ?, '', 0, 0, ?, ?, 0, 0)",
				   {V::i(parent), V::t("New task"), V::i(sort), V::i(nowUnix())})) {
		return false;
	}
	const int id = (int)m_db.lastInsertId();
	if (!load()) {
		return false;
	}
	return select(id);
}

bool Outline::addChild() {
	if (m_selectedId == 0) {
		return addSibling();
	}
	if (m_dirty && !save()) {
		return false;
	}
	const int sort = nextSort(m_selectedId);
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) "
				   "VALUES (?, ?, '', 0, 0, ?, ?, 0, 0)",
				   {V::i(m_selectedId), V::t("New task"), V::i(sort), V::i(nowUnix())})) {
		return false;
	}
	const int id = (int)m_db.lastInsertId();
	if (!load()) {
		return false;
	}
	return select(id);
}

bool Outline::save() {
	if (m_selectedId == 0) {
		m_dirty = false;
		return true;
	}
	if (!m_db.exec("UPDATE tasks SET title=?, notes=?, done=?, due=?, defer=?, flagged=?, updated=? WHERE id=?",
				   {V::t(m_draftTitle), V::t(m_draftNotes), V::i(m_draftDone ? 1 : 0), V::i(m_draftDue),
					V::i(m_draftDefer), V::i(m_draftFlagged ? 1 : 0), V::i(nowUnix()), V::i(m_selectedId)})) {
		return false;
	}
	m_dirty = false;
	return load();
}

bool Outline::remove() {
	if (m_selectedId == 0) {
		return true;
	}
	const Task* self = find(m_selectedId);
	const int parent = self ? self->parentId : 0;
	if (!m_db.exec("UPDATE tasks SET parent_id=? WHERE parent_id=?", {V::i(parent), V::i(m_selectedId)})) {
		return false;
	}
	if (!m_db.exec("DELETE FROM task_tags WHERE task_id=?", {V::i(m_selectedId)})) {
		return false;
	}
	if (!m_db.exec("DELETE FROM tasks WHERE id=?", {V::i(m_selectedId)})) {
		return false;
	}
	clearDraft();
	if (!load()) {
		return false;
	}
	if (!m_tasks.empty()) {
		return select(m_tasks.front().id);
	}
	return true;
}

bool Outline::toggleDone(int id) {
	if (id == m_selectedId && m_dirty) {
		m_draftDone = !m_draftDone;
		return save();
	}
	const Task* t = find(id);
	if (!t) {
		return false;
	}
	if (!m_db.exec("UPDATE tasks SET done=?, updated=? WHERE id=?",
				   {V::i(t->done ? 0 : 1), V::i(nowUnix()), V::i(id)})) {
		return false;
	}
	if (!load()) {
		return false;
	}
	if (id == m_selectedId) {
		if (const Task* n = find(id)) {
			m_draftDone = n->done;
		}
	}
	return true;
}

bool Outline::toggleFlag(int id) {
	if (id == 0) {
		id = m_selectedId;
	}
	if (id == 0) {
		return false;
	}
	if (id == m_selectedId) {
		m_draftFlagged = !m_draftFlagged;
		m_dirty = true;
		return save();
	}
	const Task* t = find(id);
	if (!t) {
		return false;
	}
	if (!m_db.exec("UPDATE tasks SET flagged=?, updated=? WHERE id=?",
				   {V::i(t->flagged ? 0 : 1), V::i(nowUnix()), V::i(id)})) {
		return false;
	}
	return load();
}

bool Outline::indent() {
	if (m_selectedId == 0) {
		return false;
	}
	if (m_dirty && !save()) {
		return false;
	}
	const int prev = previousSiblingId(m_selectedId);
	if (prev == 0) {
		return false;
	}
	if (!m_db.exec("UPDATE tasks SET parent_id=?, sort=?, updated=? WHERE id=?",
				   {V::i(prev), V::i(nextSort(prev)), V::i(nowUnix()), V::i(m_selectedId)})) {
		return false;
	}
	return load();
}

bool Outline::outdent() {
	const Task* self = find(m_selectedId);
	if (!self || self->parentId == 0) {
		return false;
	}
	if (m_dirty && !save()) {
		return false;
	}
	const Task* parent = find(self->parentId);
	const int newParent = parent ? parent->parentId : 0;
	const int sort = parent ? parent->sort + 1 : nextSort(0);
	if (!m_db.exec("UPDATE tasks SET parent_id=?, sort=?, updated=? WHERE id=?",
				   {V::i(newParent), V::i(sort), V::i(nowUnix()), V::i(m_selectedId)})) {
		return false;
	}
	return load();
}

bool Outline::setDue(std::int64_t due) {
	m_draftDue = due;
	m_dirty = true;
	return save();
}

bool Outline::setDefer(std::int64_t defer) {
	m_draftDefer = defer;
	m_dirty = true;
	return save();
}

int Outline::ensureTag(const std::string& name) {
	const std::string trimmed = trimCopy(name);
	if (trimmed.empty()) {
		return 0;
	}
	for (const auto& tag : m_tags) {
		if (containsI(tag.name, trimmed) && tag.name.size() == trimmed.size()) {
			return tag.id;
		}
	}
	if (!m_db.exec("INSERT INTO tags(name) VALUES (?)", {V::t(trimmed)})) {
		std::vector<SqlRow> rows;
		if (!m_db.query("SELECT id FROM tags WHERE name = ? COLLATE NOCASE", {V::t(trimmed)}, rows) ||
			rows.empty()) {
			return 0;
		}
		if (!loadTags()) {
			return 0;
		}
		return std::stoi(rows[0].cols[0]);
	}
	const int id = (int)m_db.lastInsertId();
	if (!loadTags()) {
		return 0;
	}
	return id;
}

bool Outline::toggleTaskTag(int tagId) {
	if (m_selectedId == 0 || tagId == 0) {
		return false;
	}
	if (m_dirty && !save()) {
		return false;
	}
	const Task* t = find(m_selectedId);
	if (!t) {
		return false;
	}
	if (taskHasTag(*t, tagId)) {
		if (!m_db.exec("DELETE FROM task_tags WHERE task_id=? AND tag_id=?",
					   {V::i(m_selectedId), V::i(tagId)})) {
			return false;
		}
	} else if (!m_db.exec("INSERT INTO task_tags(task_id, tag_id) VALUES (?, ?)",
						  {V::i(m_selectedId), V::i(tagId)})) {
		return false;
	}
	return load();
}

bool Outline::seedTagsIfEmpty() {
	if (!m_tags.empty()) {
		return true;
	}
	const char* names[] = {"Home", "Errand", "Computer", "Waiting", "Phone"};
	for (const char* name : names) {
		if (!ensureTag(name)) {
			return false;
		}
	}
	return loadTags();
}

bool Outline::seedIfEmpty() {
	if (!m_tasks.empty()) {
		return true;
	}
	const std::int64_t now = nowUnix();
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) VALUES "
				   "(0, 'Inbox — capture anything', "
				   "'This file is data/bizzbee.sqlite.\n"
				   "New files a task. When is the start (Things). Deadline is the must (OmniFocus due).\n"
				   "Flag pulls work into Today and Forecast. Ctrl+L flags. Ctrl+S saves.', "
				   "0, 0, 1, ?, 0, 0)",
				   {V::i(now)})) {
		return false;
	}
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) VALUES "
				   "(0, 'Ship Bizzbee', 'A Windows project manager. Flex + SQLite + Forecast.', "
				   "0, 0, 2, ?, ?, 1)",
				   {V::i(now), V::i(dueToday())})) {
		return false;
	}
	const int project = (int)m_db.lastInsertId();
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) VALUES "
				   "(?, 'When vs Deadline', '', 0, 0, 1, ?, ?, 0)",
				   {V::i(project), V::i(now), V::i(dueToday())})) {
		return false;
	}
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) VALUES "
				   "(?, 'Flag + Forecast', '', 0, ?, 2, ?, 0, 1)",
				   {V::i(project), V::i(dueNextWeek()), V::i(now)})) {
		return false;
	}
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) VALUES "
				   "(0, 'Buy milk', '', 0, ?, 3, ?, ?, 0)",
				   {V::i(dueToday()), V::i(now), V::i(dueToday())})) {
		return false;
	}
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) VALUES "
				   "(0, 'Review the week', 'Deadline next week — lives on Forecast.', "
				   "0, ?, 4, ?, 0, 0)",
				   {V::i(dueNextWeek()), V::i(now)})) {
		return false;
	}
	if (!load()) {
		return false;
	}
	if (!seedTagsIfEmpty()) {
		return false;
	}
	const auto tagIdNamed = [&](const char* name) {
		for (const auto& tag : m_tags) {
			if (tag.name == name) {
				return tag.id;
			}
		}
		return 0;
	};
	const int computer = tagIdNamed("Computer");
	const int errand = tagIdNamed("Errand");
	const int home = tagIdNamed("Home");
	for (const auto& t : m_tasks) {
		int tag = 0;
		if (t.title == "Buy milk") {
			tag = errand;
		} else if (t.title == "Review the week") {
			tag = home;
		} else if (t.title == "Ship Bizzbee" || t.title == "When vs Deadline" || t.title == "Flag + Forecast") {
			tag = computer;
		}
		if (tag != 0 &&
			!m_db.exec("INSERT INTO task_tags(task_id, tag_id) VALUES (?, ?)", {V::i(t.id), V::i(tag)})) {
			return false;
		}
	}
	return load();
}

bool Outline::runSmoke() {
	if (!m_db.exec("INSERT INTO tasks(parent_id, title, notes, done, due, sort, updated, defer, flagged) VALUES "
				   "(0, 'smoke', 'body', 0, 0, 99, ?, 0, 0)",
				   {V::i(nowUnix())})) {
		return false;
	}
	const int id = (int)m_db.lastInsertId();
	if (!load()) {
		return false;
	}
	bool found = false;
	for (const auto& t : m_tasks) {
		if (t.id == id && t.title == "smoke" && t.notes == "body") {
			found = true;
		}
	}
	if (!found) {
		return false;
	}
	m_selectedId = id;
	pullDraft(*find(id));
	m_draftNotes = "updated";
	m_draftDefer = dueToday();
	m_draftDue = dueTomorrow();
	m_draftFlagged = true;
	m_dirty = true;
	if (!save()) {
		return false;
	}
	found = false;
	for (const auto& t : m_tasks) {
		if (t.id == id && t.notes == "updated" && t.flagged && t.defer > 0 && t.due > 0) {
			found = true;
		}
	}
	const int tag = ensureTag("smoke-tag");
	if (!found || tag == 0 || !select(id) || !toggleTaskTag(tag)) {
		return false;
	}
	found = false;
	if (const Task* tagged = find(id)) {
		found = taskHasTag(*tagged, tag);
	}
	if (!found || visible(View::Today, "", false, tag).empty() || !addChild()) {
		return false;
	}
	const int child = m_selectedId;
	if (!select(id) || !indent()) {
	}
	(void)child;
	if (!m_db.exec("DELETE FROM tasks WHERE id=?", {V::i(id)})) {
		return false;
	}
	if (!m_db.exec("DELETE FROM tasks WHERE parent_id=?", {V::i(id)})) {
		return false;
	}
	if (!load()) {
		return false;
	}
	for (const auto& t : m_tasks) {
		if (t.id == id || t.parentId == id) {
			return false;
		}
	}
	return true;
}

} // namespace bizzbee
