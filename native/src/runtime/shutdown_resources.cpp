// Domain: service-runtime
//@spec 4.4 非同期処理
#include "runtime/shutdown_resources.hpp"

#include <exception>
#include <stdexcept>
#include <string>

namespace gn::runtime {
namespace {

std::string message_of(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const std::exception& known) {
		return known.what();
	} catch (...) {
		return "unknown exception";
	}
}

}

void close_server_and_runtime(const std::function<void()>& close_server, const std::function<void()>& close_runtime) {
	std::exception_ptr server_error;
	try {
		close_server();
	} catch (...) {
		server_error = std::current_exception();
	}
	try {
		close_runtime();
	} catch (...) {
		if (!server_error) throw;
		throw std::runtime_error("Server and Genius runtime shutdown both failed: " + message_of(server_error) + "; " + message_of(std::current_exception()));
	}
	if (server_error) std::rethrow_exception(server_error);
}

}
