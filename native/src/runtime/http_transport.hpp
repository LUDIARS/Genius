// Domain: service-runtime
#pragma once
//Portus の HttpServer から api::ApiApp を呼ぶ通信の層 (src/server.ts の serve に当たる、W5b)
//  経路の判断・検査・応答は ApiApp が持つ。ここは要求を ApiRequest に写し、応答を返すだけ
//  close は新しい要求を 503 で断りながら、受けた要求の応答が返り終わるのを待ってから接続を閉じる (Node の server.close と同じく、
//  待ちの上限は無い。Node 版は新しい接続を受けないが、この Portus には待ち受けだけを止める口が無いので 503 で答える)
#include <cstddef>
#include <memory>
#include <string>

#include "api/app.hpp"

namespace gn::runtime {

struct HttpTransportOptions {
	//回答や席の提案づくりは分の単位で 1 本を塞ぐので、短い要求が待たされないだけの数にする
	std::size_t worker_threads = 16;
};

class HttpTransport {
public:
	//app は HttpTransport より長く生きること
	explicit HttpTransport(const api::ApiApp& app, HttpTransportOptions options = {});
	~HttpTransport();
	HttpTransport(const HttpTransport&) = delete;
	HttpTransport& operator=(const HttpTransport&) = delete;

	//待ち受けたポートを返す (port = 0 で空きポート)。待ち受けられなければ std::runtime_error
	int listen(int port, const std::string& host);
	void close();

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}
