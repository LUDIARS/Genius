// Domain: judgment-outcome
#pragma once
//提案の無いカード・確定済みの提案への確定操作 (src/seats/seat-proposal-service.ts の SeatDecisionConflictError の移植)。HTTP では 409 (W5)
#include <stdexcept>
#include <string>

namespace gn::seats {

class SeatDecisionConflictError : public std::runtime_error {
public:
	explicit SeatDecisionConflictError(const std::string& message) : std::runtime_error(message) {}
};

}
