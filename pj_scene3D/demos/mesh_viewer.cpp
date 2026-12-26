// SPDX-License-Identifier: MPL-2.0
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QShortcut>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "passes/grid_rhi_pass.h"
#include "passes/point_rhi_pass.h"
#include "pj_base/builtin/point_cloud_codec.hpp"
#include "pj_runtime/SessionManager.h"
#include "pj_scene3d_widgets/layers/pointcloud_layer.h"
#include "pj_scene3d_widgets/layers/robot_model_layer.h"
#include "pj_widgets/FileDialog.h"
#include "scene_view_test_access.h"
#include "scene_view_widget_rhi_quality_p.h"
#include "ui_mesh_viewer.h"
#include "urdf_package_resolver.h"

using namespace Qt::StringLiterals;
using namespace pj::scene3d;

namespace {
constexpr char kFloor[] = "viewer_ground";
const auto kTime = PJ::fromRaw(100);

// A continuous terrain, steps and curved objects with real depth discontinuities.
// The source order is a regular raster, deliberately challenging for decimation.
std::unique_ptr<PointCloudLayer> makeCloud(const Scene3DLayerContext& ctx) {
  PJ::sdk::PointCloud cloud;
  cloud.frame_id = kFloor;
  cloud.timestamp_ns = 100;
  using DT = PJ::sdk::PointField::Datatype;
  cloud.fields = {{"x", 0, DT::kFloat32, 1}, {"y", 4, DT::kFloat32, 1}, {"z", 8, DT::kFloat32, 1}};
  constexpr int width = 1200;
  constexpr int height = 900;
  std::vector<float> xyz;
  xyz.reserve(width * height * 4);
  std::array<float, width> previous_row{};
  for (int j = 0; j < height; ++j) {
    float left = 0;
    for (int i = 0; i < width; ++i) {
      const float x = static_cast<float>(i) * 0.005F - 3.0F;
      const float y = static_cast<float>(j) * 0.005F - 2.25F;
      float z = 0.11F * std::sin(3 * x) * std::cos(2 * y);
      if (x > 0.1F && x < 2.4F && std::abs(y) < 1.1F) {
        z = 0.23F + 0.19F * std::floor((y + 1.1F) * 2.5F);
      }
      const float r = std::hypot(x + 1.2F, y);
      if (r < 1.0F) {
        z = 0.25F + std::sqrt(1.0F - r * r);
      }
      xyz.insert(xyz.end(), {x, y, z});
      const auto wall = [&](float adjacent) {
        if (std::abs(z - adjacent) < 0.02F) {
          return;
        }
        for (float h = std::min(z, adjacent) + 0.005F; h < std::max(z, adjacent); h += 0.005F) {
          xyz.insert(xyz.end(), {x, y, h});
        }
      };
      if (i) {
        wall(left);
      }
      if (j) {
        wall(previous_row[i]);
      }
      left = previous_row[i] = z;
    }
  }
  cloud.width = static_cast<uint32_t>(xyz.size() / 3);
  cloud.height = 1;
  cloud.point_step = 12;
  cloud.row_step = cloud.width * cloud.point_step;
  cloud.data = PJ::Span<const uint8_t>(reinterpret_cast<const uint8_t*>(xyz.data()), xyz.size() * sizeof(float));
  auto& session = *ctx.session;
  const auto dataset =
      session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "Terrain", .time_domain_id = 0});
  if (!dataset) {
    return {};
  }
  const auto topic = session.objectStore().registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = *dataset,
          .topic_name = "/terrain",
          .metadata_json = R"({"builtin_object_type":"PointCloud"})"});
  if (!topic || !session.objectStore().pushOwned(*topic, 100, PJ::serializePointCloud(cloud))) {
    return {};
  }
  auto layer = std::make_unique<PointCloudLayer>(*topic, u"Terrain"_s, PJ::sdk::BuiltinObjectType::kPointCloud);
  if (!layer->attach(ctx)) {
    return {};
  }
  layer->setShape(PointShape::kPoint);
  layer->setSizePixels(2.5F);
  layer->setColorType(PointColorType::kSolid);
  layer->setSolidColor(QColor("#4DA6B3"));
  layer->setTrackerTime(kTime);
  return layer;
}

