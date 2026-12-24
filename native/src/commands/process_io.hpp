// Domain: cli-and-eval
#pragma once
//main の引数を UTF-8 で受け、標準出力を UTF-8 で出すための準備
//  Windows の main の引数は ANSI のコードページ (日本語なら CP932) なので、GetCommandLineW から読み直す
#include <string>
#include <vector>

namespace gn::commands {

//プログラムの名前を除いた引数。正しくない UTF-8 のバイトは U+FFFD にする (Node の process.argv と同じ)
std::vector<std::string> utf8_arguments(int argc, char** argv);

//生きている間、Windows のコンソールの出力を UTF-8 にする (終わりに元へ戻す)。ほかの OS では何もしない
class Utf8Console {
public:
	Utf8Console();
	~Utf8Console();
	Utf8Console(const Utf8Console&) = delete;
	Utf8Console& operator=(const Utf8Console&) = delete;

#ifdef _WIN32
private:
	unsigned int previous_ = 0;
#endif
};

}
