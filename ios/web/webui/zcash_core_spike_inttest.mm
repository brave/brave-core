// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Spike (stage И0 of wasm_ios_plan.md): can the Zcash wasm core run in a
// hidden chrome-untrusted:// WebUI on iOS? Every test logs its measurements
// as "zcash-spike <job>: <json>"; the answers go to wasm_ios_phase0_report.md.

#import <WebKit/WebKit.h>
#import <objc/runtime.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/sys_string_conversions.h"
#include "base/test/ios/wait_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/ios/web/test/grit/test_resources.h"
#include "brave/ios/web/test/zcash_spike.test-mojom.h"
#include "brave/ios/web/test/zcash_spike/resources/grit/zcash_spike_generated_map.h"
#include "brave/ios/web/webui/brave_web_ui_ios_data_source.h"
#include "ios/components/webui/web_ui_url_constants.h"
#include "ios/web/grit/ios_web_resources.h"
#include "ios/web/public/navigation/navigation_manager.h"
#include "ios/web/public/test/fakes/fake_web_client.h"
#include "ios/web/public/test/navigation_test_util.h"
#include "ios/web/public/test/web_test_with_web_state.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/webui/web_ui_ios.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "ios/web/public/webui/web_ui_ios_controller_factory.h"
#include "ios/web/public/webui/web_ui_ios_data_source.h"
#import "ios/web/webui/crw_web_ui_scheme_handler.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "url/gurl.h"

using base::test::ios::kWaitForPageLoadTimeout;
using base::test::ios::WaitUntilConditionOrTimeout;

