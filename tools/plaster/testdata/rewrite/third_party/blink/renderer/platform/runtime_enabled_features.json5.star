# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Declare the brave_base_feature_overridden parameter.
#
# `set_blink_runtime_enabled_feature_state` marks the entries it
# overrides with it, and features_generated.cc.tmpl generates them with
# BASE_OVERRIDDEN_FEATURE.
re.match(re.pattern("    copied_from_base_feature_if: \\{\n      valid_type: \"str\",\n      valid_values: \\[\"enabled_or_overridden\", \"overridden\"\\],\n      default: \"enabled_or_overridden\",\n    \\},"), replace = "    copied_from_base_feature_if: {\n      valid_type: \"str\",\n      valid_values: [\"enabled_or_overridden\", \"overridden\"],\n      default: \"enabled_or_overridden\",\n    },\n\n    // Brave: the base::Feature has a default state Brave overrides at\n    // compile time, so it is reported as overridden and its state is\n    // always copied into the flag.\n    brave_base_feature_overridden: {\n      default: false,\n      value_type: \"bool\",\n    },")

# Declare the Brave-only IsInTorContext runtime flag.
json5.list("data", append = """{
  name: "BraveIsInTorContext",
  public: true,
  base_feature: "none",
}""")

# Generate no base::Feature for FileSystemAccessAPIExperimental.
re.match(re.pattern("^( *)(name: \"FileSystemAccessAPIExperimental\",)", multiline = True), replace = "${1}${2}\n${1}base_feature: \"none\",")

# Generate no base::Feature for FileSystemAccessLocal.
re.match(re.pattern("^( *)(name: \"FileSystemAccessLocal\",)", multiline = True), replace = "${1}${2}\n${1}base_feature: \"none\",")

# Ship the Decision Model API's base feature disabled.
json5.entry("AIDecisionModelAPI", set_runtime_feature_state = json5.DISABLED)

# Ship the Decision Model API's base feature for workers disabled.
json5.entry("AIDecisionModelAPIForWorkers", set_runtime_feature_state = json5.DISABLED)

# Ship the Embeddings API's base feature disabled.
json5.entry("AIEmbeddingsAPI", set_runtime_feature_state = json5.DISABLED)

# Ship the Prompt API's base feature disabled.
json5.entry("AIPromptAPI", set_runtime_feature_state = json5.DISABLED)

# Ship the Prompt API's multimodal input base feature disabled.
json5.entry("AIPromptAPIMultimodalInput", set_runtime_feature_state = json5.DISABLED)

# Ship the Proofreader API's base feature disabled.
json5.entry("AIProofreadingAPI", set_runtime_feature_state = json5.DISABLED)

# Ship the Rewriter API's base feature disabled.
json5.entry("AIRewriterAPI", set_runtime_feature_state = json5.DISABLED)

# Ship the Summarizer API's base feature disabled.
json5.entry("AISummarizationAPI", set_runtime_feature_state = json5.DISABLED)

# Ship the Writer API's base feature disabled.
json5.entry("AIWriterAPI", set_runtime_feature_state = json5.DISABLED)

# Ship approximate geolocation's accuracy mode enabled.
#
# The flag also needs ApproximateGeolocationPermission, which the browser
# process sets.
json5.entry("ApproximateGeolocationPermissionAccuracyMode", set_runtime_feature_state = json5.ENABLED)

# Ship the Controlled Frame tag disabled.
json5.entry("ControlledFrame", set_runtime_feature_state = json5.DISABLED)

# Ship extension content script tagging disabled.
json5.entry("ExtensionScriptTagging", set_runtime_feature_state = json5.DISABLED)

# Give FencedFrames a backing base::Feature.
#
# Ship the fenced frames API disabled.
json5.entry(
    "FencedFrames",
    set = {"base_feature": '"FencedFramesRuntime"'},
    set_runtime_feature_state = json5.DISABLED,
)

# Ship the <install> element disabled.
json5.entry("InstallElement", set_runtime_feature_state = json5.DISABLED)

# Ship the Language Detection API's base feature disabled.
json5.entry("LanguageDetectionAPI", set_runtime_feature_state = json5.DISABLED)

# Ship prerendering disabled.
json5.entry("Prerender2", set_runtime_feature_state = json5.DISABLED)

# Ship the JS Self-Profiling API's base feature disabled.
json5.entry("ProfilerAPI", set_runtime_feature_state = json5.DISABLED)

# Pin the reduced user-agent minor version on.
#
# This is what upstream ships today, so it changes nothing on its own.
# It is stated anyway to keep the reduced minor version from sliding
# back should upstream move the flag off `stable`.
json5.entry("ReduceUserAgentMinorVersion", set_runtime_feature_state = json5.ENABLED)

# Ship the Translation API's base feature disabled.
json5.entry("TranslationAPI", set_runtime_feature_state = json5.DISABLED)

# Ship the user media element base feature disabled.
json5.entry("UserMediaElement", set_runtime_feature_state = json5.DISABLED)

# Ship the Web Install API (navigator.install()) disabled.
json5.entry("WebAppInstallation", set_runtime_feature_state = json5.DISABLED)

# Ship the WebMCP API base feature enabled.
#
# Ship the WebMCP runtime flag stable.
json5.entry(
    "WebMCP",
    set = {"status": '"stable"'},
    set_runtime_feature_state = json5.ENABLED,
)
