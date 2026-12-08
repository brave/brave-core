/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/speech/on_device_speech_synthesis_controller.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "brave/grit/brave_generated_resources.h"
#include "content/public/browser/audio_service.h"
#include "content/public/browser/service_process_host.h"
#include "content/public/browser/tts_controller.h"

namespace speech {

namespace {

// A new connection to the audio service, for one output stream of the
// speech synthesis service.
mojo::PendingRemote<media::mojom::AudioStreamFactory> BindAudioStreamFactory() {
  mojo::PendingRemote<media::mojom::AudioStreamFactory> factory;
  content::GetAudioServiceStreamFactoryBinder().Run(
      factory.InitWithNewPipeAndPassReceiver());
  return factory;
}

// The model folder (pocket-tts-brave-litert): one folder for each language
// with a manifest.json, and core/ with the shared decoder. When it is set,
// the Brave voices are on.
constexpr char kModelDirSwitch[] = "brave-tts-model-dir";
// XNNPACK threads. The default is 4.
constexpr char kThreadsSwitch[] = "brave-tts-threads";
// Threads of the streaming decoder, which runs in parallel with the LM. The
// default is the LM thread count. 0 decodes between the LM steps.
constexpr char kDecoderThreadsSwitch[] = "brave-tts-decoder-threads";
// Seconds with no utterance before the service stops. 0 keeps it.
constexpr char kIdleSecondsSwitch[] = "brave-tts-idle-seconds";
constexpr int kDefaultIdleSeconds = 60;

constexpr int kMaxStarts = 3;
constexpr uint32_t kDefaultThreads = 4;

constexpr char kManifest[] = "manifest.json";
// The language that loads when the service starts, if the folder has it.
constexpr char kPreloadLanguage[] = "en-US";

base::FilePath GetModelDir() {
  return base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
      kModelDirSwitch);
}

uint32_t GetThreads() {
  unsigned threads = 0;
  if (base::StringToUint(
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              kThreadsSwitch),
          &threads) &&
      threads > 0) {
    return threads;
  }
  return kDefaultThreads;
}

uint32_t GetDecoderThreads() {
  unsigned threads = 0;
  if (base::StringToUint(
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              kDecoderThreadsSwitch),
          &threads)) {
    return threads;
  }
  return GetThreads();
}

// "peter_yearsley" -> "Peter Yearsley".
std::string TitleCase(const std::string& id) {
  std::string name = id;
  bool word_start = true;
  for (char& c : name) {
    if (c == '_') {
      c = ' ';
      word_start = true;
    } else if (word_start) {
      c = base::ToUpperASCII(c);
      word_start = false;
    }
  }
  return name;
}

