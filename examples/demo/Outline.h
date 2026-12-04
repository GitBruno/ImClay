#pragma once

#include "Sqlite.h"

#include <cstdint>
#include <string>
#include <vector>

namespace bizzbee {

enum class View { Inbox, Today, Forecast, Projects, Outline, Done };

struct Tag {
	int id = 0;
	std::string name;
};

struct Task {
	int id = 0;
	int parentId = 0;
	std::string title;
	std::string notes;
	bool done = false;
	std::int64_t due = 0;
	std::int64_t defer = 0;
	bool flagged = false;
	int sort = 0;
	std::int64_t updated = 0;
	std::vector<int> tagIds;
};

struct OutlineRow {
	Task task;
	int depth = 0;
};

class Outline {
public:
	bool open(const std::string& path);
	void close();
	bool load();
	bool seedIfEmpty();
	bool runSmoke();

	const std::vector<Task>& tasks() const { return m_tasks; }
	const std::vector<Tag>& tags() const { return m_tags; }
	std::vector<OutlineRow> visible(View view, const std::string& search, bool showDone, int tagId) const;
	int countVisible(View view, const std::string& search, bool showDone, int tagId) const;
	int tagUseCount(int tagId) const;
	const Tag* findTag(int id) const;
	std::string tagSummary(const Task& t) const;
	bool taskHasTag(const Task& t, int tagId) const;
	bool selectedHasTag(int tagId) const;
	bool hasChildren(int id) const;

	int selectedId() const { return m_selectedId; }
	std::string& draftTitle() { return m_draftTitle; }
	std::string& draftNotes() { return m_draftNotes; }
	bool& draftDone() { return m_draftDone; }
	bool& draftFlagged() { return m_draftFlagged; }
	std::int64_t& draftDue() { return m_draftDue; }
	std::int64_t& draftDefer() { return m_draftDefer; }
	bool dirty() const { return m_dirty; }
	void markDirty() { m_dirty = true; }
	const std::string& lastError() const { return m_db.lastError(); }

	bool select(int id);
	bool addSibling();
	bool addChild();
	bool save();
	bool remove();
	bool toggleDone(int id);
	bool toggleFlag(int id = 0);
	bool indent();
	bool outdent();
	bool setDue(std::int64_t due);
	bool setDefer(std::int64_t defer);
	int ensureTag(const std::string& name);
	bool toggleTaskTag(int tagId);

private:
	bool migrate();
	bool hasColumn(const std::string& name);
	bool loadTags();
	bool loadTaskTags();
	bool seedTagsIfEmpty();
	const Task* find(int id) const;
	int nextSort(int parentId) const;
	int previousSiblingId(int id) const;
	void walk(int parentId, int depth, View view, const std::string& search, bool showDone, int tagId,
			  std::vector<OutlineRow>& out) const;
	bool matches(const Task& t, View view, const std::string& search, bool showDone, int tagId) const;
	bool matchesSearch(const Task& t, const std::string& search) const;
	void pullDraft(const Task& t);
	void clearDraft();

	Sqlite m_db;
	std::vector<Task> m_tasks;
	std::vector<Tag> m_tags;
	int m_selectedId = 0;
	std::string m_draftTitle;
	std::string m_draftNotes;
	bool m_draftDone = false;
	bool m_draftFlagged = false;
	std::int64_t m_draftDue = 0;
	std::int64_t m_draftDefer = 0;
	bool m_dirty = false;
};

std::int64_t nowUnix();
std::int64_t startOfToday();
std::int64_t endOfToday();
std::int64_t dueToday();
std::int64_t dueTomorrow();
std::int64_t dueWeekend();
std::int64_t dueNextWeek();
bool onOrBefore(std::int64_t ts, std::int64_t endExclusive);
bool isOverdue(std::int64_t ts);
const char* dateLabel(std::int64_t ts, const char* noneLabel);

} // namespace bizzbee
