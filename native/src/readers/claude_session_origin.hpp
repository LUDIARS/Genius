// Domain: session-discard
#pragma once
//Lictor で包んだ Claude Code セッションの transcript JSONL から Concordia の session id (lictor-<uuid>) を取り出す
//(src/readers/claude-session-origin.ts、spec/feature/operations.md §14)
//  手掛かりは attachment.type = "environment" の記録の snapshot.additionalWorkingDirectories に Lictor が足す
//  .../lictor/sessions/lictor-<uuid> だけ。本文中の lictor-... (親セッションの id などが混ざる) は使わない。
//  見つからない・複数の id が出るときは std::nullopt (= 特定できない。終わりを確かめられないので discard しない側へ倒れる)
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace gn::readers {

//environment の記録は transcript の頭 (起動直後の数行) に出る。全文を二度読まないよう走査する行数を絞る
inline constexpr std::size_t SESSION_ORIGIN_PROBE_MAX_LINES = 500;

//SourceDocument.metadata の上の Concordia session id の key。値は文字列か null
inline constexpr std::string_view CONCORDIA_SESSION_ID_METADATA_KEY = "concordiaSessionId";

//読めなければ std::system_error
std::optional<std::string> probe_claude_concordia_session_id(const std::string& absolute_path,
	std::size_t max_lines = SESSION_ORIGIN_PROBE_MAX_LINES);

//1 つの transcript ファイルから Concordia session id を引く関数
using ConcordiaSessionProbe = std::function<std::optional<std::string>(const std::string& absolute_path)>;

}
