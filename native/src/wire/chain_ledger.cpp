// Domain: service-link
#include "wire/chain_ledger.hpp"

#include <optional>
#include <string>
#include <utility>

#include <portus/json.hpp>

#include "clock/now_ms.hpp"
#include "pg/session.hpp"
#include "pg/values.hpp"

namespace gn::wire {
namespace {

std::optional<portus::ChainRecord> read(const std::string& text) {
	try {
		return portus::parse_chain_record(portus::Json::parse(text)).value;
	} catch (const portus::JsonError&) {
		return std::nullopt;
	}
}

}

void ChainLedger::save(const portus::ChainRecord& record) {
	pg::Session session(pool_);
	pg::Params params;
	params.text(record.key.service).text(record.key.chain).text(record.key.call).text(portus::to_json(record).dump()).integer(clock::now_ms());
	session.execute(
		"INSERT INTO service_chains(service, chain, call, record, updated_at) VALUES ($1, $2, $3, $4, $5)\n"
		"ON CONFLICT (service, chain, call) DO UPDATE SET record = excluded.record, updated_at = excluded.updated_at",
		params.views());
}

void ChainLedger::forget(const portus::ChainKey& key) {
	pg::Session session(pool_);
	pg::Params params;
	params.text(key.service).text(key.chain).text(key.call);
	session.execute("DELETE FROM service_chains WHERE service = $1 AND chain = $2 AND call = $3", params.views());
}

std::vector<portus::ChainRecord> ChainLedger::load() {
	std::vector<portus::ChainKey> keys;
	for (portus::ChainKey last;;) {
		pg::Session session(pool_);
		pg::Params params;
		params.text(last.service).text(last.chain).text(last.call);
		const auto rows = session.query("SELECT service, chain, call FROM service_chains WHERE (service, chain, call) > ($1, $2, $3)\n"
			"ORDER BY service, chain, call LIMIT 1000", params.views());
		if (rows.empty()) break;
		for (const auto& row : rows) {
			keys.push_back({ pg::required_text(row, 0, "service"), pg::required_text(row, 1, "chain"), pg::required_text(row, 2, "call") });
		}
		last = keys.back();
	}
	//記録は 1 件が数 MiB になりうるので、1 件ずつ読む
	std::vector<portus::ChainRecord> out;
	for (const portus::ChainKey& key : keys) {
		std::optional<portus::ChainRecord> record;
		{
			pg::Session session(pool_);
			pg::Params params;
			params.text(key.service).text(key.chain).text(key.call);
			const auto rows = session.query("SELECT record FROM service_chains WHERE service = $1 AND chain = $2 AND call = $3", params.views(), 1);
			if (!rows.empty()) record = read(pg::required_text(rows[0], 0, "record"));
		}
		if (record) out.push_back(*std::move(record));
		else forget(key);
	}
	return out;
}

}
