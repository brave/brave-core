// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// An in-memory fake of the slice of the File System Access API that the Leo
// workspace file tools use. jsdom does not implement the API at all, so the
// tests need a stand-in.
//
// The fake deliberately reproduces the parts of the spec the production code
// relies on for path confinement:
// - getFileHandle()/getDirectoryHandle() take a *single* path component and
//   reject '', '.', '..' and anything containing a path separator, so a
//   relative path can never traverse above the root handle.
// - a missing entry throws unless `create` is passed, and asking for the wrong
//   kind of entry throws.
// - createWritable() truncates: the file ends up with exactly what was written.
// - removeEntry() throws for a missing entry, and for a non-empty directory
//   unless `recursive` is passed.
//
// Entries are iterated in insertion order (the real API makes no ordering
// guarantee), which lets tests distinguish code that sorts from code that
// doesn't.

// Thrown for an invalid single path component, matching the spec's TypeError.
function validateName(name: string) {
  if (name === '' || name === '.' || name === '..') {
    throw new TypeError(`Name is not allowed: ${name}`)
  }
  if (name.includes('/') || name.includes('\\')) {
    throw new TypeError(`Name contains a path separator: ${name}`)
  }
}

// What a fake file holds: text, or bytes once something binary is written.
export type FakeFileContents = string | Uint8Array

function toBytes(contents: FakeFileContents): Uint8Array {
  return typeof contents === 'string'
    ? new TextEncoder().encode(contents)
    : contents
}

class FakeFileHandle {
  readonly kind = 'file'

  // `contents` is public so tests and the directory walker can read it without
  // going through the async API.
  constructor(
    readonly name: string,
    public contents: FakeFileContents,
  ) {}

  // Stands in for the File the real API returns; it can't be a real File because
  // jsdom's Blob implements neither text() nor stream(). `size` and arrayBuffer()
  // are in bytes, as in the browser.
  async getFile() {
    const bytes = toBytes(this.contents)
    return {
      name: this.name,
      size: bytes.byteLength,
      type: '',
      text: async () =>
        typeof this.contents === 'string'
          ? this.contents
          : new TextDecoder().decode(this.contents),
      arrayBuffer: async () => bytes.slice().buffer,
    }
  }

  async createWritable() {
    // Matches the default { keepExistingData: false }: the file is truncated
    // and ends up with whatever was written before close(). Text stays text
    // unless bytes are written.
    const chunks: FakeFileContents[] = []
    return {
      write: async (data: FakeFileContents) => {
        chunks.push(typeof data === 'string' ? data : data.slice())
      },
      close: async () => {
        if (chunks.every((c) => typeof c === 'string')) {
          this.contents = chunks.join('')
          return
        }
        const parts = chunks.map(toBytes)
        const bytes = new Uint8Array(
          parts.reduce((n, p) => n + p.byteLength, 0),
        )
        let offset = 0
        for (const part of parts) {
          bytes.set(part, offset)
          offset += part.byteLength
        }
        this.contents = bytes
      },
    }
  }
}

class FakeDirectoryHandle {
  readonly kind = 'directory'
  readonly children = new Map<string, FakeDirectoryHandle | FakeFileHandle>()

  constructor(readonly name: string) {}

  async getDirectoryHandle(name: string, options?: { create?: boolean }) {
    validateName(name)
    const existing = this.children.get(name)
    if (existing) {
      if (existing.kind !== 'directory') {
        throw new Error(`TypeMismatchError: ${name} is a file`)
      }
      return existing
    }
    if (!options?.create) {
      throw new Error(`NotFoundError: ${name}`)
    }
    const dir = new FakeDirectoryHandle(name)
    this.children.set(name, dir)
    return dir
  }

