/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for Brave PSST script responses.
dictionary UserScriptTask {
  required DOMString uid;
  required DOMString url;
  required DOMString description;
};

dictionary UserScriptResult {
  required DOMString user_id;
  required DOMString site_name;
  required sequence<UserScriptTask> tasks;
  boolean initial_execution;
  boolean unexpected_step;
};

dictionary PolicyTask {
  required DOMString uid;
  required DOMString url;
  required DOMString description;
  DOMString error_description;
};

dictionary PsstData {
  required long progress;
  required sequence<PolicyTask> applied_tasks;
};

dictionary PolicyScriptResult {
  DOMString next_url;
  required PsstData psst;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface Psst {};

partial interface Browser {
  static attribute Psst psst;
};
