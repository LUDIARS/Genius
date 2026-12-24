// Domain: persistence-schema
#include "pg/pool.hpp"

#include <algorithm>
#include <condition_variable>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include <portus/env.hpp>

#include "config/errors.hpp"
#include "pg/connection.hpp"

namespace gn::pg {
namespace {

using Clock = std::chrono::steady_clock;
constexpr std::size_t DATABASE_URL_LIMIT = 16 * 1024;

class PoolState {
public:
	PoolState(std::string database_url, PoolPolicy pool_policy) : url(std::move(database_url)), policy(pool_policy) { idle_.reserve(policy.capacity); }

	//待機中の接続か、新しく張る枠 (空の handle) を返す
	PgHandle checkout(portus::DbDeadline deadline) {
		std::unique_lock lock(mutex_);
		if (!available_.wait_until(lock, deadline, [&] { return !idle_.empty() || total_ < policy.capacity; })) {
			throw portus::DbTimeout("PostgreSQL pool wait expired");
		}
		require_time(deadline);
		while (!idle_.empty()) {
			Idle entry = std::move(idle_.back());
			idle_.pop_back();
			if (Clock::now() < entry.expires) return std::move(entry.connection);
			//後ろほど新しいので、これが切れていれば残りも切れている。枠を返す前に閉じる
			total_ -= idle_.size() + 1;
			idle_.clear();
			available_.notify_all();
		}
		++total_;
		return PgHandle(nullptr, PQfinish);
	}

	void checkin(PgHandle connection) {
		if (connection && (PQstatus(connection.get()) != CONNECTION_OK || PQtransactionStatus(connection.get()) != PQTRANS_IDLE)) connection.reset();
		{
			const std::lock_guard lock(mutex_);
			if (connection) idle_.push_back({ std::move(connection), Clock::now() + policy.idle_timeout });
			else --total_;
		}
		available_.notify_one();
	}

	const std::string url;
	const PoolPolicy policy;

private:
	struct Idle {
		PgHandle connection;
		portus::DbDeadline expires;
	};
	std::mutex mutex_;
	std::condition_variable available_;
	std::vector<Idle> idle_;
	std::size_t total_ = 0;
};

class Lease final : public PgConnection {
public:
	Lease(std::shared_ptr<PoolState> state, portus::DbDeadline deadline) : PgConnection(state->policy), state_(std::move(state)) {
		connection_ = state_->checkout(deadline);
	}
	~Lease() override { state_->checkin(std::move(connection_)); }
	Lease(const Lease&) = delete;
	Lease& operator=(const Lease&) = delete;

	bool connected() const { return connection_ != nullptr; }
	void open(portus::DbDeadline deadline) { connection_ = connect(state_->url, state_->policy, deadline); }

private:
	std::shared_ptr<PoolState> state_;
};

class Pool final : public portus::DbPool {
public:
	Pool(std::string url, PoolPolicy policy) : state_(std::make_shared<PoolState>(std::move(url), policy)) {}

	std::unique_ptr<portus::DbConnection> acquire(portus::DbDeadline deadline) override {
		deadline = std::min(deadline, Clock::now() + state_->policy.acquire_timeout);
		require_time(deadline);
		auto lease = std::make_unique<Lease>(state_, deadline);
		if (lease->connected()) return lease;
		//libpq は名前解決を同期で行うことがある。接続する側が終わるまで枠を持ったまま、呼び出し側は期限で返す
		std::packaged_task<std::unique_ptr<Lease>()> task([lease = std::move(lease), deadline]() mutable {
			lease->open(deadline);
			return std::move(lease);
		});
		auto result = task.get_future();
		std::thread(std::move(task)).detach();
		if (result.wait_until(deadline) != std::future_status::ready) throw portus::DbTimeout("PostgreSQL connect deadline expired");
		require_time(deadline);
		return result.get();
	}

private:
	const std::shared_ptr<PoolState> state_;
};

}

std::unique_ptr<portus::DbPool> make_pool(std::string url, PoolPolicy policy) {
	if (url.size() > DATABASE_URL_LIMIT || url.find('\0') != std::string::npos || (!url.starts_with("postgres://") && !url.starts_with("postgresql://"))) {
		throw std::invalid_argument(std::string(DATABASE_URL_ENV) + " must be a PostgreSQL connection URL (postgres://...)");
	}
	//libpq が読めない URL (壊れた %xx など) は最初の接続まで待たずに断る
	if (!url_options(url)) throw std::invalid_argument(std::string(DATABASE_URL_ENV) + " could not be parsed as a PostgreSQL connection URL");
	if (policy.capacity == 0) throw std::invalid_argument("PostgreSQL pool capacity must be >= 1");
	return std::make_unique<Pool>(std::move(url), policy);
}

std::unique_ptr<portus::DbPool> make_pool_from_environment(PoolPolicy policy) {
	std::string url = portus::get_env(DATABASE_URL_ENV);
	if (url.empty()) throw config::ConfigError(std::string(DATABASE_URL_ENV) + " is not set (the C++ build stores data in PostgreSQL)");
	return make_pool(std::move(url), policy);
}

}