  async getFileHandle(name: string, options?: { create?: boolean }) {
    validateName(name)
    const existing = this.children.get(name)
    if (existing) {
      if (existing.kind !== 'file') {
        throw new Error(`TypeMismatchError: ${name} is a directory`)
      }
      return existing
    }
    if (!options?.create) {
      throw new Error(`NotFoundError: ${name}`)
    }
    const file = new FakeFileHandle(name, '')
    this.children.set(name, file)
    return file
  }

  async removeEntry(name: string, options?: { recursive?: boolean }) {
    validateName(name)
    const existing = this.children.get(name)
    if (!existing) {
      throw new Error(`NotFoundError: ${name}`)
    }
    if (
      existing.kind === 'directory'
      && existing.children.size > 0
      && !options?.recursive
    ) {
      throw new Error(`InvalidModificationError: ${name} is not empty`)
    }
    this.children.delete(name)
  }

  async *entries(): AsyncGenerator<
    [string, FakeDirectoryHandle | FakeFileHandle]
  > {
    // Snapshot so that mutating the directory mid-iteration can't break tests.
    for (const entry of [...this.children.entries()]) {
      yield entry
    }
  }
}

/**
 * Builds a fake workspace root. Keys of `layout` are '/'-separated paths
 * relative to the root; intermediate directories are created automatically. A
 * key ending in '/' creates an empty directory instead of a file. Insertion
 * order is preserved when the directory is iterated.
 */
export function createFakeWorkspace(
  layout: Record<string, FakeFileContents> = {},
  name = 'workspace',
): FileSystemDirectoryHandle {
  const root = new FakeDirectoryHandle(name)
  for (const [path, contents] of Object.entries(layout)) {
    const isDir = path.endsWith('/')
    const parts = path.split('/').filter((p) => p !== '')
    let dir = root
    const leaf = isDir ? undefined : parts.pop()
    for (const part of parts) {
      validateName(part)
      let child = dir.children.get(part)
      if (!child) {
        child = new FakeDirectoryHandle(part)
        dir.children.set(part, child)
      }
      if (child.kind !== 'directory') {
        throw new Error(`cannot create ${path}: ${part} is a file`)
      }
      dir = child
    }
    if (leaf !== undefined) {
      validateName(leaf)
      dir.children.set(leaf, new FakeFileHandle(leaf, contents))
    }
  }
  return root as unknown as FileSystemDirectoryHandle
}

/**
 * Makes reading `path` fail, standing in for a file the picked folder lists but
 * the renderer cannot read (e.g. a permission or I/O error). The file still
 * shows up in directory listings.
 */
export function makeFileUnreadable(
  root: FileSystemDirectoryHandle,
  path: string,
) {
  const parts = path.split('/').filter((p) => p !== '')
  const name = parts.pop()
  let dir = root as unknown as FakeDirectoryHandle
  for (const part of parts) {
    const child = dir.children.get(part)
    if (child?.kind !== 'directory') {
      throw new Error(`no such directory: ${part} in ${path}`)
    }
    dir = child
  }
  const file = name === undefined ? undefined : dir.children.get(name)
  if (file?.kind !== 'file') {
    throw new Error(`no such file: ${path}`)
  }
  file.getFile = async () => {
    throw new Error(`NotAllowedError: ${path}`)
  }
}

/**
 * Flattens a fake workspace to a { path: contents } map of every file, so tests
 * can assert on the whole tree after a mutating operation. Directories are not
 * included. A file that had bytes written to it maps to a Uint8Array.
 */
export function snapshotFakeWorkspace(
  root: FileSystemDirectoryHandle,
): Record<string, FakeFileContents> {
  const files: Record<string, FakeFileContents> = {}
  const walk = (dir: FakeDirectoryHandle, prefix: string) => {
    for (const [name, child] of dir.children) {
      const path = prefix ? `${prefix}/${name}` : name
      if (child.kind === 'directory') {
        walk(child, path)
      } else {
        files[path] = child.contents
      }
    }
  }
  walk(root as unknown as FakeDirectoryHandle, '')
  return files
}