// A language folder with a manifest.json. Adds its voices to `voices`, the
// default voice first.
std::optional<OnDeviceSpeechSynthesisController::Language> ReadLanguage(
    const base::FilePath& dir,
    std::vector<local_ai::mojom::TtsVoicePtr>& voices) {
  std::string json;
  if (!base::ReadFileToString(dir.AppendASCII(kManifest), &json)) {
    return std::nullopt;
  }
  std::optional<base::DictValue> manifest =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const std::string* locale =
      manifest ? manifest->FindString("locale") : nullptr;
  const base::ListValue* voice_list =
      manifest ? manifest->FindList("voices") : nullptr;
  if (!locale || locale->empty() || !voice_list) {
    LOG(ERROR) << "OnDeviceSpeechSynthesis: invalid manifest in " << dir;
    return std::nullopt;
  }
  const std::string* display_name = manifest->FindString("display_name");

  OnDeviceSpeechSynthesisController::Language language;
  language.id = *locale;
  language.dir = dir;
  const std::string* decoder =
      manifest->FindStringByDottedPath("shared_files.streaming_decoder");
  // base::File does not open a path with "..", so resolve it.
  language.streaming_decoder =
      decoder ? base::MakeAbsoluteFilePath(dir.AppendASCII(*decoder))
              : base::FilePath();
  if (language.streaming_decoder.empty()) {
    LOG(ERROR) << "OnDeviceSpeechSynthesis: no shared decoder for " << dir;
    return std::nullopt;
  }
  language.text_rules = local_ai::mojom::PocketTtsTextRules::New();
  if (const base::DictValue* rules = manifest->FindDict("text_rules")) {
    auto& out = *language.text_rules;
    out.remove_semicolons =
        rules->FindBool("remove_semicolons").value_or(false);
    out.capitalize_first_letter =
        rules->FindBool("capitalize_first_letter").value_or(true);
    out.append_terminal_punctuation =
        rules->FindBool("append_terminal_punctuation").value_or(true);
    if (const base::DictValue* replace =
            rules->FindDict("replace_characters")) {
      for (const auto [from, to] : *replace) {
        if (to.is_string()) {
          out.replace_characters[from] = to.GetString();
        }
      }
    }
  }

  const size_t first = voices.size();
  for (const base::Value& item : *voice_list) {
    const base::DictValue* voice = item.GetIfDict();
    const std::string* id = voice ? voice->FindString("id") : nullptr;
    const std::string* file = voice ? voice->FindString("file") : nullptr;
    if (!id || !file) {
      continue;
    }
    const std::string* name = voice->FindString("name");
    language.voice_files.emplace_back(*id, dir.AppendASCII(*file));
    auto tts_voice = local_ai::mojom::TtsVoice::New(
        *locale + "/" + *id,
        (name ? *name : TitleCase(*id)) + " (" +
            (display_name ? *display_name : *locale) + ")",
        *locale);
    if (voice->FindBool("default").value_or(false)) {
      voices.insert(voices.begin() + first, std::move(tts_voice));
    } else {
      voices.push_back(std::move(tts_voice));
    }
  }
  if (language.voice_files.empty()) {
    LOG(ERROR) << "OnDeviceSpeechSynthesis: no voices in " << dir;
    return std::nullopt;
  }
  return language;
}

// Runs on a ThreadPool sequence that may block.
OnDeviceSpeechSynthesisController::Catalog ReadCatalog(
    const base::FilePath& dir) {
  OnDeviceSpeechSynthesisController::Catalog catalog;
  auto add =
      [&catalog](
          std::optional<OnDeviceSpeechSynthesisController::Language> language) {
        if (language) {
          catalog.languages.push_back(std::move(*language));
        }
      };
  std::vector<base::FilePath> folders;
  base::FileEnumerator subdirs(dir, /*recursive=*/false,
                               base::FileEnumerator::DIRECTORIES);
  for (base::FilePath path = subdirs.Next(); !path.empty();
       path = subdirs.Next()) {
    if (base::PathExists(path.AppendASCII(kManifest)) &&
        path.BaseName().value() != FILE_PATH_LITERAL("core")) {
      folders.push_back(path);
    }
  }
  if (folders.empty()) {
    LOG(ERROR) << "OnDeviceSpeechSynthesis: no language folder in " << dir;
  }
  std::sort(folders.begin(), folders.end());
  for (const base::FilePath& folder : folders) {
    add(ReadLanguage(folder, catalog.voices));
  }
  return catalog;
}

base::TimeDelta GetIdleTimeout() {
  int seconds = 0;
  if (base::StringToInt(
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              kIdleSecondsSwitch),
          &seconds) &&
      seconds >= 0) {
    return base::Seconds(seconds);
  }
  return base::Seconds(kDefaultIdleSeconds);
}

bool OpenFile(const base::FilePath& path, base::File& out) {
  out = base::File(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!out.IsValid()) {
    LOG(ERROR) << "OnDeviceSpeechSynthesis: cannot open " << path;
    return false;
  }
  return true;
}

