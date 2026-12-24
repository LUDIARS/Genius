// Domain: cards-store
#pragma once
//入力の検証の失敗 (TS の zod の parse が投げる ZodError に当たる)。HTTP では 400 に写す (W5)
#include <stdexcept>
#include <string>

namespace gn::domain {

class ValidationError : public std::invalid_argument {
public:
	explicit ValidationError(const std::string& message) : std::invalid_argument(message) {}
};

}
