diff --git a/components/sync/engine/data_type_worker.cc b/components/sync/engine/data_type_worker.cc
index 42699e04dc5865b2d2c7a7cb366a5412995acdd4..1db0c99b8fe4ac549c9021d46f8db21239b7f845 100644
--- a/components/sync/engine/data_type_worker.cc
+++ b/components/sync/engine/data_type_worker.cc
@@ -29,6 +29,7 @@
 #include "base/time/time.h"
 #include "base/trace_event/memory_usage_estimator.h"
 #include "base/uuid.h"
+#include "brave/components/sync/engine/brave_commit_encryption_check.h"
 #include "components/autofill/core/browser/webdata/payments/payments_sync_util.h"
 #include "components/sync/base/client_tag_hash.h"
 #include "components/sync/base/data_type.h"
@@ -987,6 +988,12 @@ std::unique_ptr<CommitContribution> DataTypeWorker::GetContribution(
          (data_type_state_.encryption_key_name() ==
           cryptographer_->GetPrimaryEncryptionKeyName()));
 
+  if (DropUnencryptedCommitRequests(type_, passphrase_type_, &response) > 0) {
+    ReportDroppedUnencryptedCommits(type_);
+  }
+  if (response.empty()) {
+    return nullptr;
+  }
   return std::make_unique<CommitContributionImpl>(
       type_, data_type_state_.type_context(), std::move(response),
       base::BindOnce(&DataTypeWorker::OnCommitResponse,
