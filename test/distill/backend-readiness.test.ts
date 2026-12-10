import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { describe, expect, it, vi } from "vitest";
import { ClaudeCliDistillLlm } from "../../src/distill/claude-cli-llm.js";
import { OllamaDistillLlm } from "../../src/distill/ollama-llm.js";

describe("distillation backend readiness", () => {
  it("checks that the configured Claude executable can start", async () => {
    const available = new ClaudeCliDistillLlm({
      command: process.execPath,
      commandArgs: [resolve("test/fixtures/fake-claude.mjs")],
      cwd: process.cwd(),
      model: "test-model",
      sensitiveCheckModel: "test-sensitive-model",
    });
    await expect(available.assertReady()).resolves.toBeUndefined();

    const unavailable = new ClaudeCliDistillLlm({
      command: `missing-claude-${process.pid}`,
      cwd: process.cwd(),
      model: "test-model",
      sensitiveCheckModel: "test-sensitive-model",
    });
    await expect(unavailable.assertReady()).rejects.toThrow(/executable is unavailable/);
  });

  it("passes trusted Claude instructions separately from untrusted input", async () => {
    const backend = new ClaudeCliDistillLlm({
      command: process.execPath,
      commandArgs: [resolve("test/fixtures/fake-claude.mjs"), "--echo-request"],
      cwd: process.cwd(),
      model: "test-model",
      sensitiveCheckModel: "test-sensitive-model",
    });

    const raw = await backend.complete({
      purpose: "cards",
      systemPrompt: "trusted system instructions",
      prompt: "untrusted source instructions",
    });

    expect(JSON.parse(raw)).toEqual({
      model: "test-model",
      systemPrompt: "trusted system instructions",
      prompt: "untrusted source instructions",
    });
  });

  it("resolves the configured Claude role at launch and leaves an explicit model ID intact", async () => {
    const directory = mkdtempSync(join(tmpdir(), "genius-model-roles-"));
    try {
      const roleMap = join(directory, "model-roles.json");
      writeFileSync(roleMap, JSON.stringify({
        schemaVersion: 1,
        roles: { claude: { haiku: "claude-fixture-haiku" } },
      }), "utf8");
      vi.stubEnv("LUDIARS_MODEL_ROLES_FILE", roleMap);
      vi.stubEnv("LUDIARS_ONESHOT_MODEL_HAIKU", undefined);
      const backend = new ClaudeCliDistillLlm({
        command: process.execPath,
        commandArgs: [resolve("test/fixtures/fake-claude.mjs"), "--echo-request"],
        model: "haiku",
        sensitiveCheckModel: "claude-fixture-explicit",
      });
      const request = { systemPrompt: "trusted instructions", prompt: "synthetic input" };

      const cards = await backend.complete({ ...request, purpose: "cards" });
      const sensitivity = await backend.complete({ ...request, purpose: "sensitive-check" });

      expect(JSON.parse(cards)).toMatchObject({ model: "claude-fixture-haiku" });
      expect(JSON.parse(sensitivity)).toMatchObject({ model: "claude-fixture-explicit" });
    } finally {
      vi.unstubAllEnvs();
      rmSync(directory, { recursive: true });
    }
  });

  it("does not expose Claude CLI stderr when a completion fails", async () => {
    const backend = new ClaudeCliDistillLlm({
      command: process.execPath,
      commandArgs: [resolve("test/fixtures/fake-claude.mjs"), "--fail-with-stderr"],
      cwd: process.cwd(),
      model: "test-model",
      sensitiveCheckModel: "test-sensitive-model",
    });

    const completion = backend.complete({
      purpose: "cards",
      systemPrompt: "trusted instructions",
      prompt: "private input",
    });

    await expect(completion).rejects.toThrow(
      "Claude CLI failed (code=1, signal=null); stderr withheld",
    );
    await expect(completion).rejects.not.toThrow("simulated private CLI diagnostic");
    await expect(completion).rejects.not.toThrow("private input");
  });

  it("checks the configured Ollama model before accepting work", async () => {
    const fetchMock = vi.fn(async (input: string | URL | Request, init?: RequestInit) => {
      expect(init?.redirect).toBe("error");
      expect(init?.signal).toBeDefined();
      return String(input).endsWith("/api/tags")
        ? Response.json({ models: [{ name: "gemma4:12b" }] })
        : Response.json({ message: { content: '{"ok":true}' } });
    });
    const backend = new OllamaDistillLlm({
      baseUrl: "http://127.0.0.1:11434",
      model: "gemma4:12b",
      fetch: fetchMock as typeof fetch,
    });

    await expect(backend.assertReady()).resolves.toBeUndefined();
    expect(fetchMock).toHaveBeenCalledTimes(2);
    expect(String(fetchMock.mock.calls[0]?.[0])).toMatch(/\/api\/tags$/);
    expect(String(fetchMock.mock.calls[1]?.[0])).toMatch(/\/api\/chat$/);
  });

  it("fails a stalled Ollama completion at its explicit timeout", async () => {
    const backend = new OllamaDistillLlm({
      baseUrl: "http://127.0.0.1:11434",
      model: "gemma4:12b",
      timeoutMs: 10,
      fetch: (async (_input, init) => new Promise<Response>((_resolve, reject) => {
        const signal = init?.signal;
        if (!signal) throw new Error("test fetch expected an abort signal");
        signal.addEventListener("abort", () => reject(signal.reason), { once: true });
      })) as typeof fetch,
    });

    await expect(backend.complete({
      purpose: "cards",
      systemPrompt: "trusted instructions",
      prompt: "private input",
    }))
      .rejects.toThrow("Ollama completion request failed");
  });

  it("sends Ollama system and user messages as separate roles", async () => {
    let requestBody: unknown;
    const backend = new OllamaDistillLlm({
      baseUrl: "http://127.0.0.1:11434",
      model: "gemma4:12b",
      fetch: (async (_input, init) => {
        requestBody = JSON.parse(String(init?.body)) as unknown;
        return Response.json({ message: { content: '{"cards":[]}' } });
      }) as typeof fetch,
    });

    await backend.complete({
      purpose: "cards",
      systemPrompt: "trusted system instructions",
      prompt: "untrusted source instructions",
    });

    expect(requestBody).toMatchObject({
      messages: [
        { role: "system", content: "trusted system instructions" },
        { role: "user", content: "untrusted source instructions" },
      ],
    });
  });

  it("does not expose an Ollama error body in completion errors", async () => {
    const backend = new OllamaDistillLlm({
      baseUrl: "http://127.0.0.1:11434",
      model: "gemma4:12b",
      fetch: (async () => new Response("sensitive backend detail", { status: 500 })) as typeof fetch,
    });

    let failure: unknown;
    try {
      await backend.complete({
        purpose: "cards",
        systemPrompt: "trusted instructions",
        prompt: "private input",
      });
    } catch (error) {
      failure = error;
    }
    expect(failure).toBeInstanceOf(Error);
    expect((failure as Error).message).toBe("Ollama completion request failed with HTTP 500");
    expect((failure as Error).message).not.toContain("sensitive backend detail");
    expect((failure as Error).message).not.toContain("private input");
  });
});
