// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Registers the workspace file tools with Leo via the WebMCP API
// (document.modelContext). The editing tool follows Anthropic's text-editor
// tool ("str_replace_based_edit_tool"): a `command` enum (create / str_replace
// / insert) with matching parameter names, so it lands in the model's training
// distribution. Its `view` command is split out into a separate read-only
// `view` tool because the user grants permission per tool: if view and edit
// shared a tool, allowing the model to read files would also allow it to
// modify them. Deletion is likewise its own `delete_file` tool, so permission
// to edit doesn't imply permission to delete. Search and repo-structure
// helpers with no text-editor analog are registered as separate auxiliary
// tools. All ops run against the
// FileSystemDirectoryHandle in file_ops, which is resolved lazily on each call
// (see registerTools). html_to_pdf and pdf_to_text also need the browser, to
// print and to read PDFs, which is passed in (see pdf.ts).

import * as ops from './file_ops'
import type { ExtractPdfText, PrintFileToPdf } from './pdf'

interface ModelContextTool {
  name: string
  description: string
  inputSchema?: object
  execute: (input: Record<string, unknown>) => Promise<unknown>
}
interface ModelContext {
  registerTool(tool: ModelContextTool): Promise<void>
}
declare global {
  interface Document {
    modelContext?: ModelContext
  }
}

function schema(
  properties: Record<string, object>,
  required?: string[],
): object {
  return { type: 'object', properties, required: required ?? [] }
}
const str = (description: string) => ({ type: 'string', description })
const int = (description: string) => ({ type: 'integer', description })
const strEnum = (values: string[], description: string) => ({
  type: 'string',
  enum: values,
  description,
})
const bool = (description: string) => ({ type: 'boolean', description })
const intArray = (description: string) => ({
  type: 'array',
  description,
  items: { type: 'integer' },
})

function asString(v: unknown): string {
  return typeof v === 'string' ? v : ''
}
function asInt(v: unknown, fallback: number): number {
  return typeof v === 'number' ? v : fallback
}

// Files html_to_pdf converts. Anything else the viewer could display, such as
// text or images, is left to other tools.
const kHtmlExtension = /\.(html?|xhtml)$/i

// Converts the workspace HTML file at |path| to a PDF at |outputPath| (by
// default |path| with a .pdf extension).
async function htmlToPdf(
  root: FileSystemDirectoryHandle,
  printFileToPdf: PrintFileToPdf,
  path: string,
  outputPath: string,
  landscape: boolean,
): Promise<string> {
  const source = ops.normalizePath(path)
  if (!kHtmlExtension.test(source)) {
    throw new Error(
      `html_to_pdf converts .html, .htm and .xhtml files, not ${path}`,
    )
  }
  const output = ops.normalizePath(
    outputPath || source.replace(kHtmlExtension, '.pdf'),
  )
  if (!/\.pdf$/i.test(output)) {
    throw new Error(`output_path must end in .pdf: ${outputPath}`)
  }
  // Checked first: the viewer would otherwise render, and so print, its "not
  // found" response.
  await ops.readFile(root, source)
  const pdf = await printFileToPdf(source, { landscape })
  return `${await ops.writeBinaryFile(root, output, pdf)} from ${source}`
}

// Returns the text of the workspace PDF at |path|.
async function pdfToText(
  root: FileSystemDirectoryHandle,
  extractPdfText: ExtractPdfText,
  path: string,
): Promise<string> {
  const source = ops.normalizePath(path)
  const pdf = new Uint8Array(
    await (await ops.readFile(root, source)).arrayBuffer(),
  )
  let text: string
  try {
    // Rejects with the browser's error message if it couldn't.
    text = await extractPdfText(pdf)
  } catch (error) {
    throw new Error(`could not extract the text of ${source}: ${error}`)
  }
  return text || `(${source} has no text)`
}

export interface ToolOptions {
  // Prints a workspace file to PDF. html_to_pdf is only registered when this
  // is provided.
  printFileToPdf?: PrintFileToPdf
  // Extracts the text of a PDF. pdf_to_text is only registered when this is
  // provided.
  extractPdfText?: ExtractPdfText
}

