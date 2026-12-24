// Domain: persistence-schema
//@spec 8. 人間の判断が要ること
#pragma once
//PostgreSQL が文を断った (制約違反・構文の誤りなど)。portus::DbTimeout / DbDisconnected と違い、接続は使い続けてよい。
//サーバのエラー文は値 (カードの本文など) を含み得るので持たない。SQLSTATE と制約の名前だけを持つ
#include <stdexcept>
#include <string>

namespace gn::pg {

class StatementRejected : public std::runtime_error {
public:
	StatementRejected(std::string sqlstate, std::string constraint)
		: std::runtime_error("PostgreSQL statement rejected (SQLSTATE " + sqlstate + (constraint.empty() ? "" : ", constraint " + constraint) + ")"),
		  sqlstate_(std::move(sqlstate)), constraint_(std::move(constraint)) {}

	const std::string& sqlstate() const { return sqlstate_; }
	const std::string& constraint() const { return constraint_; }

private:
	std::string sqlstate_;
	std::string constraint_;
};

}
