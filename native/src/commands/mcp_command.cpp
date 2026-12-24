// Domain: cli-and-eval
#include "commands/mcp_command.hpp"

#include <utility>

#include "client/genius_http_client.hpp"
#include "mcp/genius_tools.hpp"
#include "mcp/stdio_server.hpp"
#include "mcp/tool_definitions.hpp"

namespace gn::commands {

int run_mcp_command(std::istream& in, std::ostream& out, McpDependencies dependencies) {
	const mcp::GeniusTools tools(client::create_genius_http_client(dependencies.config, std::move(dependencies.fetch)), dependencies.diagnostics);
	const mcp::StdioServerOptions options{
		.name = "genius",
		.version = "0.1.0",
		.tools = mcp::tool_definitions(),
		.call = [&tools](const std::string& name, const json::Value* arguments) { return tools.call(name, arguments); },
		.diagnostics = dependencies.diagnostics,
	};
	mcp::run_stdio_server(options, in, out);
	return 0;
}

}
