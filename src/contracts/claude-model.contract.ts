import { MODEL_ROLES, readRoleMap } from "@ludiars/one-shot";

export default {
  post: (result: string, configuredModel: string): true | string => {
    const role = MODEL_ROLES.claude.find(
      (candidate) => configuredModel === candidate
        || (/\[\d+[km]\]$/i.test(configuredModel) && configuredModel.startsWith(`${candidate}[`)),
    );
    if (role === undefined) return result === configuredModel || "explicit model ID changed";

    const mapped = process.env[`LUDIARS_ONESHOT_MODEL_${role.toUpperCase()}`]
      || readRoleMap()?.claude?.[role]
      || role;
    const expected = mapped.includes("[") ? mapped : mapped + configuredModel.slice(role.length);
    return result === expected || "Claude role did not resolve to the configured mapping";
  },
};
