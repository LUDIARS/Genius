import { MODEL_ROLES, resolveModel } from "@ludiars/one-shot";
import { contract } from '../contract-runtime.js'; /* augur-inject:import:6bdb71d3 */
import augurContract_596f907b from '../contracts/claude-model.contract.js'; /* augur-inject:contract-predicate:b8c6c114 */

export function resolveClaudeModel(configuredModel: string): string {
  const role = configuredModel.replace(/\[\d+[km]\]$/i, "");
  return MODEL_ROLES.claude.some((candidate) => candidate === role)
    ? resolveModel(configuredModel, "claude")
    : configuredModel;
}
// @ts-expect-error augur-inject
resolveClaudeModel = contract(resolveClaudeModel, { ...augurContract_596f907b, contractId: 'C-11', mode: 'observe', sample: 1, where: 'src/distill/claude-model.ts:3', rule: 'contract-wrap', id: '596f907b' }); /* augur-inject:contract-wrap:596f907b */