// Runs on a ThreadPool sequence that may block.
local_ai::mojom::PocketTtsModelFilesPtr OpenModelFiles(
    const base::FilePath& dir,
    const base::FilePath& shared_decoder,
    const std::vector<std::pair<std::string, base::FilePath>>& voice_files,
    local_ai::mojom::PocketTtsTextRulesPtr text_rules) {
  auto files = local_ai::mojom::PocketTtsModelFiles::New();
  if (!OpenFile(dir.AppendASCII("pt_flowlm_int8.tflite"), files->flow_lm) ||
      !OpenFile(shared_decoder, files->streaming_decoder) ||
      !OpenFile(dir.AppendASCII("pt_embed_f16.bin"), files->token_embeddings) ||
      !OpenFile(dir.AppendASCII("pt_input_linear_f32.bin"),
                files->input_projection) ||
      !OpenFile(dir.AppendASCII("pt_bos_input_f32.bin"), files->bos_input) ||
      !OpenFile(dir.AppendASCII("pt_emb_std_f32.bin"), files->emb_std) ||
      !OpenFile(dir.AppendASCII("pt_emb_mean_f32.bin"), files->emb_mean) ||
      !OpenFile(dir.AppendASCII("tokenizer.model"), files->tokenizer)) {
    return nullptr;
  }
  for (const auto& [id, path] : voice_files) {
    auto voice = local_ai::mojom::PocketTtsVoiceFile::New();
    voice->voice_id = id;
    if (!OpenFile(path, voice->file)) {
      return nullptr;
    }
    files->voices.push_back(std::move(voice));
  }
  files->text_rules = std::move(text_rules);
  return files;
}

}  // namespace

OnDeviceSpeechSynthesisController::Language::Language() = default;
OnDeviceSpeechSynthesisController::Language::Language(Language&&) = default;
OnDeviceSpeechSynthesisController::Language&
OnDeviceSpeechSynthesisController::Language::operator=(Language&&) = default;
OnDeviceSpeechSynthesisController::Language::~Language() = default;

OnDeviceSpeechSynthesisController::Catalog::Catalog() = default;
OnDeviceSpeechSynthesisController::Catalog::Catalog(Catalog&&) = default;
OnDeviceSpeechSynthesisController::Catalog&
OnDeviceSpeechSynthesisController::Catalog::operator=(Catalog&&) = default;
OnDeviceSpeechSynthesisController::Catalog::~Catalog() = default;

OnDeviceSpeechSynthesisController::PendingRequest::PendingRequest() = default;
OnDeviceSpeechSynthesisController::PendingRequest::PendingRequest(
    PendingRequest&&) = default;
OnDeviceSpeechSynthesisController::PendingRequest&
OnDeviceSpeechSynthesisController::PendingRequest::operator=(PendingRequest&&) =
    default;
OnDeviceSpeechSynthesisController::PendingRequest::~PendingRequest() = default;

// static
OnDeviceSpeechSynthesisController* OnDeviceSpeechSynthesisController::Get() {
  static base::NoDestructor<OnDeviceSpeechSynthesisController> instance;
  return instance.get();
}

// static
bool OnDeviceSpeechSynthesisController::IsEnabled() {
  return !GetModelDir().empty();
}

OnDeviceSpeechSynthesisController::OnDeviceSpeechSynthesisController() =
    default;
OnDeviceSpeechSynthesisController::~OnDeviceSpeechSynthesisController() =
    default;

const OnDeviceSpeechSynthesisController::Language*
OnDeviceSpeechSynthesisController::FindLanguage(const std::string& id) const {
  for (const Language& language : languages_) {
    if (language.id == id) {
      return &language;
    }
  }
  return nullptr;
}

void OnDeviceSpeechSynthesisController::EnsureStarted() {
  if (!IsEnabled() || state_ != State::kIdle || start_count_ >= kMaxStarts) {
    return;
  }
  ++start_count_;
  state_ = State::kStarting;
  LaunchService();

  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadCatalog, GetModelDir()),
      base::BindOnce(&OnDeviceSpeechSynthesisController::OnCatalogRead,
                     weak_factory_.GetWeakPtr()));
}

