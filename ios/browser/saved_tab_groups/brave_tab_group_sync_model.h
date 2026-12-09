// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_SAVED_TAB_GROUPS_BRAVE_TAB_GROUP_SYNC_MODEL_H_
#define BRAVE_IOS_BROWSER_SAVED_TAB_GROUPS_BRAVE_TAB_GROUP_SYNC_MODEL_H_

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// One saved tab in a remote group. `syncTabID` is this device's id when the
// tab already exists here, and `0` when it does not. Swift writes the id it
// kept or minted.
NS_SWIFT_NAME(TabGroupSyncRemoteTab)
OBJC_EXPORT
@interface BraveTabGroupSyncRemoteTab : NSObject

@property(nonatomic, readonly, copy) NSUUID* savedTabID;
@property(nonatomic, readonly, copy) NSString* title;
@property(nonatomic, readonly, copy, nullable) NSURL* URL;
@property(nonatomic) int32_t syncTabID;

- (instancetype)initWithSavedTabID:(NSUUID*)savedTabID
                             title:(NSString*)title
                               URL:(nullable NSURL*)URL
                         syncTabID:(int32_t)syncTabID NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

@end

// Local tab groups the sync delegate reads, and the window changes it applies.
// Swift installs one before the profile is created.
NS_SWIFT_NAME(TabGroupSyncLocalModel)
OBJC_EXPORT
@protocol BraveTabGroupSyncLocalModel <NSObject>

// Every saved group, in display order.
- (NSArray<NSUUID*>*)localGroupIDs;

- (NSString*)titleForGroupID:(NSUUID*)groupID;
// Chromium `TabGroupColorId`. Unknown values are grey.
- (int16_t)colorForGroupID:(NSUUID*)groupID;
- (BOOL)isCollapsedForGroupID:(NSUUID*)groupID;

// Ordered `LocalTabID`s. `0` is omitted.
- (NSArray<NSNumber*>*)syncTabIDsForGroupID:(NSUUID*)groupID;
- (NSString*)titleForSyncTabID:(int32_t)syncTabID;
- (nullable NSURL*)URLForSyncTabID:(int32_t)syncTabID;

// Selected regular tabs across windows. `0` is omitted.
- (NSArray<NSNumber*>*)selectedSyncTabIDs;

// `YES` enters a pause and `NO` leaves one. Pauses nest.
- (void)setLocalObservationPaused:(BOOL)paused
    NS_SWIFT_NAME(setLocalObservationPaused(_:));
- (BOOL)isLocalObservationPaused NS_SWIFT_NAME(isLocalObservationPaused());

// The front regular window. Tabs are created unloaded, in `tabs` order.
// Returns nil when no window can take the group. Writes each tab's sync id.
- (nullable NSUUID*)
    createRemoteGroupWithTitle:(NSString*)title
                         color:(int16_t)color
                          tabs:(NSArray<BraveTabGroupSyncRemoteTab*>*)tabs
    NS_SWIFT_NAME(createRemoteGroup(title:color:tabs:));

// The window that already has `groupID`. No-op when that window is not open.
// Writes the sync id of a tab this call created.
- (void)updateRemoteGroupWithID:(NSUUID*)groupID
                          title:(NSString*)title
                          color:(int16_t)color
                           tabs:(NSArray<BraveTabGroupSyncRemoteTab*>*)tabs
    NS_SWIFT_NAME(updateRemoteGroup(groupID:title:color:tabs:));

// `ungroup` keeps the tabs. Otherwise the group's tabs are closed.
- (void)closeRemoteGroupWithID:(NSUUID*)groupID
                       ungroup:(BOOL)ungroup
    NS_SWIFT_NAME(closeRemoteGroup(groupID:ungroup:));

@end

NS_SWIFT_NAME(TabGroupSyncLocalModels)
OBJC_EXPORT
@interface BraveTabGroupSyncLocalModels : NSObject

+ (void)setSharedModel:(nullable id<BraveTabGroupSyncLocalModel>)model;
+ (nullable id<BraveTabGroupSyncLocalModel>)sharedModel;

@end

NS_ASSUME_NONNULL_END

#endif  // BRAVE_IOS_BROWSER_SAVED_TAB_GROUPS_BRAVE_TAB_GROUP_SYNC_MODEL_H_
