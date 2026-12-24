// Domain: native-foundation
#pragma once
//最小のテストの枠。1 ファイル = 1 実行ファイル = 1 ctest。外部サービスやネットワークに繋がない
//  GN_TEST("名前") { ... }   GN_CHECK(式)   GN_CHECK_EQ(a, b)   GN_CHECK_THROWS(式)   GN_CHECK_THROWS_WITH(式, 型, "文言")
//名前は移植元の TS テストの it('…') と同じ文言にする (spec/plan/cpp-port.md の 6 章)
#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace gn::test {

struct Case {
	std::string name;
	std::function<void()> body;
};

inline std::vector<Case>& cases() {
	static std::vector<Case> all;
	return all;
}

struct Registrar {
	Registrar(std::string name, std::function<void()> body) { cases().push_back({ std::move(name), std::move(body) }); }
};

class Failure : public std::exception {
public:
	explicit Failure(std::string message) : message_(std::move(message)) {}
	const char* what() const noexcept override { return message_.c_str(); }
private:
	std::string message_;
};

template <class T>
std::string show(const T& value) {
	std::ostringstream out;
	if constexpr (requires { out << value; }) {
		out << value;
	} else {
		out << "<value>";
	}
	return out.str();
}

inline std::string where(const char* file, int line) {
	return std::string(file) + ":" + std::to_string(line);
}

//第 1 引数があれば、名前にその文字列を含むケースだけを動かす
inline int run_all(int argc, char** argv) {
	const std::string filter = argc > 1 ? argv[1] : "";
	int failed = 0;
	int ran = 0;
	for (const auto& c : cases()) {
		if (!filter.empty() && c.name.find(filter) == std::string::npos) continue;
		++ran;
		try {
			c.body();
			std::cout << "ok   " << c.name << "\n";
		} catch (const std::exception& e) {
			++failed;
			std::cout << "FAIL " << c.name << "\n     " << e.what() << "\n";
		}
	}
	std::cout << ran - failed << "/" << ran << " passed\n";
	if (ran == 0) {
		std::cout << "no test case matched\n";
		return 1;
	}
	return failed == 0 ? 0 : 1;
}

}

#define GN_TEST_CONCAT_INNER(a, b) a##b
#define GN_TEST_CONCAT(a, b) GN_TEST_CONCAT_INNER(a, b)
#define GN_TEST(name)                                                                                  \
	static void GN_TEST_CONCAT(gn_test_body_, __LINE__)();                                             \
	static const ::gn::test::Registrar GN_TEST_CONCAT(gn_test_registrar_, __LINE__)(name, &GN_TEST_CONCAT(gn_test_body_, __LINE__)); \
	static void GN_TEST_CONCAT(gn_test_body_, __LINE__)()

#define GN_CHECK(expr)                                                                                 \
	do {                                                                                               \
		if (!(expr)) throw ::gn::test::Failure(::gn::test::where(__FILE__, __LINE__) + ": " #expr);     \
	} while (false)

#define GN_CHECK_EQ(actual, expected)                                                                  \
	do {                                                                                               \
		const auto gn_actual_ = (actual);                                                              \
		const auto gn_expected_ = (expected);                                                          \
		if (!(gn_actual_ == gn_expected_)) {                                                           \
			throw ::gn::test::Failure(::gn::test::where(__FILE__, __LINE__) + ": " #actual " == " #expected \
				" (actual " + ::gn::test::show(gn_actual_) + ", expected " + ::gn::test::show(gn_expected_) + ")"); \
		}                                                                                              \
	} while (false)

#define GN_CHECK_THROWS(expr)                                                                          \
	do {                                                                                               \
		bool gn_threw_ = false;                                                                        \
		try {                                                                                          \
			(void)(expr);                                                                              \
		} catch (...) {                                                                                \
			gn_threw_ = true;                                                                          \
		}                                                                                              \
		if (!gn_threw_) throw ::gn::test::Failure(::gn::test::where(__FILE__, __LINE__) + ": expected a throw: " #expr); \
	} while (false)

//型 Type の例外が投げられ、what() が needle を含むこと (TS の toThrowError(/…/) に当たる)
#define GN_CHECK_THROWS_WITH(expr, Type, needle)                                                       \
	do {                                                                                               \
		bool gn_threw_ = false;                                                                        \
		try {                                                                                          \
			(void)(expr);                                                                              \
		} catch (const Type& gn_error_) {                                                              \
			gn_threw_ = true;                                                                          \
			if (std::string(gn_error_.what()).find(needle) == std::string::npos) {                     \
				throw ::gn::test::Failure(::gn::test::where(__FILE__, __LINE__) + ": message of " #expr \
					" lacks \"" + std::string(needle) + "\": " + gn_error_.what());                   \
			}                                                                                          \
		}                                                                                              \
		if (!gn_threw_) throw ::gn::test::Failure(::gn::test::where(__FILE__, __LINE__) + ": expected " #Type ": " #expr); \
	} while (false)

#define GN_TEST_MAIN()                                                                                 \
	int main(int argc, char** argv) { return ::gn::test::run_all(argc, argv); }