namespace web {

namespace {

namespace spike_mojom = brave::zcash_spike::mojom;

// Plain page, as the core would be served today.
constexpr char kSpikeHost[] = "zcash-spike";
// Same page with COOP/COEP injected by ScopedSchemeHandlerProbe.
constexpr char kSpikeIsolatedHost[] = "zcash-spike-coi";

constexpr base::TimeDelta kJobTimeout = base::Seconds(30);
// Proving key build and proofs in single threaded wasm.
constexpr base::TimeDelta kProvingTimeout = base::Minutes(5);

// Largest Download() the page may ask for.
constexpr uint32_t kMaxDownloadBytes = 64 * 1024 * 1024;

// From zcash_tx_test_data.h (mainnet v6 orchard->transparent fixture);
// copied because brave_wallet browser test_support can't link here.
constexpr char kFixtureFvk[] =
    "65bdb18e4e11c0651ec61a4d5629a27ef08413e911a116db00977888039b341a9998b654e9"
    "f0427ad581f36da4e15706a9bee07a77ceef77939d4734f4d8e62b5c78fc234a494ca7f825"
    "72e28e5129b4ccd298efce123e0ef2c864fe99928d0a";
constexpr char kFixtureTreeState[] =
    "01f04e541c0777d533a78283bf8f052aeba880ffa6a219dc02cb7b0f7bd4f470"
    "1701c80e31c9e6bbcf10791effc0b21e55ab05a628ff3c49338b079ab4deef46"
    "da061f01bda2d27415fe109105b71c798cb38648495bb54530176043f3de405e"
    "f45c421100015b132b1709419d053f83c7a25fb0a7344d9dbd1ba47fdcba06c1"
    "4c920d90060501fe7d4c1ef1c21c22010891284436a62563f4a6726abd4f5518"
    "6044802aaeae1001dc93349eb453c7fd0111d45a62c939f48bcf875460e2eae3"
    "34b06aac6ff2c7280116c1538831febf9d95ad00c38e2b99a991625bccb2ff43"
    "85b7c6ef0114987636000001a1bac688ae29b8eecda4842b27b94e0dc8b8f859"
    "30ad8c8d54709fbdef8942070001344fa384a3574a849bfe641c9e578e169bc8"
    "0af3bdf68d03a7e0e1018719343f018ffb60af67baa70c958d5e2161528ea5e9"
    "9bc1ed06bcdf93bff502e102fb673500015a4eb2deb784f11cb481dcf2f53bdc"
    "b06aa60e5ea85aa6868e6e5d016adf343d018f37179e8204e48fed138154f5ac"
    "888a307467595feea345556d3e3ee7cd6e2d0000000000000000013f3ddc746e"
    "57791a2cf8900143b86b9ff7b82454626f0ba633404f9305b6c32701e2bca6a8"
    "d987d668defba89dc082196a922634ed88e065c669e526bb8815ee1b00000000"
    "0000";
constexpr char kFixtureOutputAddr[] =
    "037f9054dc0deb4c01dfd4b6c47aec0d2b57f9260b6d35f70f2cccbeb39b0dab9b253cfaa5"
    "1f12fd428a83";

// NU6.3 mainnet, as in zcash_core_browsertest.cc.
constexpr uint32_t kNu6_3BranchId = 0x37a5165b;
constexpr uint32_t kNu6_3TargetHeight = 3450000u;

// Compressed secp256k1 generator (private key 1) and its P2PKH script.
constexpr char kTransparentPubkey[] =
    "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798";
constexpr char kTransparentScript[] =
    "76a914751e76e8199196d454941c45d1b3a323f1433bd688ac";

// Real Ironwood testnet block 4192915 (zcash_core_browsertest.cc).
struct CompactActionHex {
  const char* nullifier;
  const char* cmx;
  const char* ephemeral_key;
  const char* ciphertext;
};
constexpr CompactActionHex kIronwoodActions[] = {
    {"1a178bf08e4cdef63c605e088c4cc9fd88309c082d96158d6c0e3fef5b58af1a",
     "9572a165af118d1e2e357ae47029693abd8c84f9ae18c42677b5c829e36c8d19",
     "ed27be986554a51f0c131f39df6719fb37ed666f991a7cae4a5bd718e20a7211",
     "c4265db4374f155391318fd2a12209e70f7769e4d5737ed5e58d9bd0215138d6f5f5c166"
     "51d375f14b824d1ec6657f29cc2fc359"},
    {"953e4d93616329aa37e22f822add2390245005a21ff6f8ccc450b8b5e1d7c729",
     "bae31185b14c5e960e759a53e5065e8a2dc1afcbd0c86add7b365b4a6e9dbd10",
     "f09c4747b6b12d8b944102b0a464c0779a5521702f50fa2964d931684fe80520",
     "722ca2af84867ab2ba800d35cf7c9487730138a0713431bf7ada7cf6ad7fd21a8ef82ec2"
     "8dd977916208aae518b6592c06e04db0"},
};
constexpr uint32_t kIronwoodBlock = 4192915u;
constexpr uint32_t kPoolIronwood = 2;

base::ListValue Bytes(base::span<const uint8_t> bytes) {
  base::ListValue list;
  for (uint8_t byte : bytes) {
    list.Append(byte);
  }
  return list;
}

base::ListValue HexBytes(std::string_view hex) {
  std::vector<uint8_t> bytes;
  CHECK(base::HexStringToBytes(hex, &bytes));
  return Bytes(bytes);
}

base::DictValue EmptyPool() {
  return base::DictValue()
      .Set("treeState", HexBytes(kFixtureTreeState))
      .Set("spends", base::ListValue())
      .Set("outputs", base::ListValue());
}

// Transparent -> Ironwood TxRequest (dto.rs) with one output template; the
// page splits the value between the requested number of outputs.
base::DictValue ShieldingRequest() {
  std::vector<uint8_t> txid(32, 0xab);
  base::ListValue inputs;
  inputs.Append(base::DictValue()
                    .Set("txid", Bytes(txid))
                    .Set("index", 1)
                    .Set("value", 1000000)
                    .Set("scriptPubkey", HexBytes(kTransparentScript))
                    .Set("pubkey", HexBytes(kTransparentPubkey)));
  base::ListValue outputs;
  outputs.Append(base::DictValue()
                     .Set("addr", HexBytes(kFixtureOutputAddr))
                     .Set("value", 0)
                     .Set("memo", base::Value()));
  base::DictValue ironwood = EmptyPool();
  ironwood.Set("outputs", std::move(outputs));
  return base::DictValue()
      .Set("testnet", false)
      .Set("targetHeight", static_cast<int>(kNu6_3TargetHeight))
      .Set("expiryHeight", static_cast<int>(kNu6_3TargetHeight + 20))
      .Set("lockTime", static_cast<int>(kNu6_3TargetHeight - 1))
      .Set("expectedBranchId", static_cast<int>(kNu6_3BranchId))
      .Set("txVersion", 6)
      .Set("fee", 0)
      .Set("fvk", HexBytes(kFixtureFvk))
      .Set("transparentInputs", std::move(inputs))
      .Set("transparentOutputs", base::ListValue())
      .Set("orchard", EmptyPool())
      .Set("ironwood", std::move(ironwood));
}

// DecodeRequest of `count` actions cycling through kIronwoodActions.
base::DictValue DecodeRequest(size_t count) {
  base::ListValue actions;
  for (size_t i = 0; i < count; ++i) {
    const auto& action = kIronwoodActions[i % std::size(kIronwoodActions)];
    actions.Append(base::DictValue()
                       .Set("nullifier", HexBytes(action.nullifier))
                       .Set("ephemeralKey", HexBytes(action.ephemeral_key))
                       .Set("cmx", HexBytes(action.cmx))
                       .Set("encCipherText", HexBytes(action.ciphertext))
                       .Set("blockId", static_cast<int>(kIronwoodBlock))
                       .Set("isBlockLastAction", i + 1 == count));
  }
  return base::DictValue()
      .Set("pool", static_cast<int>(kPoolIronwood))
      .Set("fvk", HexBytes(kFixtureFvk))
      .Set("treeSize", 0)
      .Set("actions", std::move(actions));
}

std::string JsString(std::string_view value) {
  return *base::WriteJson(base::Value(value));
}

class TestWebClient : public FakeWebClient {
 public:
  // FakeWebClient already registers kChromeUIUntrustedScheme.
  bool IsAppSpecificURL(const GURL& url) const override {
    return FakeWebClient::IsAppSpecificURL(url) ||
           url.SchemeIs(kChromeUIUntrustedScheme);
  }
};

class SpikeEcho : public spike_mojom::SpikeEcho {
 public:
  void Bind(mojo::PendingReceiver<spike_mojom::SpikeEcho> receiver) {
    receivers_.Add(this, std::move(receiver));
  }

