// Domain: native-foundation
#pragma once
//@spec SPEC-GENIUS-NATIVE-FUZZ
//fuzz の入口に共通の道具
//  移植した関数は、Node 版と同じ決まった例外で悪い入力を断る。refuses() は、入口に名前を書いた例外だけを「断った」とみなす。
//  それ以外の例外 (std::out_of_range・std::bad_alloc・型の取り違えの std::logic_error など) は入口の外へ出て、クラッシュと同じく失敗になる
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "json/parse.hpp"
#include "net/fetch.hpp"
#include "text/utf8_decode.hpp"

namespace gn::fuzz {

inline std::string bytes_of(const std::uint8_t* data, std::size_t size) { return size == 0 ? std::string() : std::string(data, data + size); }

//読み手に渡る前に復号されている入力 (JSON の本文・LLM の出力・ファイルの中身) を、同じように正しい UTF-8 にする
inline std::string text_of(const std::uint8_t* data, std::size_t size) { return text::decode_utf8_lossy(bytes_of(data, size)); }

//rest の頭の 1 行を ("\n" を除いて) 切り取る。要求の行と本文のように、2 つ以上の入力を 1 つの見本に書くため
inline std::string_view take_line(std::string_view& rest) {
	const std::size_t end = rest.find('\n');
	const std::string_view line = rest.substr(0, end);
	rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
	return line;
}

//どの入力でも守る性質
inline void require(bool holds, const char* what) {
	if (holds) return;
	std::fprintf(stderr, "fuzz: broken property: %s\n", what);
	std::abort();
}

//call が、断るときの例外として名前を挙げたもので終わったら true
template <typename Error, typename... More, typename Call>
bool refuses(Call&& call) {
	try {
		if constexpr (sizeof...(More) > 0) return refuses<More...>(call);
		else call();
		return false;
	} catch (const Error&) {
		return true;
	}
}

inline std::optional<json::Value> json_of(std::string_view text) {
	std::optional<json::Value> value;
	refuses<json::ParseError>([&] { value = json::parse(text); });
	return value;
}

//ほかのサービスの応答を装う。1 回の要求に input の 1 行を返し、行が尽きたら空のオブジェクトを返す (ページ送りはそこで終わる)
//  外へは繋がない
class LineReplies {
public:
	explicit LineReplies(std::string input) : input_(std::move(input)) {}
	LineReplies(const LineReplies&) = delete;	//fetch() の返す関数が this を指す
	LineReplies& operator=(const LineReplies&) = delete;

	net::Fetch fetch() {
		return [this](const std::string&, const portus::FetchRequest&) {
			portus::FetchResponse response;
			response.status = 200;
			if (at_ >= input_.size()) {
				response.body = "{}";
				return response;
			}
			std::string_view rest = std::string_view(input_).substr(at_);
			response.body = std::string(take_line(rest));
			at_ = input_.size() - rest.size();
			return response;
		};
	}

private:
	std::string input_;
	std::size_t at_ = 0;	//次に返す行の頭
};

//応答の本文がいつも body
inline net::Fetch reply_with(std::string body) {
	return [body = std::move(body)](const std::string&, const portus::FetchRequest&) {
		portus::FetchResponse response;
		response.status = 200;
		response.body = body;
		return response;
	};
}

inline void write_file(const std::string& path, std::string_view content) {
	// NOLINTNEXTLINE(cpp-rules-C6.8): 入力 1 件ごとに書き直す一時ファイルで、残す値ではない (§C6.8)
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(content.data(), static_cast<std::streamsize>(content.size()));
	file.close();
	require(!file.fail(), "the temporary input file is written");
}

}
