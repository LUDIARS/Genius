// Domain: configuration
#pragma once
//設定の相対パスを Node 版 (node:path の resolve / dirname / isAbsolute) と同じ形に解決する
//  resolve: 絶対化して "." ".." を畳み、末尾の区切りを落とす (ルートを除く)
#include <initializer_list>
#include <string>
#include <string_view>

namespace gn::config {

//dirname
std::string parent_directory(const std::string& path);

//resolve(base, ...segments)。base が相対ならカレントディレクトリから
std::string resolve_path(const std::string& base, std::initializer_list<std::string_view> segments = {});

//isAbsolute(value) ? value : resolve(directory, value)。絶対パスは Node 版と同じく畳まずにそのまま返す
std::string resolve_from(const std::string& directory, const std::string& value);

}
