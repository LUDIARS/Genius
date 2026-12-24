// Domain: native-foundation
#pragma once
//テストごとの一時ディレクトリ。破棄で中身ごと消す
#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

namespace gn::test {

class TempDir {
public:
	TempDir() {
		static std::atomic<unsigned> counter{ 0 };
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		path_ = std::filesystem::temp_directory_path() /
			("genius-native-" + std::to_string(stamp) + "-" + std::to_string(counter.fetch_add(1)));
		std::filesystem::create_directories(path_);
	}
	~TempDir() {
		std::error_code ignored;	//後始末の失敗でテストの結果を変えない (中身はテストが作った一時ファイルだけ)
		std::filesystem::remove_all(path_, ignored);
	}
	TempDir(const TempDir&) = delete;
	TempDir& operator=(const TempDir&) = delete;

	const std::filesystem::path& path() const { return path_; }
	std::string file(const std::string& name) const { return (path_ / name).string(); }

private:
	std::filesystem::path path_;
};

}