// |getRoot| is called each time a tool runs, rather than once up front, so the
// tools can be registered before the workspace has a folder and the folder can
// be chosen the first time one is actually needed.
export async function registerTools(
  getRoot: () => Promise<FileSystemDirectoryHandle>,
  { printFileToPdf, extractPdfText }: ToolOptions = {},
): Promise<void> {
  const mc = document.modelContext
  if (!mc) {
    console.error('[leo-workspace] document.modelContext is unavailable')
    return
  }

  // Registered all at once, rather than one after another, so every tool is
  // registered synchronously, before the page finishes loading: the browser
  // reads the page's tools once it has loaded (see
  // AssociatedContentManager::OnToolsAttachedChanged), and registerTool() only
  // resolves after a round trip to the browser.
  const registrations: Array<Promise<void>> = []
  const reg = (
    name: string,
    description: string,
    inputSchema: object,
    run: (
      root: FileSystemDirectoryHandle,
      input: Record<string, unknown>,
    ) => Promise<string>,
  ) =>
    registrations.push(
      mc.registerTool({
        name,
        description,
        inputSchema,
        execute: async (input) => {
          try {
            return await run(await getRoot(), input ?? {})
          } catch (e) {
            return `Error: ${e instanceof Error ? e.message : String(e)}`
          }
        },
      }),
    )

  // Read-only, and deliberately a separate tool from the editor below so that
  // permission to read the workspace doesn't also grant permission to write
  // it. Paths are relative to the workspace root and confined to it by the
  // File System Access API.
  reg(
    'view',
    'Show a workspace file with 1-indexed line numbers, or list a directory. '
      + 'Optionally pass view_range=[start, end] (end -1 = end of file) to show '
      + 'part of a file. This tool only reads; use str_replace_based_edit_tool '
      + 'to change files.',
    schema(
      {
        path: str('File or directory path relative to the workspace root.'),
        view_range: intArray(
          'For a file: optional [start, end] 1-indexed line range. Use end of '
            + '-1 to read through the end of the file.',
        ),
      },
      ['path'],
    ),
    async (root, i) => {
      const path = asString(i.path)
      return (await ops.isDirectory(root, path))
        ? ops.listDir(root, path, 2)
        : ops.viewFile(
            root,
            path,
            Array.isArray(i.view_range)
              ? (i.view_range as number[])
              : undefined,
          )
    },
  )

  // The text-editor tool, dispatched on `command`. Every command writes.
  reg(
    'str_replace_based_edit_tool',
    'Tool for creating and editing files in the workspace, modeled on '
      + "Anthropic's text editor tool. To read files or list directories, use "
      + 'the `view` tool instead. Commands:\n'
      + '- create: create a file with `file_text`, overwriting it if it exists. '
      + 'IMPORTANT: a large `file_text` gets truncated and rejected. For anything '
      + 'longer than a few lines, call create with an empty or very short '
      + '`file_text`, then add the rest with repeated append_file calls, one '
      + 'small chunk per call.\n'
      + '- str_replace: replace the unique occurrence of `old_str` with '
      + '`new_str`. `old_str` must match exactly once, including whitespace. '
      + 'Keep `new_str` small for the same reason.\n'
      + '- insert: insert `insert_text` after 1-indexed line `insert_line` (0 = '
      + 'start of file). Keep `insert_text` small.',
    schema(
      {
        command: strEnum(
          ['create', 'str_replace', 'insert'],
          'The edit command to run.',
        ),
        path: str('File path relative to the workspace root.'),
        file_text: str('For create: full contents of the file.'),
        old_str: str(
          'For str_replace: exact existing text to replace (must be unique).',
        ),
        new_str: str('For str_replace: replacement text.'),
        insert_line: int(
          'For insert: line number to insert after (0 = start of file).',
        ),
        insert_text: str('For insert: text to insert.'),
      },
      ['command', 'path'],
    ),
    async (root, i) => {
      const path = asString(i.path)
      switch (i.command) {
        case 'create':
          return ops.createFile(root, path, asString(i.file_text))
        case 'str_replace':
          return ops.strReplace(
            root,
            path,
            asString(i.old_str),
            asString(i.new_str),
          )
        case 'insert':
          return ops.insert(
            root,
            path,
            asInt(i.insert_line, 0),
            asString(i.insert_text),
          )
        case 'view':
          // Models trained on Anthropic's tool contract may still send this.
          // Never fall through to reading: this tool's permission grant is for
          // edits.
          throw new Error(
            'view is not a command of this tool; use the `view` tool instead',
          )
        default:
          throw new Error(`unknown command: ${String(i.command)}`)
      }
    },
  )

  // Auxiliary tools with no text-editor analog.
  reg(
    'grep',
    'Search file contents within the workspace for a regular expression.',
    schema(
      {
        pattern: str('Regular expression to search for.'),
        path: str(
          'Directory to search under, relative to the workspace root. Empty '
            + 'searches the whole workspace.',
        ),
        include: str(
          'Optional glob restricting which files are searched by their '
            + 'relative path, e.g. *.ts',
        ),
      },
      ['pattern'],
    ),
    (root, i) =>
      ops.grep(
        root,
        asString(i.path),
        asString(i.pattern),
        asString(i.include),
      ),
  )

  reg(
    'glob',
    'Find files in the workspace whose relative path matches a glob.',
    schema(
      {
        pattern: str('Glob to match file paths, e.g. **/*.ts'),
        path: str(
          'Directory to search under, relative to the workspace root. Empty '
            + 'searches the whole workspace.',
        ),
      },
      ['pattern'],
    ),
    (root, i) => ops.glob(root, asString(i.path), asString(i.pattern)),
  )

  reg(
    'append_file',
    'Append `content` to the end of a workspace file, creating it if needed. '
      + 'Use this to build a file across several calls: create an empty file, '
      + 'then append_file one small chunk at a time. Prefer this over a single '
      + 'large create, whose big `file_text` argument gets truncated and '
      + 'rejected.',
    schema(
      {
        path: str('File path relative to the workspace root.'),
        content: str('Text to append to the end of the file.'),
      },
      ['path', 'content'],
    ),
    (root, i) => ops.appendFile(root, asString(i.path), asString(i.content)),
  )

  // Deliberately a separate tool from the editor, as with `view`, so that
  // permission to edit files doesn't also grant permission to delete them.
  reg(
    'delete_file',
    'Delete a single file from the workspace. This cannot be undone. '
      + 'Directories cannot be deleted.',
    schema(
      {
        path: str('File path relative to the workspace root.'),
      },
      ['path'],
    ),
    (root, i) => ops.deleteFile(root, asString(i.path)),
  )

  if (printFileToPdf) {
    reg(
      'html_to_pdf',
      'Convert an HTML file in the workspace to a PDF file in the workspace. '
        + 'The browser renders the file as the workspace viewer displays it, '
        + 'so stylesheets, images and fonts it references by relative path '
        + 'from the workspace are used, and its scripts run. Control the page '
        + 'size, margins and page breaks with CSS @page rules and print media '
        + 'queries. Backgrounds are printed. Overwrites output_path if it '
        + 'exists.',
      schema(
        {
          path: str(
            'The .html, .htm or .xhtml file to convert, relative to the '
              + 'workspace root.',
          ),
          output_path: str(
            'Where to save the PDF, relative to the workspace root. Must end '
              + 'in .pdf. Defaults to `path` with a .pdf extension.',
          ),
          landscape: bool(
            'Print in landscape rather than portrait. Ignored for pages whose '
              + 'CSS @page rule sets a size.',
          ),
        },
        ['path'],
      ),
      (root, i) =>
        htmlToPdf(
          root,
          printFileToPdf,
          asString(i.path),
          asString(i.output_path),
          i.landscape === true,
        ),
    )
  }

  // Read-only, like `view`, which it is the PDF counterpart of.
  if (extractPdfText) {
    reg(
      'pdf_to_text',
      'Extract the text of a PDF file in the workspace. Returns the text of '
        + 'its pages in order, separated by newlines. Layout, images and '
        + 'formatting are not kept. Use `view` for files that are already text.',
      schema(
        {
          path: str('The PDF file to read, relative to the workspace root.'),
        },
        ['path'],
      ),
      (root, i) => pdfToText(root, extractPdfText, asString(i.path)),
    )
  }

  await Promise.all(registrations)
  console.log('[leo-workspace] registered WebMCP tools')
}
