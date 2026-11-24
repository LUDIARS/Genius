import { stat } from "node:fs/promises";
import { basename, resolve } from "node:path";

import { createTierTwoBatch } from "./batch.js";
import {
  CONCORDIA_SESSION_ID_METADATA_KEY,
  type ConcordiaSessionProbe,
} from "./claude-session-origin.js";
import { listFilesRecursively, resolveSourceFile } from "./file-tree.js";
import {
  createReplayableJsonlTranscript,
  type TranscriptRecordFormatter,
} from "./jsonl-transcript.js";
import { SourceReaderError } from "./reader-error.js";
import {
  sourceRefFor,
  type ListDocumentsOptions,
  type ReaderCursor,
  type SourceDocument,
  type SourceDocumentBatch,
  type SourceDocumentDescriptor,
  type SourceName,
  type SourceReader,
} from "./source-reader.js";

export class TierTwoJsonlReader implements SourceReader {
  public readonly tier = 2 as const;
  private readonly rootDirectory: string;

  public constructor(
    public readonly source: Extract<SourceName, "claude-jsonl" | "codex-jsonl">,
    rootDirectory: string,
    private readonly formatter: TranscriptRecordFormatter,
    /**
     * Concordia session id を transcript から引く手段。null = この形式には
     * 構造的な手掛かりが無い (codex)。文書は「元のセッション不明」として扱われる。
     */
    private readonly sessionProbe: ConcordiaSessionProbe | null = null,
  ) {
    if (rootDirectory.trim().length === 0) {
      throw new TypeError("rootDirectory must be a non-empty path");
    }
    this.rootDirectory = resolve(rootDirectory);
  }

  public async listDocuments(
    cursor: ReaderCursor | null,
    options?: ListDocumentsOptions,
  ): Promise<SourceDocumentBatch> {
    const files = await listFilesRecursively(
      this.source,
      this.rootDirectory,
      (locator) => locator.toLowerCase().endsWith(".jsonl"),
    );
    const descriptors = files.map((file): SourceDocumentDescriptor => ({
      source: this.source,
      tier: this.tier,
      locator: file.locator,
      mtimeMs: file.mtimeMs,
      sizeBytes: file.sizeBytes,
    }));
    return createTierTwoBatch(this.source, descriptors, cursor, options?.budgetFiles);
  }

  public async readDocument(
    descriptor: SourceDocumentDescriptor,
  ): Promise<SourceDocument> {
    this.assertDescriptor(descriptor);
    const absolutePath = resolveSourceFile(
      this.source,
      this.rootDirectory,
      descriptor.locator,
    );
    let fileStat;
    try {
      fileStat = await stat(absolutePath);
    } catch (error) {
      throw new SourceReaderError(this.source, "JSONL source document is unavailable", {
        locator: descriptor.locator,
        cause: error,
      });
    }
    if (!fileStat.isFile()) {
      throw new SourceReaderError(this.source, "JSONL source document is not a file", {
        locator: descriptor.locator,
      });
    }

    return {
      descriptor,
      sourceRef: sourceRefFor(descriptor),
      title: basename(descriptor.locator, ".jsonl"),
      content: createReplayableJsonlTranscript(
        this.source,
        descriptor.locator,
        absolutePath,
        this.formatter,
      ),
      metadata: {
        format: "jsonl-transcript",
        [CONCORDIA_SESSION_ID_METADATA_KEY]: await this.#probe(descriptor.source, absolutePath, descriptor.locator),
      },
    };
  }

  /**
   * source-relative locator の transcript が属する Concordia session id
   * (spec/feature/operations.md §14)。特定できなければ null。質問の元セッションを
   * カードの sourceRef から辿るときに使う。
   */
  public async concordiaSessionIdFor(locator: string): Promise<string | null> {
    if (this.sessionProbe === null) return null;
    const absolutePath = resolveSourceFile(this.source, this.rootDirectory, locator);
    return this.#probe(this.source, absolutePath, locator);
  }

  async #probe(
    source: SourceName,
    absolutePath: string,
    locator: string,
  ): Promise<string | null> {
    if (this.sessionProbe === null) return null;
    try {
      return await this.sessionProbe(absolutePath);
    } catch (error) {
      throw new SourceReaderError(source, "cannot probe the transcript's Concordia session", {
        locator,
        cause: error,
      });
    }
  }

  private assertDescriptor(descriptor: SourceDocumentDescriptor): void {
    if (descriptor.source !== this.source || descriptor.tier !== this.tier) {
      throw new SourceReaderError(this.source, "descriptor belongs to another reader", {
        locator: descriptor.locator,
      });
    }
  }
}
