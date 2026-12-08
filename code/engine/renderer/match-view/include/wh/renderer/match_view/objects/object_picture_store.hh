// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's per-object text pictures: the labels WA.exe gives
// each object a text object of its own for.
#pragma once

#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/objects/object_view.hh>
#include <wh/renderer/match_view/weapons/projectile_draw.hh>
#include <wh/renderer/match_view/worms/worm_tags.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/stage/object_id.hh>

namespace wh::renderer::match_view {

// A worm's own pictures: its five texts and the box its weapon's icon pops up
// in (30 by 30).
class WormPictures : public WormTextPictures {
public:
    [[nodiscard]] virtual renderer::IndexedSurface& icon_box() = 0;
    [[nodiscard]] virtual renderer::ImageId icon_box_image() = 0;
};

// The text pictures an object keeps for itself: a mine's fuse label, a shot's
// fuse and distance, a worm's. Each object has its own, so two drawn in one
// frame do not share a picture. MatchView forgets an object's once it has left
// the match.
class ObjectPictureStore {
public:
    virtual ~ObjectPictureStore() = default;
    [[nodiscard]] virtual ObjectPictures& objects(sim::ObjectId id) = 0;
    [[nodiscard]] virtual ProjectilePictures& projectiles(sim::ObjectId id) = 0;
    [[nodiscard]] virtual WormPictures& worms(sim::ObjectId id) = 0;
    virtual void forget(sim::ObjectId id) = 0;

protected:
    ObjectPictureStore() = default;
    ObjectPictureStore(const ObjectPictureStore&) = default;
    ObjectPictureStore(ObjectPictureStore&&) = default;
    ObjectPictureStore& operator=(const ObjectPictureStore&) = default;
    ObjectPictureStore& operator=(ObjectPictureStore&&) = default;
};

}  // namespace wh::renderer::match_view