AABB robotBounds(const RobotModelLayer& robot, const TransformBuffer& tf, const std::string& root) {
  AABB box;
  for (const auto& draw : robot.modelDrawCalls()) {
    if (draw.group == ModelDrawGroup::kCollision) {
      continue;
    }
    const auto mesh = robot.modelMeshes().find(draw.mesh_key);
    if (mesh == robot.modelMeshes().end() || !mesh->second) {
      continue;
    }
    glm::dmat4 matrix = draw.model;
    if (draw.frame_id != root) {
      auto pose = tf.tryLookupTransform(root, draw.frame_id, kTime, pj::tf::Clock::kEntry);
      if (!pose) {
        continue;
      }
      matrix = pose->matrix() * matrix;
    }
    for (const auto& v : mesh->second->vertices) {
      expandAABB(box, glm::vec3(matrix * glm::dvec4(v.position, 1.0)));
    }
  }
  return box;
}

bool savePair(const QDir& dir, const QImage& before, const QImage& after) {
  QSaveFile first(dir.filePath(u"before.png"_s));
  QSaveFile second(dir.filePath(u"after.png"_s));
  return dir.mkpath(u"."_s) && first.open(QIODevice::WriteOnly) && second.open(QIODevice::WriteOnly) &&
         before.save(&first, "PNG") && after.save(&second, "PNG") && first.commit() && second.commit();
}

void capture(Ui::MeshViewer& ui, const QString& dir, bool quit) {
  const auto selected = SceneViewTestAccess::effects(*ui.view);
  const bool hud = ui.view->showPerfHud();
  ui.controls->setEnabled(false);
  ui.view->setEnabled(false);
  ui.view->setShowPerfHud(false);
  SceneViewTestAccess::setEffects(*ui.view, SceneViewTestAccess::kNoEffects);
  ui.view->grabPresentedFrame([&ui, dir, selected, hud, quit](const QImage& before) {
    const bool drawn = !SceneViewTestAccess::lastSubmittedLayerIds(*ui.view).empty();
    const auto full = SceneViewTestAccess::pointPass(*ui.view).submittedPoints();
    SceneViewTestAccess::setEffects(*ui.view, selected);
    ui.view->grabPresentedFrame([&ui, dir, before, hud, quit, full, drawn](const QImage& after) {
      const auto effects = SceneViewTestAccess::effects(*ui.view);
      const auto active = [&](SceneViewTestAccess::Stage stage) {
        return SceneViewTestAccess::stage(*ui.view, stage).last_active;
      };
      const bool available =
          (!(effects.cloud_edl || effects.preserve_colors) || active(SceneViewTestAccess::Stage::kHdr)) &&
          (!effects.ground ||
           (active(SceneViewTestAccess::Stage::kShadow) &&
            SceneViewTestAccess::gridPass(*ui.view).groundShadowReady(SceneViewTestAccess::pipelines(*ui.view))));
      const bool ok = available && drawn && !SceneViewTestAccess::lastSubmittedLayerIds(*ui.view).empty() &&
                      !before.isNull() && before.size() == after.size() && savePair(QDir(dir), before, after);
      QString message = available ? u"Capture failed"_s : u"Requested rendering stage unavailable"_s;
      if (ok) {
        message = u"Saved %1"_s.arg(dir);
        if (full > 0) {
          message += u"\nPoints %1 → %2"_s.arg(full).arg(SceneViewTestAccess::pointPass(*ui.view).submittedPoints());
        }
      }
      qInfo().noquote() << message << ui.view->renderingWarning();
      ui.status->setText(message);
      ui.view->setShowPerfHud(hud);
      ui.view->setEnabled(true);
      ui.controls->setEnabled(true);
      if (quit) {
        QCoreApplication::exit(ok ? 0 : 1);
      }
    });
  });
}
}  // namespace

