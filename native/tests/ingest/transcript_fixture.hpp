// Domain: ingest-pipeline
#pragma once
//終わったセッションの transcript の合成データ (test/ingest/ended-session-discard.test.ts の environmentRecord・turn・ASK_TEXT)
#include <fstream>
#include <string>
#include <vector>

#include "json/stringify.hpp"
#include "sessions/session_status.hpp"
#include "temp_dir.hpp"

namespace gn::test {

inline const std::string SESSION_ID = "lictor-11111111-2222-3333-4444-555555555555";
inline const std::string OTHER_ID = "lictor-99999999-8888-7777-6666-555555555555";
inline const std::string ASK_TEXT =
	"どちらにしますか?\n```ask\n{\"question\":\"A か B か\",\"options\":[{\"label\":\"A\"},{\"label\":\"B\"}]}\n```";

inline std::string lictor_directory(const std::string& id) { return "C:\\Users\\someone\\.claude\\lictor\\sessions\\" + id; }

inline std::string environment_record(const std::vector<std::string>& directories) {
	json::Value::Array list;
	for (const auto& directory : directories) list.emplace_back(directory);
	json::Value snapshot = json::Value::object();
	snapshot.set("workingDirectory", "/work/repo");
	snapshot.set("additionalWorkingDirectories", json::Value(std::move(list)));
	json::Value attachment = json::Value::object();
	attachment.set("type", "environment");
	attachment.set("snapshot", std::move(snapshot));
	json::Value record = json::Value::object();
	record.set("type", "attachment");
	record.set("attachment", std::move(attachment));
	return json::stringify(record);
}

inline std::string turn(const std::string& role, const std::string& text) {
	json::Value message = json::Value::object();
	message.set("role", role);
	message.set("content", text);
	json::Value record = json::Value::object();
	record.set("type", role);
	record.set("message", std::move(message));
	return json::stringify(record);
}

inline void write_transcript(const TempDir& root, const std::vector<std::string>& lines) {
	std::ofstream out(root.file("session.jsonl"), std::ios::binary);
	for (const auto& line : lines) out << line << "\n";
}

class FixtureSessions final : public sessions::SessionStatusLookup {
public:
	explicit FixtureSessions(sessions::SessionEndState state) : state_(std::move(state)) {}
	std::vector<std::string> lookups;
	sessions::SessionEndState lookup(const std::string& session_id) override {
		lookups.push_back(session_id);
		return state_;
	}

private:
	sessions::SessionEndState state_;
};

}
