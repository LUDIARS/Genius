// Domain: distillation
#pragma once
//claude CLI (claude -p) を蒸留の LLM にする backend (src/distill/claude-cli-llm.ts の移植)
//  シェルを通さずに起動し (lapilli::process)、信頼できる指示は --system-prompt、信頼できない本文は stdin で渡す。
//  道具・スラッシュコマンド・MCP・セッションの保存は切る。失敗の文面に stderr と本文は写さない
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "distill/distill_llm.hpp"

namespace gn::distill {

struct ClaudeCliLlmOptions {
	std::optional<std::string> command;				//無ければ "claude" (PATH で探す)
	std::vector<std::string> command_args;			//ラッパーと決まった振る舞いのテスト用の前置きの引数
	std::optional<std::filesystem::path> cwd;		//無ければこのプロセスの作業ディレクトリ
	std::string model;
	std::string sensitive_check_model;
};

class ClaudeCliDistillLlm : public DistillLlm {
public:
	//空の command・モデルは std::invalid_argument
	explicit ClaudeCliDistillLlm(ClaudeCliLlmOptions options);

	//--version で起動できるかを見てから、使うモデルごとに 1 回短い JSON を出させる
	void assert_ready() override;
	std::string complete(const DistillCompletionRequest& request) override;

private:
	std::string command_;
	std::vector<std::string> command_args_;
	std::filesystem::path cwd_;
	std::string model_;
	std::string sensitive_check_model_;
};

}