  void Echo(const std::vector<uint8_t>& data, EchoCallback callback) override {
    std::move(callback).Run(data);
  }

  void Upload(const std::vector<uint8_t>& data,
              UploadCallback callback) override {
    std::move(callback).Run(base::checked_cast<uint32_t>(data.size()));
  }

  void Download(uint32_t size, DownloadCallback callback) override {
    if (size > kMaxDownloadBytes) {
      receivers_.ReportBadMessage("download too large");
      return;
    }
    std::vector<uint8_t> data(size);
    for (size_t i = 0; i < data.size(); ++i) {
      data[i] = static_cast<uint8_t>(i);
    }
    std::move(callback).Run(data);
  }

 private:
  mojo::ReceiverSet<spike_mojom::SpikeEcho> receivers_;
};

class SpikeUI : public WebUIIOSController {
 public:
  SpikeUI(WebUIIOS* web_ui, const std::string& host, SpikeEcho* echo)
      : WebUIIOSController(web_ui, host),
        url_(base::StrCat({kChromeUIUntrustedScheme, "://", host})) {
    BraveWebUIIOSDataSource* source = BraveWebUIIOSDataSource::Create(host);
    source->SetDefaultResource(IDR_ZCASH_SPIKE_HTML);
    source->AddResourcePath("zcash_spike.js", IDR_ZCASH_SPIKE_JS);
    source->AddResourcePath("zcash_spike.test-mojom.js",
                            IDR_ZCASH_SPIKE_MOJO_JS);
    source->AddResourcePath("mojo_bindings.js", IDR_IOS_MOJO_BINDINGS_JS);
    source->AddResourcePaths(kZcashSpikeGenerated);
    WebState* web_state = web_ui->GetWebState();
    WebUIIOSDataSource::Add(web_state->GetBrowserState(), source);
    web_state->GetInterfaceBinderForMainFrame()->AddUntrustedInterface(
        url_, base::BindRepeating(&SpikeEcho::Bind, base::Unretained(echo)));
  }

  ~SpikeUI() override {
    web_ui()
        ->GetWebState()
        ->GetInterfaceBinderForMainFrame()
        ->RemoveUntrustedInterface(url_, spike_mojom::SpikeEcho::Name_);
  }

 private:
  const GURL url_;
};

class SpikeUIFactory : public WebUIIOSControllerFactory {
 public:
  explicit SpikeUIFactory(SpikeEcho* echo) : echo_(echo) {}

