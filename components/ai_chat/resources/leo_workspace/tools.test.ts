// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import {
  createFakeWorkspace,
  FakeFileContents,
  snapshotFakeWorkspace,
} from './test_file_system'
import { registerTools, ToolOptions } from './tools'

// PDF.js is only published as ES modules, which use `import.meta`, so the
// CommonJS-based test runner can't load them. Node.js itself can, so the tests
// use the real library through Node's own require() instead of the runner's.
jest.mock('pdfjs-dist', () =>
  process.getBuiltinModule('node:module').createRequire(__filename)(
    'pdfjs-dist',
  ),
)

// The page parses PDFs in a dedicated worker, which jsdom doesn't have. Node
// runs PDF.js's worker code on this thread instead, as its "fake worker".
// |mockWorkerFailure|, if set, is how the worker fails.
let mockWorkerFailure: Error | undefined
jest.mock('./pdf_worker', () => ({
  startPdfWorker: () => {
    const { PDFWorker } = jest.requireMock('pdfjs-dist')
    const pdfWorker = new PDFWorker()
    return {
      pdfWorker,
      failed: mockWorkerFailure
        ? Promise.reject(mockWorkerFailure)
        : new Promise(() => {}),
      destroy: () => pdfWorker.destroy(),
    }
  },
}))

// The tool shape registered with document.modelContext. Mirrors the internal
// ModelContextTool interface in tools.ts, which isn't exported.
interface RegisteredTool {
  name: string
  description: string
  inputSchema?: {
    type: string
    properties: Record<string, { type: string; enum?: string[] }>
    required: string[]
  }
  execute: (input: Record<string, unknown>) => Promise<unknown>
}

let registered: Map<string, RegisteredTool>
let registerTool: jest.Mock<Promise<void>, [RegisteredTool]>

function setModelContext(value: unknown) {
  Object.defineProperty(document, 'modelContext', {
    configurable: true,
    writable: true,
    value,
  })
}

/** Registers the tools against a fresh fake workspace and returns the root. */
async function setUpWorkspace(
  layout: Record<string, FakeFileContents> = {},
  options: ToolOptions = {},
) {
  const root = createFakeWorkspace(layout)
  await registerTools(async () => root, options)
  return root
}

/** Runs a registered tool and returns its result as a string. */
async function run(name: string, input: Record<string, unknown> = {}) {
  const tool = registered.get(name)
  if (!tool) {
    throw new Error(`tool not registered: ${name}`)
  }
  return String(await tool.execute(input))
}

const kViewTool = 'view'
const kEditTool = 'str_replace_based_edit_tool'

beforeEach(() => {
  registered = new Map()
  registerTool = jest.fn(async (tool: RegisteredTool) => {
    registered.set(tool.name, tool)
  })
  setModelContext({ registerTool })
  // tools.ts logs on success and on a missing modelContext; keep the output
  // clean and let the tests assert on it.
  jest.spyOn(console, 'log').mockImplementation(() => {})
  jest.spyOn(console, 'error').mockImplementation(() => {})
})

afterEach(() => {
  delete document.modelContext
})

