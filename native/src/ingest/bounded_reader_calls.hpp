// Domain: ingest-pipeline
#pragma once
//リーダの呼び出しに上限の時間をかける (SPEC-GENIUS-INGEST-READER-IO-TIMEOUT、
//spec/plan/problem_logs/2026-09-01-ingest-reader-io-no-timeout.md)
//  リーダの呼び出しが返らないまま run 全体が止まらないよう、呼び出しを別のスレッドで走らせて上限まで待つ。走り出した呼び出しは
//  止められないので、時間切れの後は待たずに run を進める (Node 版も受け取った Promise は止められない)。
//  C++ 版で足したこと: 時間切れの呼び出しが戻るまで、同じ source のリーダへ次の呼び出しを渡さない (リーダは 1 本のスレッド
//  からしか使わない前提なので、詰まった呼び出しと並べて呼ばない)。その間の呼び出しは SourceReaderError で断る。
//  呼び出しはリーダを生のまま使うので、リーダはこれより長く生きること (ReaderResolver の約束)
#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "readers/reader_error.hpp"

namespace gn::ingest {

// Thread-safety: thread-safe。task は呼び出しごとの別スレッドで動き、時間切れの後も動き続けうる (task が使うものは値か shared_ptr で渡す)。
class BoundedReaderCalls {
public:
	//時間切れなら SourceReaderTimeout "<operation> timed out after <ms>ms"。前の時間切れの呼び出しがまだ戻っていなければ
	//SourceReaderError で断る (task は呼ばない)。task の例外はそのまま投げ直す
	template <class Result>
	Result call(const std::string& source, std::string_view operation, std::chrono::milliseconds timeout, std::function<Result()> task) {
		const auto busy = acquire(source, operation);
		auto promise = std::make_shared<std::promise<Result>>();
		std::future<Result> future = promise->get_future();
		std::thread([busy, promise, task = std::move(task)]() mutable {
			//リーダの仕事が終わってから空きにし、それから結果を渡す (結果を受けた呼び出し側がすぐ次を呼んでも断られない)
			std::optional<Result> result;
			std::exception_ptr error;
			try {
				result.emplace(task());
			} catch (...) {
				error = std::current_exception();
			}
			busy->store(false);
			if (error) promise->set_exception(error);
			else promise->set_value(std::move(*result));
		}).detach();
		if (future.wait_for(timeout) != std::future_status::ready) {
			throw readers::SourceReaderTimeout(source, std::string(operation) + " timed out after " + std::to_string(timeout.count()) + "ms");
		}
		return future.get();
	}

private:
	std::shared_ptr<std::atomic<bool>> acquire(const std::string& source, std::string_view operation);

	std::mutex mutex_;
	std::map<std::string, std::shared_ptr<std::atomic<bool>>> busy_;
};

}