  std::unique_ptr<WebUIIOSController> CreateWebUIIOSControllerForURL(
      WebUIIOS* web_ui,
      const GURL& url) const override {
    if (!IsSpikeURL(url)) {
      return nullptr;
    }
    return std::make_unique<SpikeUI>(web_ui, std::string(url.host()), echo_);
  }

  NSInteger GetErrorCodeForWebUIURL(const GURL& url) const override {
    return url.SchemeIs(kChromeUIUntrustedScheme) ? 0
                                                  : NSURLErrorUnsupportedURL;
  }

 private:
  static bool IsSpikeURL(const GURL& url) {
    return url.SchemeIs(kChromeUIUntrustedScheme) &&
           (url.host() == kSpikeHost || url.host() == kSpikeIsolatedHost);
  }

  raw_ptr<SpikeEcho> echo_;
};

// Swizzles CRWWebUISchemeHandler for the lifetime of the object to log every
// request with its mainDocumentURL and the headers it was answered with, and
// to inject COOP/COEP into responses of kSpikeIsolatedHost (plus CORP on
// chrome-untrusted://resources, which that page embeds).
class ScopedSchemeHandlerProbe {
 public:
  ScopedSchemeHandlerProbe() {
    Class handler = [CRWWebUISchemeHandler class];
    NSMutableArray<NSString*>* log = log_;

    start_ = class_getInstanceMethod(handler,
                                     @selector(webView:startURLSchemeTask:));
    CHECK(start_);
    using StartFn = void (*)(id, SEL, WKWebView*, id<WKURLSchemeTask>);
    auto original_start =
        reinterpret_cast<StartFn>(method_getImplementation(start_));
    original_start_ = method_getImplementation(start_);
    method_setImplementation(
        start_, imp_implementationWithBlock(^(id self, WKWebView* web_view,
                                              id<WKURLSchemeTask> task) {
          [log addObject:[NSString
                             stringWithFormat:@"request %@ mainDocumentURL=%@",
                                              task.request.URL.absoluteString,
                                              task.request.mainDocumentURL
                                                      .absoluteString
                                                  ?: @"(nil)"]];
          original_start(self, @selector(webView:startURLSchemeTask:), web_view,
                         task);
        }));

    SEL process_selector = NSSelectorFromString(@"processResponse:fetcher:");
    process_ = class_getInstanceMethod(handler, process_selector);
    CHECK(process_);
    using ProcessFn =
        NSHTTPURLResponse* (*)(id, SEL, NSHTTPURLResponse*, void*);
    auto original_process =
        reinterpret_cast<ProcessFn>(method_getImplementation(process_));
    original_process_ = method_getImplementation(process_);
    method_setImplementation(
        process_, imp_implementationWithBlock(^NSHTTPURLResponse*(
                      id self, NSHTTPURLResponse* response, void* fetcher) {
          NSHTTPURLResponse* processed =
              original_process(self, process_selector, response, fetcher);
          NSString* host = processed.URL.host;
          NSMutableDictionary* headers =
              [processed.allHeaderFields mutableCopy];
          if ([host isEqualToString:@(kSpikeIsolatedHost)]) {
            headers[@"Cross-Origin-Opener-Policy"] = @"same-origin";
            headers[@"Cross-Origin-Embedder-Policy"] = @"require-corp";
          } else if ([host isEqualToString:@"resources"]) {
            headers[@"Cross-Origin-Resource-Policy"] = @"cross-origin";
          }
          [log addObject:[NSString
                             stringWithFormat:@"response %@ %ld headers=%@",
                                              processed.URL.absoluteString,
                                              (long)processed.statusCode,
                                              headers]];
          return [[NSHTTPURLResponse alloc] initWithURL:processed.URL
                                             statusCode:processed.statusCode
                                            HTTPVersion:@"HTTP/1.1"
                                           headerFields:headers];
        }));
  }

  ~ScopedSchemeHandlerProbe() {
    method_setImplementation(start_, original_start_);
    method_setImplementation(process_, original_process_);
  }

  void Dump() const {
    for (NSString* line in log_) {
      LOG(INFO) << "zcash-spike scheme " << base::SysNSStringToUTF8(line);
    }
  }