void OnDeviceSpeechSynthesisController::LaunchService() {
  content::ServiceProcessHost::Launch<local_ai::mojom::SpeechSynthesisService>(
      service_.BindNewPipeAndPassReceiver(),
      content::ServiceProcessHost::Options()
          .WithDisplayName(IDS_ON_DEVICE_SPEECH_SYNTHESIS_TASK_MANAGER_TITLE)
          .Pass());
  // service_ is a member, so its handler cannot outlive `this`.
  service_.set_disconnect_handler(
      base::BindOnce(&OnDeviceSpeechSynthesisController::OnServiceDisconnected,
                     base::Unretained(this)));
  // The first audio output needs about 1 s, so open one now, while the model
  // loads.
  service_->KeepAudioOutputOpen(BindAudioStreamFactory());
}

void OnDeviceSpeechSynthesisController::SendToService(PendingRequest request) {
  idle_timer_.Stop();
  ++in_flight_;
  // Without a running stream, the audio device needs about 400 ms to start
  // the stream of the utterance. The service keeps a silent one open.
  service_->KeepAudioOutputOpen(BindAudioStreamFactory());
  // The reply is owned by service_, a member, so it cannot outlive `this`.
  service_->Synthesize(
      request.text, request.voice, request.volume, BindAudioStreamFactory(),
      std::move(request.playback), std::move(request.client),
      base::BindOnce(&OnDeviceSpeechSynthesisController::OnUtteranceDone,
                     base::Unretained(this)));
}

void OnDeviceSpeechSynthesisController::OnUtteranceDone() {
  --in_flight_;
  MaybeStartIdleTimer();
}

void OnDeviceSpeechSynthesisController::SetUtteranceActive(bool active) {
  utterance_active_ = active;
  if (active) {
    idle_timer_.Stop();
  } else {
    MaybeStartIdleTimer();
  }
}

void OnDeviceSpeechSynthesisController::MaybeStartIdleTimer() {
  const base::TimeDelta timeout = GetIdleTimeout();
  if (timeout.is_zero() || in_flight_ > 0 || utterance_active_ ||
      language_loading_ || !pending_requests_.empty() || !service_.is_bound()) {
    return;
  }
  idle_timer_.Start(
      FROM_HERE, timeout,
      base::BindOnce(&OnDeviceSpeechSynthesisController::StopIdleService,
                     base::Unretained(this)));
}

void OnDeviceSpeechSynthesisController::StopIdleService() {
  if (in_flight_ > 0 || utterance_active_ || language_loading_ ||
      !pending_requests_.empty()) {
    return;
  }
  VLOG(1) << "OnDeviceSpeechSynthesis: no utterance for "
          << GetIdleTimeout().InSeconds() << " s, the service stops";
  // A reset does not run the disconnect handler: this is not a crash.
  service_.reset();
  language_loaded_ = false;
  loaded_language_.clear();
}

void OnDeviceSpeechSynthesisController::OnCatalogRead(Catalog catalog) {
  if (catalog.languages.empty() || catalog.voices.empty()) {
    LOG(ERROR) << "OnDeviceSpeechSynthesis: no language in " << GetModelDir();
    TearDown(State::kFailed);
    return;
  }
  languages_ = std::move(catalog.languages);
  voices_ = std::move(catalog.voices);
  state_ = State::kReady;
  VLOG(1) << "OnDeviceSpeechSynthesis: " << languages_.size() << " languages, "
          << voices_.size() << " voices";
  content::TtsController::GetInstance()->VoicesChanged();

  if (!pending_requests_.empty()) {
    DrainPending();
    return;
  }
  // Load a language now, so that the first utterance does not wait for it.
  LoadLanguage(FindLanguage(kPreloadLanguage) ? kPreloadLanguage
                                              : languages_.front().id);
}

void OnDeviceSpeechSynthesisController::LoadLanguage(
    const std::string& language) {
  if (language_loading_) {
    // DrainPending() runs when this load ends.
    return;
  }
  if (language_loaded_ && loaded_language_ == language) {
    DrainPending();
    return;
  }
  const Language* entry = FindLanguage(language);
  if (!entry) {
    return;
  }
  if (!service_.is_bound()) {
    // The service stopped after an idle time.
    idle_timer_.Stop();
    LaunchService();
  }
  language_loading_ = true;
  loading_language_ = language;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&OpenModelFiles, entry->dir, entry->streaming_decoder,
                     entry->voice_files, entry->text_rules.Clone()),
      base::BindOnce(&OnDeviceSpeechSynthesisController::OnFilesOpened,
                     weak_factory_.GetWeakPtr(), language));
}