int main(int argc, char** argv) {
  if (!qEnvironmentVariableIsSet("PJ_SCENE3D_SOFTWARE_HDR")) {
    qputenv("PJ_SCENE3D_SOFTWARE_HDR", "1");
  }
  QApplication app(argc, argv);
  QCommandLineParser args;
  args.setApplicationDescription(u"Inspect a robot at its URDF joint origins or compare a synthetic point cloud."_s);
  args.addHelpOption();
  args.addPositionalArgument(u"robot"_s, u"Path to a local URDF"_s, u"[robot.urdf]"_s);
  args.addOption({u"cloud"_s, u"Show the terrain point cloud"_s});
  args.addOption({u"field"_s, u"Colour terrain by elevation"_s});
  args.addOption({u"root"_s, u"Robot package search root"_s, u"path"_s});
  args.addOption({u"compare"_s, u"Save before.png and after.png and exit"_s, u"directory"_s});
  args.addOption({u"only"_s, u"Enable one effect (studio, ground, edl, colors, lod)"_s, u"effect"_s});
  args.process(app);
  const QString dir = args.value(u"compare"_s);
  const bool cloud = args.isSet(u"cloud"_s);
  if (args.positionalArguments().size() > (cloud ? 0 : 1) || (!cloud && args.isSet(u"field"_s))) {
    args.showHelp(1);
  }
  QString path = args.positionalArguments().value(0);
  if (!cloud && path.isEmpty()) {
    if (!dir.isEmpty()) {
      args.showHelp(1);
    }
    path = PJ::FileDialog::getOpenFileName(nullptr, u"Open robot"_s, {}, u"Robot descriptions (*.urdf *.xml)"_s);
    if (path.isEmpty()) {
      return 0;
    }
  }
  PJ::SessionManager session;
  UrdfPackageResolver resolver;
  if (args.isSet(u"root"_s)) {
    resolver.addSearchRoot(args.value(u"root"_s));
  }
  Scene3DLayerContext ctx;
  ctx.session = &session;
  ctx.tf_buffer = std::make_shared<TransformBuffer>(TransformBuffer::kKeepAll);
  std::unique_ptr<PointCloudLayer> points;
  std::unique_ptr<RobotModelLayer> robot;
  QWidget window;
  Ui::MeshViewer ui;
  ui.setupUi(&window);
  ui.layout->setStretch(0, 1);
  auto* view = ui.view;
  view->setTransformBuffer(ctx.tf_buffer);
  view->setAxesVisible(false);
  view->setTfConnectionsVisible(false);
  std::string floor_frame = kFloor;
  view->setTrackerTime(kTime);
  view->meshShadingParams().collisions_visible = false;
  ui.source->setText(QFileInfo(path).fileName());
  AABB bounds;
  std::string root;
  if (cloud) {
    points = makeCloud(ctx);
    if (!points || !points->sourceBounds()) {
      qCritical("Could not load terrain");
      return 1;
    }
    if (args.isSet(u"field"_s)) {
      points->setColorType(PointColorType::kField);
      points->setColorField(u"z"_s);
    }
    ui.source->setText(u"Terrain · %L1 points"_s.arg(points->pointCount()));
    bounds = *points->sourceBounds();
    view->setLayers({points.get()});
  } else {
    robot = std::make_unique<RobotModelLayer>(PJ::ObjectTopicId{.id = 1}, u"Robot"_s);
    robot->setPackageResolver(&resolver);
    robot->setSourceFile({});
    if (!robot->attach(ctx)) {
      return 1;
    }
    robot->setSourceFile(QFileInfo(path).absoluteFilePath());
    if (!robot->robotModel()) {
      qCritical().noquote() << robot->statusText();
      return 1;
    }
    const auto& model = *robot->robotModel();
    while (std::any_of(
        model.links.begin(), model.links.end(), [&](const auto& link) { return link.name == floor_frame; })) {
      floor_frame += '_';
    }
    root = model.root_link;
    for (const auto& link : model.links) {
      if (std::none_of(
              model.joints.begin(), model.joints.end(), [&](const auto& joint) { return joint.child == link.name; })) {
        root = link.name;
        break;
      }
    }
    for (const auto& j : model.joints) {
      if (!ctx.tf_buffer->setTransform({kTime, j.parent, j.child, {j.origin_xyz, rpyToQuat(j.origin_rpy)}})) {
        return 1;
      }
    }
    view->setLayers({robot.get()});
    QObject::connect(robot.get(), &Scene3DLayer::repaintRequested, view, &SceneViewWidget::invalidateContent);
  }
  view->setFixedFrame(floor_frame);
  ui.studio->setVisible(!cloud);
  ui.ground->setVisible(!cloud);
  ui.edl->setVisible(cloud);
  ui.colors->setVisible(cloud);
  ui.lod->setVisible(cloud);
  const QString only = args.value(u"only"_s);
  if (!only.isEmpty()) {
    auto* effect = ui.controls->findChild<QCheckBox*>(only);
    if (!effect || effect->isHidden() || effect == ui.hud || effect == ui.grid || effect == ui.adaptive) {
      args.showHelp(1);
    }
    for (auto* box : ui.controls->findChildren<QCheckBox*>()) {
      box->setChecked(box == effect);
    }
  }
  const auto update = [&] {
    view->setGridVisible(ui.grid->isChecked());
    view->setShowPerfHud(ui.hud->isChecked());
    auto effects = SceneViewTestAccess::kNoEffects;
    if (ui.preview->isChecked()) {
      effects.studio = !cloud && ui.studio->isChecked();
      effects.ground = !cloud && ui.ground->isChecked();
      effects.cloud_edl = cloud && ui.edl->isChecked();
      effects.preserve_colors = cloud && ui.colors->isChecked();
      effects.spatial_lod = cloud && ui.lod->isChecked();
      effects.adaptive = ui.adaptive->isChecked();
    }
    SceneViewTestAccess::setEffects(*view, effects);
  };
  for (auto* box : ui.controls->findChildren<QCheckBox*>()) {
    QObject::connect(box, &QCheckBox::toggled, view, update);
  }
  QObject::connect(ui.preview, &QPushButton::toggled, view, update);
  QShortcut shortcut(QKeySequence(Qt::Key_Space), &window);
  QObject::connect(&shortcut, &QShortcut::activated, ui.preview, [&] {
    if (ui.preview->isEnabled()) {
      ui.preview->toggle();
    }
  });
  update();
  const auto fit = [&] {
    view->setSceneBounds(bounds);
    auto state = view->camera().state();
    state.focal = aabbCenter(bounds);
    const float diagonal = aabbDiagonal(bounds);
    const bool tall = bounds.max.z - bounds.min.z > 0.75F * diagonal;
    state.radius = diagonal * (cloud ? 1.18F : tall ? 1.65F : 1.38F);
    state.focal.z -= (cloud ? 0.095F : tall ? 0.0F : 0.055F) * diagonal;
    state.azimuth = glm::radians(cloud ? -59.0F : -53.0F);
    state.elevation = glm::radians(cloud ? 32.0F : 18.0F);
    view->camera().adoptState(state);
    view->invalidateContent();
  };
  QObject::connect(ui.fit, &QPushButton::clicked, view, fit);
  QObject::connect(ui.save, &QPushButton::clicked, view, [&] {
    const auto folder = PJ::FileDialog::getExistingDirectory(&window, u"Save comparison"_s);
    if (folder.isEmpty()) {
      return;
    }
    QTemporaryDir output(QDir(folder).filePath(u"comparison-XXXXXX"_s));
    if (!output.isValid()) {
      ui.status->setText(output.errorString());
      return;
    }
    output.setAutoRemove(false);
    ui.preview->setChecked(true);
    capture(ui, output.path(), false);
  });
  if (!dir.isEmpty()) {
    ui.controls->hide();
    view->setFixedSize(1100, 760);
  }
  ui.controls->setEnabled(false);
  window.resize(1360, 800);
  window.show();
  QMetaObject::Connection pending;
  const auto ready = [&] {
    if (robot) {
      ui.status->setText(robot->statusText());
      if (robot->loadedMeshCount() + robot->missingMeshCount() < robot->totalMeshCount()) {
        return;
      }
      bounds = robotBounds(*robot, *ctx.tf_buffer, root);
      if (!bounds.valid || (!dir.isEmpty() && robot->missingMeshCount() > 0)) {
        qCritical().noquote() << robot->statusText();
        app.exit(1);
        return;
      }
      const float lift = -bounds.min.z;
      if (!ctx.tf_buffer->setTransform({kTime, floor_frame, root, {{0, 0, lift}, {1, 0, 0, 0}}})) {
        app.exit(1);
        return;
      }
      bounds.min.z += lift;
      bounds.max.z += lift;
    }
    QObject::disconnect(pending);
    ui.controls->setEnabled(true);
    fit();
    if (!dir.isEmpty()) {
      capture(ui, dir, true);
    }
  };
  if (robot && robot->loadedMeshCount() + robot->missingMeshCount() < robot->totalMeshCount()) {
    pending = QObject::connect(robot.get(), &RobotModelLayer::meshLoadStatusChanged, view, ready);
  } else {
    QTimer::singleShot(0, view, ready);
  }
  if (!dir.isEmpty()) {
    QTimer::singleShot(30000, &app, [] {
      qCritical("Capture timed out");
      QCoreApplication::exit(1);
    });
  }
  return app.exec();
}
