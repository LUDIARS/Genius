// Domain: service-runtime
#include "runtime/stop_signal.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <thread>
#include <utility>

namespace gn::runtime {
namespace {

using Handler = void (*)(int);

constexpr std::array SIGNALS = {
	std::pair{ SIGINT, "SIGINT" },
	std::pair{ SIGTERM, "SIGTERM" },
#ifdef SIGBREAK
	std::pair{ SIGBREAK, "SIGBREAK" },
#endif
};

//シグナルのハンドラで触ってよいのは、ロックの要らない atomic だけ
std::atomic<int> received{ 0 };
static_assert(std::atomic<int>::is_always_lock_free);
std::array<Handler, SIGNALS.size()> previous{};

extern "C" void remember_signal(int signal) { received.store(signal); }

}

StopSignal::StopSignal() {
	received.store(0);
	for (std::size_t i = 0; i < SIGNALS.size(); ++i) previous.at(i) = std::signal(SIGNALS.at(i).first, remember_signal);
}

StopSignal::~StopSignal() {
	for (std::size_t i = 0; i < SIGNALS.size(); ++i) std::signal(SIGNALS.at(i).first, previous.at(i) == SIG_ERR ? SIG_DFL : previous.at(i));
}

std::string StopSignal::wait() {
	for (;;) {
		const int signal = received.load();
		for (const auto& [number, name] : SIGNALS) {
			if (signal == number) return name;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
	}
}

}