  // Whether some request for a URL ending with `suffix` was started with no
  // mainDocumentURL.
  bool HadRequestWithoutMainDocument(NSString* suffix) const {
    for (NSString* line in log_) {
      if ([line hasPrefix:@"request "] &&
          [line containsString:[suffix stringByAppendingString:@" "]] &&
          [line hasSuffix:@"mainDocumentURL=(nil)"]) {
        return true;
      }
    }
    return false;
  }

 private:
  NSMutableArray<NSString*>* log_ = [NSMutableArray array];
  Method start_ = nullptr;
  IMP original_start_ = nullptr;
  Method process_ = nullptr;
  IMP original_process_ = nullptr;
};

}  // namespace

class ZCashCoreSpikeTest : public WebTestWithWebState {
 protected:
  ZCashCoreSpikeTest()
      : WebTestWithWebState(std::make_unique<TestWebClient>()) {}

  void SetUp() override {
    WebTestWithWebState::SetUp();
    probe_ = std::make_unique<ScopedSchemeHandlerProbe>();
    factory_ = std::make_unique<SpikeUIFactory>(&echo_);
    WebUIIOSControllerFactory::RegisterFactory(factory_.get());
  }

  void TearDown() override {
    probe_->Dump();
    WebUIIOSControllerFactory::DeregisterFactory(factory_.get());
    probe_.reset();
    WebTestWithWebState::TearDown();
  }

  // Loads the spike page from `host` into the WebState, which is never put
  // in a window.
  void LoadSpike(std::string_view host) {
    GURL url(base::StrCat({kChromeUIUntrustedScheme, "://", host, "/"}));
    test::LoadUrl(web_state(), url);
    web_state()->GetNavigationManager()->LoadIfNecessary();
    ASSERT_TRUE(WaitUntilConditionOrTimeout(kWaitForPageLoadTimeout,
                                            /*run_message_loop=*/true, ^{
                                              return !web_state()->IsLoading();
                                            }));
    ASSERT_EQ(url, web_state()->GetLastCommittedURL());
    ASSERT_TRUE(WaitUntilConditionOrTimeout(
        kWaitForPageLoadTimeout, /*run_message_loop=*/true,
        ^{
          return [ExecuteJavaScript(@"typeof spike === 'object'") isEqual:@YES];
        }))
        << "spike page script did not run";
  }

  // Runs page job `job` with `args` and returns its {ok, value | error}
  // result, or nullopt on timeout.
  std::optional<base::DictValue> Run(std::string_view job,
                                     base::ListValue args = {},
                                     base::TimeDelta timeout = kJobTimeout) {
    const std::string name =
        base::StrCat({job, "-", base::NumberToString(++job_count_)});
    const std::string args_json = *base::WriteJson(args);
    id started = ExecuteJavaScript(base::SysUTF8ToNSString(
        base::StrCat({"spike.run(", JsString(name), ", ", JsString(job), ", ",
                      JsString(args_json), ")"})));
    if (![started isEqual:@YES]) {
      ADD_FAILURE() << "could not start " << job;
      return std::nullopt;
    }
    NSString* poll = base::SysUTF8ToNSString(
        base::StrCat({"spike.result(", JsString(name), ")"}));
    __block std::string result;
    const bool settled =
        WaitUntilConditionOrTimeout(timeout, /*run_message_loop=*/true, ^{
          // Pumps the UI thread (MojoFacade runs there) often; each poll is a
          // tiny
          // script on the page.
          base::test::ios::SpinRunLoopWithMinDelay(base::Milliseconds(5));
          id value = ExecuteJavaScript(poll);
          if ([value isKindOfClass:[NSString class]] && [value length]) {
            result = base::SysNSStringToUTF8(value);
            return true;
          }
          return false;
        });
    if (!settled) {
      LOG(INFO) << "zcash-spike " << job << ": timed out after " << timeout;
      return std::nullopt;
    }
    LOG(INFO) << "zcash-spike " << job << ": " << result;
    return base::JSONReader::ReadDict(result, base::JSON_PARSE_RFC);
  }

  // Like Run(), but expects success and returns the value.
  std::optional<base::Value> RunOk(std::string_view job,
                                   base::ListValue args = {},
                                   base::TimeDelta timeout = kJobTimeout) {
    auto result = Run(job, std::move(args), timeout);
    if (!result) {
      ADD_FAILURE() << job << " timed out";
      return std::nullopt;
    }
    if (!result->FindBool("ok").value_or(false)) {
      const std::string* error = result->FindString("error");
      ADD_FAILURE() << job << " failed: " << (error ? *error : "?");
      return std::nullopt;
    }
    base::Value* value = result->Find("value");
    return value ? std::make_optional(value->Clone()) : base::Value();
  }

