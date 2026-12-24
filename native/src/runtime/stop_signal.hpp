// Domain: service-runtime
#pragma once
//止める合図 (SIGINT・SIGTERM、Windows では SIGBREAK も) を待つ。プロセスに 1 つだけ使う
#include <functional>
#include <string>

namespace gn::runtime {

class StopSignal {
public:
	StopSignal();	//ここから合図を受け止める
	~StopSignal();	//元の扱いに戻す
	StopSignal(const StopSignal&) = delete;
	StopSignal& operator=(const StopSignal&) = delete;

	//合図が来るまで待って、その名前 ("SIGINT" など) を返す
	std::string wait();
};

}