describe('registerTools', () => {
  it('registers the expected tools', async () => {
    await setUpWorkspace()
    expect([...registered.keys()]).toEqual([
      kViewTool,
      kEditTool,
      'grep',
      'glob',
      'append_file',
      'delete_file',
      'pdf_to_text',
    ])
  })

  it('registers html_to_pdf only when it can print', async () => {
    await setUpWorkspace({}, { printFileToPdf: jest.fn() })
    expect([...registered.keys()]).toEqual([
      kViewTool,
      kEditTool,
      'grep',
      'glob',
      'append_file',
      'delete_file',
      'pdf_to_text',
      'html_to_pdf',
    ])
  })

  it('gives every tool a description and an object input schema', async () => {
    await setUpWorkspace({}, { printFileToPdf: jest.fn() })
    expect(registered.size).toBe(8)
    for (const tool of registered.values()) {
      expect(tool.description).toBeTruthy()
      expect(tool.inputSchema?.type).toBe('object')
    }
  })

  it('declares the text editor commands and required arguments', async () => {
    await setUpWorkspace()
    const schema = registered.get(kEditTool)!.inputSchema!
    // These names are Anthropic's text editor tool contract, so the model has
    // seen them in training. Changing them is not a refactor. `view` is
    // deliberately absent: it is its own tool so that permission to read
    // doesn't imply permission to write.
    expect(schema.properties.command.enum).toEqual([
      'create',
      'str_replace',
      'insert',
    ])
    expect(schema.required).toEqual(['command', 'path'])
    expect(Object.keys(schema.properties)).toEqual([
      'command',
      'path',
      'file_text',
      'old_str',
      'new_str',
      'insert_line',
      'insert_text',
    ])
  })

  it('declares the view tool arguments', async () => {
    await setUpWorkspace()
    const schema = registered.get(kViewTool)!.inputSchema!
    expect(schema.required).toEqual(['path'])
    expect(Object.keys(schema.properties)).toEqual(['path', 'view_range'])
  })

  it('requires only a pattern for the search tools', async () => {
    await setUpWorkspace()
    expect(registered.get('grep')!.inputSchema!.required).toEqual(['pattern'])
    expect(registered.get('glob')!.inputSchema!.required).toEqual(['pattern'])
    expect(registered.get('append_file')!.inputSchema!.required).toEqual([
      'path',
      'content',
    ])
    expect(registered.get('delete_file')!.inputSchema!.required).toEqual([
      'path',
    ])
  })

  it('registers every tool without waiting for earlier registrations', () => {
    // The browser reads the page's tools once it has loaded, so they must all
    // be registered synchronously rather than one round trip at a time.
    registerTool.mockImplementation((tool: RegisteredTool) => {
      registered.set(tool.name, tool)
      return new Promise(() => {})
    })
    void registerTools(async () => createFakeWorkspace())
    expect([...registered.keys()]).toEqual([
      kViewTool,
      kEditTool,
      'grep',
      'glob',
      'append_file',
      'delete_file',
      'pdf_to_text',
    ])
  })

  it('resolves the root each time a tool runs, not at registration', async () => {
    const root = createFakeWorkspace({ 'a.txt': 'x' })
    const getRoot = jest.fn(async () => root)
    await registerTools(getRoot)
    expect(getRoot).not.toHaveBeenCalled()
    await run('glob', { pattern: '*' })
    await run('glob', { pattern: '*' })
    expect(getRoot).toHaveBeenCalledTimes(2)
  })

  it('reports a root that cannot be resolved as a tool error', async () => {
    await registerTools(async () => {
      throw new Error('no folder')
    })
    expect(await run('glob', { pattern: '*' })).toBe('Error: no folder')
  })

  it('does nothing but log when WebMCP is unavailable', async () => {
    setModelContext(undefined)
    await expect(
      registerTools(async () => createFakeWorkspace()),
    ).resolves.toBeUndefined()
    expect(console.error).toHaveBeenCalledWith(
      expect.stringContaining('document.modelContext is unavailable'),
    )
    expect(registerTool).not.toHaveBeenCalled()
  })
})

describe('view tool', () => {
  it('views a file with 1-indexed line numbers', async () => {
    await setUpWorkspace({ 'a.txt': 'one\ntwo' })
    expect(await run(kViewTool, { path: 'a.txt' })).toBe('1\tone\n2\ttwo')
  })

  it('passes view_range through to the file view', async () => {
    await setUpWorkspace({ 'a.txt': 'one\ntwo\nthree' })
    expect(
      await run(kViewTool, {
        path: 'a.txt',
        view_range: [2, -1],
      }),
    ).toBe('2\ttwo\n3\tthree')
  })

  it('ignores a view_range that is not an array', async () => {
    await setUpWorkspace({ 'a.txt': 'one\ntwo' })
    expect(
      await run(kViewTool, {
        path: 'a.txt',
        view_range: '2',
      }),
    ).toBe('1\tone\n2\ttwo')
  })

  it('lists a directory when the path is a directory', async () => {
    await setUpWorkspace({ 'src/a.ts': '', 'src/b.ts': '' })
    expect(await run(kViewTool, { path: 'src' })).toBe('src/a.ts\nsrc/b.ts')
  })

  it('lists the workspace root for an empty path', async () => {
    await setUpWorkspace({ 'a.txt': '' })
    expect(await run(kViewTool, { path: '' })).toBe('a.txt')
  })

  it('ignores edit arguments and never writes', async () => {
    const root = await setUpWorkspace({ 'a.txt': 'one' })
    expect(
      await run(kViewTool, {
        command: 'create',
        path: 'a.txt',
        file_text: 'overwritten',
      }),
    ).toBe('1\tone')
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'one' })
  })
})

