/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_WORKSPACES_WORKSPACE_SERVICE_H_
#define BRAVE_BROWSER_WORKSPACES_WORKSPACE_SERVICE_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "brave/browser/workspaces/pref_names.h"
#include "brave/browser/workspaces/workspace_metadata.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_id.h"

class PrefService;
class Profile;

// Per-profile service that manages named workspaces.
//
// A workspace owns the tabs of a single browser window, and may be loaded into
// at most one window at a time.  Workspaces themselves belong to the profile,
// so every window of a profile can see the same list.
//
// Each workspace is stored in its own subdirectory under
//   {profile_dir}/workspaces/{uuid}/
//
// Inside that subdirectory:
//   Sessions/Session_*   — tab state in Chromium's session-command binary
//                          format (handled by CommandStorageBackend)
//
// Workspace metadata (display name, tab count, time modified) is stored in a
// profile preference, keyed by the same UUID.  Identity is a UUID so that a
// workspace can be renamed without moving storage, and so a future sync
// implementation has a stable key.
//
// Threading note: All workspace file I/O runs on |io_task_runner_|, a
// MayBlock SequencedTaskRunner created at construction time.  Backends are
// constructed on the UI thread with |io_task_runner_| as their owning
// sequence, then all blocking I/O tasks are posted to that same runner.
class WorkspaceService : public KeyedService,
                         public BrowserCollectionObserver,
                         public TabStripModelObserver {
 public:
  explicit WorkspaceService(Profile& profile);
  ~WorkspaceService() override;

  WorkspaceService(const WorkspaceService&) = delete;
  WorkspaceService& operator=(const WorkspaceService&) = delete;

  // ---- Metadata (preference-backed; no disk I/O) --------------------------

  // Returns summary information for all workspaces in this profile, sorted by
  // time modified (most-recent first).
  std::vector<WorkspaceMetadata> ListWorkspaces() const;

  // Returns the workspace with |id|, or nullopt if there is no such workspace.
  std::optional<WorkspaceMetadata> GetWorkspace(const base::Uuid& id) const;

  // Registers a new, empty workspace named |name| and returns it.  Nothing is
  // written to disk until tabs are saved into it, so an empty workspace exists
  // purely as metadata.
  WorkspaceMetadata CreateWorkspace(const std::string& name);

  // Changes a workspace's display name.  Storage is keyed by UUID, so nothing
  // moves on disk.  Does nothing if |id| is unknown.
  void RenameWorkspace(const base::Uuid& id, const std::string& name);

  // Writes workspace metadata into the profile preference.
  void SaveWorkspaceMetadata(const WorkspaceMetadata& meta);

  // Undoes the metadata written optimistically by a save whose disk write
  // then failed.  |written_at| and |previous.name| together identify that
  // write: if the workspace has since been renamed, saved again or deleted,
  // the rollback is dropped rather than clobbering the newer state.
  void RollBackWorkspaceMetadata(const WorkspaceMetadata& previous,
                                 base::Time written_at);

  // Removes the workspace metadata entry from the profile preference.
  void RemoveWorkspaceMetadata(const base::Uuid& id);

  // Deletes workspace |id|: its metadata in prefs and its on-disk directory.
  //
  // A workspace with no open window is removed right away. One with a window
  // takes that window with it: the window is closed without beforeunload or
  // close-confirmation prompts, after first bringing back the window's
  // unmanaged window if the user was looking at it. The metadata and
  // directory are only removed once the window is gone. If the close is
  // refused anyway, the delete is abandoned and the workspace kept.
  void DeleteWorkspace(const base::Uuid& id);

  // ---- Tab counts ---------------------------------------------------------
  //
  // A workspace's tab count has two possible sources and this is the only
  // place that chooses between them: a workspace with a window open is counted
  // off that window's tab strip, and one without is described by the count
  // saved with it.  Callers must not read WorkspaceMetadata::saved_tab_count.

  // Returns the number of tabs to show for workspace |id|, or 0 if |id| is
  // unknown.
  int GetTabCountForWorkspace(const base::Uuid& id) const;

  // Returns the number of tabs to show for |window| itself.
  int GetTabCountForWindow(BrowserWindowInterface* window) const;

  // ---- Paths --------------------------------------------------------------

  // Returns the directory that contains all workspace subdirectories.
  const base::FilePath& GetWorkspacesPath() const { return workspaces_path_; }

  // Returns the per-workspace subdirectory for |id|.
  base::FilePath GetWorkspacePathForId(const base::Uuid& id) const;

  // ---- Windows ------------------------------------------------------------
  //
  // A workspace owns a browser window outright.  Switching does not move tabs:
  // the outgoing window is hidden and the incoming one is shown, so no
  // WebContents is ever destroyed and scroll position, media playback, form
  // state and running scripts all survive untouched.
  //
  // A window with no workspace bound to it is an "unmanaged" window: the
  // one a user starts in.  Chromium's own session restore already persists
  // its tabs, so this service never writes them to disk.  It is hidden and
  // shown like any other window, which is all that is needed to switch back to
  // it.

  // Returns the workspace shown in |window_id|, or nullopt if it is an
  // unmanaged window.
  std::optional<base::Uuid> GetWorkspaceForWindow(SessionID window_id) const;

  // Returns the window owned by |id|, or nullopt if it has not been opened in
  // this session yet.
  std::optional<SessionID> GetWindowForWorkspace(const base::Uuid& id) const;

  // Returns the display name of the workspace shown in |window_id|, or
  // nullopt when that window is unmanaged.
  std::optional<std::string> GetWorkspaceNameForWindow(
      SessionID window_id) const;

  // Notifies when the workspace shown in some window changes, or is renamed.
  // Subscribers re-read whichever window they belong to.
  base::CallbackListSubscription RegisterWorkspacesChanged(
      base::RepeatingClosure callback);

  // True when |id| is on screen in some window other than |window_id|.
  //
  // A workspace that is open but hidden is not held by anyone: switching to it
  // simply brings its window forward, so it stays pickable. Only a workspace
  // somebody is actually looking at is out of reach.
  bool IsWorkspaceOnScreenElsewhere(const base::Uuid& id,
                                    SessionID window_id) const;

  // Returns the unmanaged window |window_id| was opened from, or nullopt if
  // |window_id| is itself an unmanaged window.
  std::optional<SessionID> GetUnmanagedWindowFor(SessionID window_id) const;

  // Releases |window_id|'s binding, if it has one.
  void UnbindWindow(SessionID window_id);

  // ---- Browser state (UI thread only) -------------------------------------

  // Shows workspace |id|, hiding |from_window|.  If |id| already has a window
  // this just swaps visibility; otherwise a window is created and the
  // workspace is read off disk into it.  Does nothing if |id| is unknown,
  // already shown in |from_window|, or on screen in another window.
  //
  // When |id| has no window, the switch happens after the read and is best
  // effort: it is dropped if the read fails, |id| is deleted or opened
  // elsewhere in the meantime, |from_window| closes or is put away, or no
  // window can be created.
  void SwitchWindowToWorkspace(const base::Uuid& id,
                               BrowserWindowInterface* from_window);

  // Shows the unmanaged window |from_window| was opened from, hiding
  // |from_window|.  Does nothing if |from_window| is itself unmanaged.
  void SwitchWindowToUnmanaged(BrowserWindowInterface* from_window);

  // Creates a workspace named |name| in a new, empty window and shows it,
  // hiding |from_window|.
  WorkspaceMetadata CreateWorkspaceInWindow(
      const std::string& name,
      BrowserWindowInterface* from_window);

  // True when |window| is one this service hid in order to show another.
  //
  // Chromium asks this, through IsWindowPutAwayByWorkspaces(), before
  // deciding whether a window being closed is the last one. A put-away
  // window is on screen for nobody, so it must not make the window the
  // user is actually looking at appear not to be the last.
  bool IsWindowPutAway(const BrowserWindowInterface* window) const;

  // Called when |window| has been asked to close, before it does. Lets the
  // service tell a close the user asked for apart from one that happens
  // because the tab strip ran empty -- the two should not end the same way,
  // and by the time the window is gone they look identical.
  void NoteWindowCloseRequested(BrowserWindowInterface* window);

  base::WeakPtr<WorkspaceService> GetWeakPtr();

  // KeyedService:
  void Shutdown() override;

  // BrowserCollectionObserver:
  void OnBrowserClosed(BrowserWindowInterface* browser) override;

  // TabStripModelObserver:
  void WillCloseAllTabs(TabStripModel* tab_strip_model) override;

 private:
  // Drops workspaces saved by the first version of this feature, which keyed
  // them by a hash of their name. Nothing reads them anymore, so without this
  // their metadata and session files would stay in the profile forever.
  //
  // Added 2026-12; safe to remove, along with
  // DeleteLegacyWorkspaceDirectories(), after ~3 releases.
  void RemoveLegacyWorkspaces();

  // Serializes |window|'s tabs and writes them to disk as workspace |id|,
  // updating its tab count and modified time.  Does nothing if |id| is
  // unknown.
  void SaveWorkspaceFromWindow(const base::Uuid& id,
                               BrowserWindowInterface* window);

  // Records that |window| now shows |id| and starts watching its tab strip,
  // so the workspace can be saved before those tabs are torn down.
  void BindWorkspaceToWindow(const base::Uuid& id,
                             BrowserWindowInterface* window);

  // Whether a window this service opens is one it will persist itself, or an
  // ordinary window left to Chromium's session restore.
  enum class WindowKind { kWorkspace, kUnmanaged };

  // Opens a window for this profile sized and placed over |from_window|,
  // carrying a single new tab.  A window with an empty tab strip is not a
  // thing the browser supports, so every window starts with one.
  BrowserWindowInterface* CreateWindowOver(BrowserWindowInterface* from_window,
                                           WindowKind kind);

  // Forgets |id|'s metadata and removes its directory. Only called once no
  // window is left holding the workspace.
  void FinishDeletingWorkspace(const base::Uuid& id);

  // Called when a close the user asked for was refused, so the window is
  // no longer on its way out and losing its last tab later means what it
  // normally means.
  void OnWindowCloseRequestCancelled(
      SessionID window_id,
      BrowserWindowInterface* window,
      BrowserWindowInterface::ClosingStatus status);

  // Called when the window holding a workspace queued for deletion refused to
  // close, so the deletion is abandoned rather than leaving the window with
  // nothing to save it.
  void OnWorkspaceWindowCloseCancelled(
      base::Uuid id,
      BrowserWindowInterface* window,
      BrowserWindowInterface::ClosingStatus status);

  // Brings the unmanaged window |window| was opened from back on screen,
  // opening a fresh one when that window is gone.  Workspace windows are
  // excluded from session restore, so a user must never be left holding
  // only windows this service has stopped persisting.
  void ShowUnmanagedWindowFor(BrowserWindowInterface* window);

  // Opens a window for workspace |id| and fills it from disk.  |from_window|
  // supplies the bounds so the workspace appears where the user was looking.
  void OpenWorkspaceWindow(const base::Uuid& id,
                           BrowserWindowInterface* from_window);

  // Called on the UI thread with the commands read from disk by
  // OpenWorkspaceWindow.  Creates the window and fills it in one step, so
  // nothing is on screen until it holds the workspace's tabs.
  // |from_window_id| is the window being switched away from, which may have
  // closed while the read was in flight.
  void DoOpenWorkspaceWindow(
      base::Uuid id,
      SessionID from_window_id,
      std::optional<std::vector<std::unique_ptr<sessions::SessionCommand>>>
          commands);

  // Hides |from_window| and shows |to_window|, carrying the unmanaged-window
  // lineage across so a later switch back can find its way home.
  void SwapVisibleWindow(BrowserWindowInterface* from_window,
                         BrowserWindowInterface* to_window);

  // True when every normal window of this profile other than |ignored| was
  // put away by this service.  Pass nullptr to consider every window.
  //
  // Deliberately not a visibility check: a minimized window reads as not
  // visible on macOS, and retiring one of those behind the user's back
  // would lose their tabs.
  bool HasOnlyPutAwayWindowsExcept(BrowserWindowInterface* ignored) const;

  // Saves every window this service put away and closes it, so that windows
  // nobody can see never keep the browser running.
  void ClosePutAwayWindows();

  // Closes the unmanaged window a space was opened from, once the user has
  // closed that space's window while another window stays open. Left alone it
  // would stay hidden with nothing pointing back to it.
  void CloseUnmanagedWindow(SessionID window_id);

  raw_ref<Profile> profile_;
  const base::FilePath workspaces_path_;
  raw_ref<PrefService> pref_service_;
  scoped_refptr<base::SequencedTaskRunner> io_task_runner_;

  // The window each opened workspace owns.  Small enough that the reverse
  // lookup is a linear scan rather than a second map to keep in sync.
  std::map<base::Uuid, SessionID> workspace_to_window_;

  // For each workspace window, the unmanaged window it was opened from.
  // Carried forward when switching workspace to workspace, so that row always
  // points at the window the user actually started in.
  std::map<SessionID, SessionID> window_to_unmanaged_window_;

  // Windows this service hid in order to show another one. Tracked rather
  // than inferred from IsVisible(), which is also false for windows the
  // user merely minimized.
  std::set<SessionID> put_away_windows_;

  // Windows the user asked to close, as opposed to ones closing because
  // their last tab went. Closing a workspace window outright ends the
  // session; losing its last tab returns to the unmanaged window. The
  // subscription hears about the close being refused, since a window that
  // stays is no longer one the user is closing.
  std::map<SessionID, base::CallbackListSubscription> windows_closed_by_user_;

  // Workspaces whose window has been asked to close so they can be deleted.
  // Nothing is destroyed until that window is actually gone, because Close()
  // is asynchronous and tearing down the storage of a workspace whose window
  // still holds its tabs would leave them saved by nobody. The subscription
  // hears about the close being refused.
  std::map<base::Uuid, base::CallbackListSubscription>
      workspaces_pending_delete_;

  base::RepeatingClosureList workspaces_changed_callbacks_;

  base::ScopedObservation<ProfileBrowserCollection, BrowserCollectionObserver>
      browser_collection_observation_{this};

  base::WeakPtrFactory<WorkspaceService> weak_ptr_factory_{this};
};

// True when |window| belongs to a profile whose workspaces service has put
// it away. Declared again in chromium_src/chrome/browser/ui/
// unload_controller.cc, which cannot include this header.
bool IsWindowPutAwayByWorkspaces(BrowserWindowInterface* window);

#endif  // BRAVE_BROWSER_WORKSPACES_WORKSPACE_SERVICE_H_
