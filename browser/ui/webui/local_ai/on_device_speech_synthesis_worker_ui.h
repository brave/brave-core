// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_LOCAL_AI_ON_DEVICE_SPEECH_SYNTHESIS_WORKER_UI_H_
#define BRAVE_BROWSER_UI_WEBUI_LOCAL_AI_ON_DEVICE_SPEECH_SYNTHESIS_WORKER_UI_H_

#include <memory>

#include "brave/components/local_ai/core/on_device_speech_synthesis_worker.mojom-forward.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"

namespace local_ai {

// Prototype. WebUI controller for the
// chrome-untrusted://on-device-speech-synthesis-worker/ page that runs
// PocketTTS with onnxruntime-web (ORT-Web), for --brave-tts-onnx-dir. A copy
// of the setup of the speech recognition worker. The page
// is cross-origin isolated (COOP/COEP) so ORT-Web's multi-threaded WASM
// backend (SharedArrayBuffer) can run; it is kept on its own origin so
// that isolation is contained to this worker.
//
// The ONNX model is delivered over mojo. The onnxruntime-web runtime
// distribution files are bundled into this page's pak (see
// components/local_ai/resources/tts_worker) and served under /ort-dist/.
class UntrustedOnDeviceSpeechSynthesisWorkerUI
    : public ui::MojoWebUIController {
 public:
  explicit UntrustedOnDeviceSpeechSynthesisWorkerUI(content::WebUI* web_ui);
  UntrustedOnDeviceSpeechSynthesisWorkerUI(
      const UntrustedOnDeviceSpeechSynthesisWorkerUI&) = delete;
  UntrustedOnDeviceSpeechSynthesisWorkerUI& operator=(
      const UntrustedOnDeviceSpeechSynthesisWorkerUI&) = delete;
  ~UntrustedOnDeviceSpeechSynthesisWorkerUI() override;

  void BindInterface(
      mojo::PendingReceiver<mojom::SpeechSynthesisWorkerHost> receiver);

 private:
  WEB_UI_CONTROLLER_TYPE_DECL();
};

// Registers the
// chrome-untrusted://on-device-speech-synthesis-worker/ URL and
// creates UntrustedOnDeviceSpeechSynthesisWorkerUI instances for it.
class UntrustedOnDeviceSpeechSynthesisWorkerUIConfig
    : public content::WebUIConfig {
 public:
  UntrustedOnDeviceSpeechSynthesisWorkerUIConfig();
  ~UntrustedOnDeviceSpeechSynthesisWorkerUIConfig() override = default;

  // content::WebUIConfig:
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
  std::unique_ptr<content::WebUIController> CreateWebUIController(
      content::WebUI* web_ui,
      const GURL& url) override;
};

}  // namespace local_ai

#endif  // BRAVE_BROWSER_UI_WEBUI_LOCAL_AI_ON_DEVICE_SPEECH_SYNTHESIS_WORKER_UI_H_