describe('str_replace_based_edit_tool', () => {
  it('refuses the view command and points at the view tool', async () => {
    await setUpWorkspace({ 'a.txt': 'one' })
    expect(await run(kEditTool, { command: 'view', path: 'a.txt' })).toBe(
      'Error: view is not a command of this tool; use the `view` tool instead',
    )
  })

  it('creates a file', async () => {
    const root = await setUpWorkspace()
    expect(
      await run(kEditTool, {
        command: 'create',
        path: 'src/a.ts',
        file_text: 'hello',
      }),
    ).toBe('Created src/a.ts (5 bytes)')
    expect(snapshotFakeWorkspace(root)).toEqual({ 'src/a.ts': 'hello' })
  })

  it('creates an empty file when file_text is missing', async () => {
    const root = await setUpWorkspace()
    expect(await run(kEditTool, { command: 'create', path: 'a.txt' })).toBe(
      'Created a.txt (0 bytes)',
    )
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': '' })
  })

  it('replaces text', async () => {
    const root = await setUpWorkspace({ 'a.txt': 'one\ntwo' })
    expect(
      await run(kEditTool, {
        command: 'str_replace',
        path: 'a.txt',
        old_str: 'two',
        new_str: 'three',
      }),
    ).toBe('Replaced text in a.txt')
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'one\nthree' })
  })

  it('inserts text after the given line', async () => {
    const root = await setUpWorkspace({ 'a.txt': 'one\nthree' })
    expect(
      await run(kEditTool, {
        command: 'insert',
        path: 'a.txt',
        insert_line: 1,
        insert_text: 'two',
      }),
    ).toBe('Inserted 1 line(s) into a.txt after line 1')
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'one\ntwo\nthree' })
  })

  it('inserts at the start when insert_line is missing', async () => {
    const root = await setUpWorkspace({ 'a.txt': 'two' })
    expect(
      await run(kEditTool, {
        command: 'insert',
        path: 'a.txt',
        insert_text: 'one',
      }),
    ).toBe('Inserted 1 line(s) into a.txt after line 0')
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'one\ntwo' })
  })

  it('inserts at the start when insert_line is not a number', async () => {
    // The model sometimes sends numbers as strings; those fall back to 0
    // rather than throwing.
    const root = await setUpWorkspace({ 'a.txt': 'two' })
    expect(
      await run(kEditTool, {
        command: 'insert',
        path: 'a.txt',
        insert_line: '1',
        insert_text: 'one',
      }),
    ).toBe('Inserted 1 line(s) into a.txt after line 0')
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'one\ntwo' })
  })
})

describe('grep tool', () => {
  it('searches the whole workspace by default', async () => {
    await setUpWorkspace({ 'a.txt': 'needle', 'sub/b.txt': 'needle' })
    const result = await run('grep', { pattern: 'needle' })
    expect(result.split('\n').sort()).toEqual([
      'a.txt:1: needle',
      'sub/b.txt:1: needle',
    ])
  })

  it('honours path and include', async () => {
    await setUpWorkspace({
      'a.txt': 'needle',
      'sub/b.txt': 'needle',
      'sub/c.ts': 'needle',
    })
    expect(await run('grep', { pattern: 'needle', path: 'sub' })).toContain(
      'sub/b.txt:1: needle',
    )
    expect(await run('grep', { pattern: 'needle', include: '*.ts' })).toBe(
      'sub/c.ts:1: needle',
    )
  })

  it('reports no matches', async () => {
    await setUpWorkspace({ 'a.txt': 'nothing' })
    expect(await run('grep', { pattern: 'needle' })).toBe('(no matches)')
  })
})