  ScopedSchemeHandlerProbe& probe() { return *probe_; }

 private:
  SpikeEcho echo_;
  std::unique_ptr<ScopedSchemeHandlerProbe> probe_;
  std::unique_ptr<SpikeUIFactory> factory_;
  int job_count_ = 0;
};

// И0.1, И0.4: the page runs JS and timers without a window; what the
// environment offers (secure context, trustedTypes, SAB).
TEST_F(ZCashCoreSpikeTest, HiddenWebStateEnvironment) {
  ASSERT_NO_FATAL_FAILURE(LoadSpike(kSpikeHost));
  EXPECT_TRUE(RunOk("environment"));
  auto timers = RunOk("timers");
  ASSERT_TRUE(timers);
  // 20 timeouts of 10 ms; throttling would stretch this a lot.
  EXPECT_LT(timers->GetDict().FindDouble("timeoutsMs").value_or(1e9), 2000);
}

// И0.2: a module Worker and its wasm load through the scheme handler.
TEST_F(ZCashCoreSpikeTest, WorkerLoads) {
  ASSERT_NO_FATAL_FAILURE(LoadSpike(kSpikeHost));
  auto started = Run("startWorker", {}, base::Minutes(2));
  ASSERT_TRUE(started);
  EXPECT_FALSE(
      probe().HadRequestWithoutMainDocument(@"zcash_spike_worker.bundle.js"))
      << "worker script requested without mainDocumentURL";
  EXPECT_FALSE(probe().HadRequestWithoutMainDocument(@".module.wasm"))
      << "wasm requested without mainDocumentURL";
  ASSERT_TRUE(started->FindBool("ok").value_or(false));
  EXPECT_TRUE(RunOk("workerProbe"));
}

// И0.3: cross-origin isolation from COOP/COEP response headers, and
// Atomics.wait/notify between the Worker and the page.
TEST_F(ZCashCoreSpikeTest, CrossOriginIsolation) {
  ASSERT_NO_FATAL_FAILURE(LoadSpike(kSpikeIsolatedHost));
  auto environment = RunOk("environment");
  ASSERT_TRUE(environment);
  ASSERT_TRUE(RunOk("startWorker", {}, base::Minutes(2)));
  EXPECT_TRUE(RunOk("workerProbe"));
  base::ListValue rounds;
  rounds.Append(100);
  EXPECT_TRUE(RunOk("pingPong", std::move(rounds)));
}

// И0.5: cost of the wasm core in the WebContent process.
TEST_F(ZCashCoreSpikeTest, WasmPerformance) {
  ASSERT_NO_FATAL_FAILURE(LoadSpike(kSpikeHost));
  ASSERT_TRUE(RunOk("startWorker", {}, base::Minutes(2)));
  ASSERT_TRUE(RunOk("warmup", {}, kProvingTimeout));
  // 1 and 2 outputs both pad to 2 actions; Orchard has no 1 action bundle.
  for (int outputs : {1, 2, 4}) {
    base::ListValue args;
    args.Append(ShieldingRequest());
    args.Append(outputs);
    EXPECT_TRUE(RunOk("prove", std::move(args), kProvingTimeout))
        << outputs << " outputs";
  }
  base::ListValue args;
  args.Append(DecodeRequest(1000));
  EXPECT_TRUE(RunOk("decode", std::move(args), base::Minutes(2)));
}

// И0.6: MojoFacade latency and throughput in both directions.
TEST_F(ZCashCoreSpikeTest, MojoFacadeThroughput) {
  ASSERT_NO_FATAL_FAILURE(LoadSpike(kSpikeHost));
  base::ListValue rounds;
  rounds.Append(50);
  EXPECT_TRUE(RunOk("mojoRoundTrip", std::move(rounds)));
  for (int size : {1024, 100 * 1024, 1024 * 1024, 8 * 1024 * 1024}) {
    base::ListValue args;
    args.Append(size);
    // Reported rather than asserted: the large sizes are the question.
    Run("mojoSize", std::move(args), base::Minutes(3));
  }
}

}  // namespace web