void OnDeviceSpeechSynthesisController::OnFilesOpened(
    const std::string& language,
    local_ai::mojom::PocketTtsModelFilesPtr files) {
  if (!files || !service_.is_bound()) {
    OnLanguageLoaded(language, false, {});
    return;
  }
  // The reply is owned by service_, a member, so it cannot outlive `this`.
  service_->LoadModel(
      std::move(files), GetThreads(), GetDecoderThreads(),
      base::BindOnce(&OnDeviceSpeechSynthesisController::OnLanguageLoaded,
                     base::Unretained(this), language));
}

void OnDeviceSpeechSynthesisController::OnLanguageLoaded(
    const std::string& language,
    bool success,
    std::vector<local_ai::mojom::TtsVoicePtr> voices) {
  language_loading_ = false;
  loading_language_.clear();
  // After a failure the service has no language.
  language_loaded_ = success;
  loaded_language_ = success ? language : std::string();
  if (!success) {
    LOG(ERROR) << "OnDeviceSpeechSynthesis: the language '" << language
               << "' did not load";
    // Dropping the sinks reports the failure.
    std::erase_if(pending_requests_, [&language](const PendingRequest& r) {
      return r.language == language;
    });
  }
  DrainPending();
  MaybeStartIdleTimer();
}

void OnDeviceSpeechSynthesisController::DrainPending() {
  if (language_loading_) {
    return;
  }
  // After an idle stop, no language is loaded: LoadLanguage() starts the
  // service again.
  std::vector<PendingRequest> drained;
  drained.swap(pending_requests_);
  for (auto& request : drained) {
    if (language_loaded_ && request.language == loaded_language_) {
      SendToService(std::move(request));
    } else {
      pending_requests_.push_back(std::move(request));
    }
  }
  if (!pending_requests_.empty()) {
    LoadLanguage(pending_requests_.front().language);
  }
}

void OnDeviceSpeechSynthesisController::Synthesize(
    const std::string& text,
    const std::string& voice_id,
    float volume,
    mojo::PendingReceiver<local_ai::mojom::TtsPlayback> playback,
    mojo::PendingRemote<local_ai::mojom::TtsPlaybackClient> client) {
  EnsureStarted();
  if (state_ != State::kStarting && state_ != State::kReady) {
    // The service cannot start. Dropping `client` reports the failure.
    return;
  }
  PendingRequest request;
  request.text = text;
  const size_t slash = voice_id.find('/');
  if (slash == std::string::npos) {
    request.voice = voice_id;
  } else {
    request.language = voice_id.substr(0, slash);
    request.voice = voice_id.substr(slash + 1);
  }
  request.volume = volume;
  request.playback = std::move(playback);
  request.client = std::move(client);
  if (state_ == State::kReady && !FindLanguage(request.language)) {
    return;
  }
  if (state_ == State::kReady && language_loaded_ && !language_loading_ &&
      service_.is_bound() && loaded_language_ == request.language) {
    SendToService(std::move(request));
    return;
  }
  pending_requests_.push_back(std::move(request));
  if (state_ == State::kReady) {
    DrainPending();
  }
}

void OnDeviceSpeechSynthesisController::OnServiceDisconnected() {
  LOG(ERROR) << "OnDeviceSpeechSynthesis: the service stopped";
  TearDown(State::kIdle);
}

void OnDeviceSpeechSynthesisController::TearDown(State new_state) {
  weak_factory_.InvalidateWeakPtrs();
  idle_timer_.Stop();
  service_.reset();
  in_flight_ = 0;
  pending_requests_.clear();
  language_loaded_ = false;
  language_loading_ = false;
  loaded_language_.clear();
  loading_language_.clear();
  state_ = new_state;
  languages_.clear();
  const bool had_voices = !voices_.empty();
  voices_.clear();
  if (had_voices) {
    content::TtsController::GetInstance()->VoicesChanged();
  }
}

}  // namespace speech