describe('glob tool', () => {
  it('matches paths under the workspace', async () => {
    await setUpWorkspace({ 'a.txt': '', 'sub/b.ts': '' })
    expect(await run('glob', { pattern: '**/*.ts' })).toBe('sub/b.ts')
  })

  it('honours path', async () => {
    await setUpWorkspace({ 'a.ts': '', 'sub/b.ts': '' })
    expect(await run('glob', { pattern: '*.ts', path: 'sub' })).toBe('sub/b.ts')
  })
})

describe('append_file tool', () => {
  it('appends to a file, creating it if needed', async () => {
    const root = await setUpWorkspace()
    expect(await run('append_file', { path: 'a.txt', content: 'one\n' })).toBe(
      'Appended 4 bytes to a.txt',
    )
    expect(await run('append_file', { path: 'a.txt', content: 'two\n' })).toBe(
      'Appended 4 bytes to a.txt',
    )
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'one\ntwo\n' })
  })
})

describe('delete_file tool', () => {
  it('deletes a file and leaves its siblings alone', async () => {
    const root = await setUpWorkspace({ 'a.txt': 'one', 'sub/b.txt': 'two' })
    expect(await run('delete_file', { path: 'sub/b.txt' })).toBe(
      'Deleted sub/b.txt',
    )
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'one' })
  })

  it('refuses to delete a directory', async () => {
    const root = await setUpWorkspace({ 'sub/b.txt': 'two' })
    expect(await run('delete_file', { path: 'sub' })).toMatch(/^Error: /)
    expect(snapshotFakeWorkspace(root)).toEqual({ 'sub/b.txt': 'two' })
  })
})

describe('html_to_pdf tool', () => {
  const kPdf = new Uint8Array([0x25, 0x50, 0x44, 0x46])
  let printFileToPdf: jest.Mock

  beforeEach(() => {
    printFileToPdf = jest.fn(async () => kPdf)
  })

  const setUp = (layout: Record<string, string>) =>
    setUpWorkspace(layout, { printFileToPdf })

  it('declares its arguments', async () => {
    await setUp({})
    const schema = registered.get('html_to_pdf')!.inputSchema!
    expect(schema.required).toEqual(['path'])
    expect(Object.keys(schema.properties)).toEqual([
      'path',
      'output_path',
      'landscape',
    ])
  })

  it('saves the PDF next to the HTML file by default', async () => {
    const root = await setUp({ 'docs/page.html': '<p>hi</p>' })
    expect(await run('html_to_pdf', { path: 'docs/page.html' })).toBe(
      'Created docs/page.pdf (4 bytes) from docs/page.html',
    )
    expect(printFileToPdf).toHaveBeenCalledWith('docs/page.html', {
      landscape: false,
    })
    expect(snapshotFakeWorkspace(root)).toEqual({
      'docs/page.html': '<p>hi</p>',
      'docs/page.pdf': kPdf,
    })
  })

  it('honours output_path and landscape', async () => {
    const root = await setUp({ 'page.HTM': '', 'out/old.pdf': 'old' })
    expect(
      await run('html_to_pdf', {
        path: './page.HTM',
        output_path: 'out/old.pdf',
        landscape: true,
      }),
    ).toBe('Overwrote out/old.pdf (4 bytes) from page.HTM')
    // The viewer is given the normalized path.
    expect(printFileToPdf).toHaveBeenCalledWith('page.HTM', {
      landscape: true,
    })
    expect(snapshotFakeWorkspace(root)['out/old.pdf']).toEqual(kPdf)
  })

  it('only takes landscape as a boolean', async () => {
    await setUp({ 'a.html': '' })
    await run('html_to_pdf', { path: 'a.html', landscape: 'true' })
    expect(printFileToPdf).toHaveBeenCalledWith('a.html', { landscape: false })
  })

  it('refuses files that are not HTML', async () => {
    const root = await setUp({ 'a.md': '# hi' })
    expect(await run('html_to_pdf', { path: 'a.md' })).toBe(
      'Error: html_to_pdf converts .html, .htm and .xhtml files, not a.md',
    )
    expect(printFileToPdf).not.toHaveBeenCalled()
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.md': '# hi' })
  })

  it('refuses an output_path that is not a PDF', async () => {
    await setUp({ 'a.html': '' })
    expect(
      await run('html_to_pdf', { path: 'a.html', output_path: 'a.html' }),
    ).toBe('Error: output_path must end in .pdf: a.html')
    expect(printFileToPdf).not.toHaveBeenCalled()
  })

  it('does not print a file that does not exist', async () => {
    const root = await setUp({})
    expect(await run('html_to_pdf', { path: 'missing.html' })).toMatch(
      /^Error: /,
    )
    expect(printFileToPdf).not.toHaveBeenCalled()
    expect(snapshotFakeWorkspace(root)).toEqual({})
  })

  it('refuses paths outside the workspace', async () => {
    await setUp({ 'a.html': '' })
    expect(await run('html_to_pdf', { path: '../a.html' })).toMatch(
      /^Error: path escapes the workspace root/,
    )
    expect(
      await run('html_to_pdf', { path: 'a.html', output_path: '../a.pdf' }),
    ).toMatch(/^Error: path escapes the workspace root/)
    expect(printFileToPdf).not.toHaveBeenCalled()
  })

  it('reports a failure to print and writes nothing', async () => {
    printFileToPdf.mockRejectedValue(new Error('could not print a.html'))
    const root = await setUp({ 'a.html': '' })
    expect(await run('html_to_pdf', { path: 'a.html' })).toBe(
      'Error: could not print a.html',
    )
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.html': '' })
  })
})

