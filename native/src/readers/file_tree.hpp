// Domain: source-readers
#pragma once
//source のディレクトリを歩いてファイルを並べる (src/readers/file-tree.ts)
#include <functional>
#include <string_view>
#include <string>
#include <vector>

namespace gn::readers {

struct FileEntry {
	std::string absolute_path;
	std::string locator;	//root からの相対パス ("/" 区切り)
	double mtime_ms = 0;
	double size_bytes = 0;
};

//名前の順 (JS の文字列の < ) に深さ優先で歩く。ディレクトリとファイル以外 (シンボリックリンクを含む) は飛ばす。
//accepts が false の locator は stat もしない
std::vector<FileEntry> list_files_recursively(const std::string& source, const std::string& root_directory,
	const std::function<bool(const std::string&)>& accepts);

//ディレクトリでなければ SourceReaderError (無いときは cause に ENOENT などが入る)
void assert_directory(const std::string& source, const std::string& directory);

//locator を root の下の絶対パスにする。root の外を指す・root そのものなら SourceReaderError
std::string resolve_source_file(const std::string& source, const std::string& root_directory, const std::string& locator);

//path.resolve(root) (カレントディレクトリからの絶対パス、. と .. を畳み、末尾の区切りを落とす)
std::string resolve_root(const std::string& root_directory);

//value.toLowerCase().endsWith(suffix) (suffix は ASCII の小文字)。suffix に使う文字 (. a-z) へ Unicode の
//大文字から小文字になるものは無い (K の Kelvin 記号 → k だけ。拡張子・latest.json は k を含まない) ので ASCII で足りる
bool lowercase_ends_with(std::string_view value, std::string_view suffix);

//path.join(directory, name) の区切りで足す
std::string join_path(const std::string& directory, const std::string& name);

}
