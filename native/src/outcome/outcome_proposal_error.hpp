// Domain: judgment-outcome
#pragma once
//案の無いカード・確定済みの案・もう outcome のあるカードへの確定操作や作り直し。HTTP では 409 (W5)
#include <stdexcept>
#include <string>

namespace gn::outcome {

class OutcomeProposalConflictError : public std::runtime_error {
public:
	explicit OutcomeProposalConflictError(const std::string& message) : std::runtime_error(message) {}
};

}