describe('pdf_to_text tool', () => {
  // Real PDFs, read by the real library.
  const kPdf = new Uint8Array(
    readFileSync(join(__dirname, '../../../../test/data/leo/dummy.pdf')),
  )
  const kEmptyPdf = new Uint8Array(
    readFileSync(join(__dirname, '../../../../test/data/leo/empty_pdf.pdf')),
  )
  // dummy.pdf's two pages.
  const kText =
    '--- Page 1 ---\nThis is the way\n\n--- Page 2 ---\nI have spoken\n'

  it('declares its arguments', async () => {
    await setUpWorkspace()
    const schema = registered.get('pdf_to_text')!.inputSchema!
    expect(schema.required).toEqual(['path'])
    expect(Object.keys(schema.properties)).toEqual(['path', 'output_path'])
  })

  it('saves the text of the PDF next to it by default', async () => {
    const root = await setUpWorkspace({ 'docs/a.pdf': kPdf })
    expect(await run('pdf_to_text', { path: 'docs/a.pdf' })).toBe(
      `Created docs/a.txt (${kText.length} bytes) from docs/a.pdf`,
    )
    expect(snapshotFakeWorkspace(root)).toEqual({
      'docs/a.pdf': kPdf,
      'docs/a.txt': kText,
    })
  })

  it('honours output_path', async () => {
    const root = await setUpWorkspace({ 'A.PDF': kPdf, 'out/old.txt': 'old' })
    expect(
      await run('pdf_to_text', {
        path: './A.PDF',
        output_path: 'out/old.txt',
      }),
    ).toBe(`Overwrote out/old.txt (${kText.length} bytes) from A.PDF`)
    expect(snapshotFakeWorkspace(root)['out/old.txt']).toBe(kText)
  })

  it('refuses files that are not PDFs by name', async () => {
    const root = await setUpWorkspace({ 'a.txt': 'hi' })
    expect(await run('pdf_to_text', { path: 'a.txt' })).toBe(
      'Error: pdf_to_text converts .pdf files, not a.txt',
    )
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.txt': 'hi' })
  })

  it('refuses an output_path that is not a text file', async () => {
    const root = await setUpWorkspace({ 'a.pdf': kPdf })
    expect(
      await run('pdf_to_text', { path: 'a.pdf', output_path: 'a.md' }),
    ).toBe('Error: output_path must end in .txt: a.md')
    expect(Object.keys(snapshotFakeWorkspace(root))).toEqual(['a.pdf'])
  })

  it('reports a file that does not exist', async () => {
    const root = await setUpWorkspace()
    expect(await run('pdf_to_text', { path: 'missing.pdf' })).toMatch(
      /^Error: /,
    )
    expect(snapshotFakeWorkspace(root)).toEqual({})
  })

  it('refuses paths outside the workspace', async () => {
    const root = await setUpWorkspace({ 'a.pdf': kPdf })
    expect(await run('pdf_to_text', { path: '../a.pdf' })).toMatch(
      /^Error: path escapes the workspace root/,
    )
    expect(
      await run('pdf_to_text', { path: 'a.pdf', output_path: '../a.txt' }),
    ).toMatch(/^Error: path escapes the workspace root/)
    expect(snapshotFakeWorkspace(root)).toEqual({ 'a.pdf': kPdf })
  })

  it('reports a file that is not a PDF and writes nothing', async () => {
    const root = await setUpWorkspace({ 'fake.pdf': 'not a pdf' })
    expect(await run('pdf_to_text', { path: 'fake.pdf' })).toBe(
      'Error: not a readable PDF: Invalid PDF structure.',
    )
    expect(snapshotFakeWorkspace(root)).toEqual({ 'fake.pdf': 'not a pdf' })
  })

  it('writes nothing for a PDF with no text', async () => {
    const root = await setUpWorkspace({ 'empty.pdf': kEmptyPdf })
    expect(await run('pdf_to_text', { path: 'empty.pdf' })).toBe(
      'Error: empty.pdf has no text that could be extracted; scanned pages '
        + 'are not supported',
    )
    expect(Object.keys(snapshotFakeWorkspace(root))).toEqual(['empty.pdf'])
  })

  it('reports a worker that fails and writes nothing', async () => {
    mockWorkerFailure = new Error('the PDF reader failed: boom')
    try {
      const root = await setUpWorkspace({ 'a.pdf': kPdf })
      expect(await run('pdf_to_text', { path: 'a.pdf' })).toBe(
        'Error: the PDF reader failed: boom',
      )
      expect(snapshotFakeWorkspace(root)).toEqual({ 'a.pdf': kPdf })
    } finally {
      mockWorkerFailure = undefined
    }
  })
})

// A tool that throws would surface to the model as a failed tool call with no
// explanation, so every tool turns failures into a readable result instead.
describe('error handling', () => {
  it('returns the error message instead of rejecting', async () => {
    await setUpWorkspace({ 'a.txt': 'one' })
    expect(
      await run(kEditTool, {
        command: 'str_replace',
        path: 'a.txt',
        old_str: 'missing',
        new_str: 'x',
      }),
    ).toBe('Error: old_str was not found in the file')
  })

  it('reports an unknown command', async () => {
    await setUpWorkspace()
    expect(await run(kEditTool, { command: 'delete', path: 'a.txt' })).toBe(
      'Error: unknown command: delete',
    )
    expect(await run(kEditTool, { path: 'a.txt' })).toBe(
      'Error: unknown command: undefined',
    )
  })

  it('reports a path that escapes the workspace', async () => {
    await setUpWorkspace({ 'a.txt': 'one' })
    expect(await run(kViewTool, { path: '../a.txt' })).toMatch(
      /^Error: path escapes the workspace root/,
    )
    expect(
      await run('append_file', { path: '../a.txt', content: 'x' }),
    ).toMatch(/^Error: path escapes the workspace root/)
  })

  it('reports a missing file', async () => {
    await setUpWorkspace()
    expect(await run(kViewTool, { path: 'nope.txt' })).toMatch(/^Error: /)
  })

  it('reports an invalid regular expression', async () => {
    await setUpWorkspace({ 'a.txt': 'one' })
    expect(await run('grep', { pattern: '([' })).toMatch(/^Error: /)
  })

  it('tolerates being called with no arguments at all', async () => {
    await setUpWorkspace()
    const tool = registered.get(kEditTool)!
    await expect(
      tool.execute(undefined as unknown as Record<string, unknown>),
    ).resolves.toBe('Error: unknown command: undefined')
  })
})
