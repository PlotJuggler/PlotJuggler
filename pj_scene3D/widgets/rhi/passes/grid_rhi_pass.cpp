// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "grid_rhi_pass.h"

#include <algorithm>
#include <cstddef>
#include <utility>

#include "pj_scene3d_widgets/scene_look_defaults.h"
#include "pj_tf/tf_buffer.h"

namespace pj::scene3d {
namespace {

constexpr quint32 kMinimumGridBufferBytes = 1024U;
constexpr quint32 kInitialConnectionBufferBytes = 4U * 1024U;
constexpr quint32 kOffsetUniformBytes = 4U * sizeof(float);
constexpr quint32 kGridUniformBytes = 8U * sizeof(float);
// Binding 3 (origin offset and line parameters) of every grid SRB: pipelines built
// on one SRB draw with another only when their layouts match.
constexpr auto kGridStages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;

glm::vec4 opaque(const glm::dvec3& color) {
  return {static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b), 1.0F};
}

}  // namespace

bool GridRhiPass::initialize(const RhiPassSetup& setup) {
  QRhi* rhi = setup.rhi;
  if (rhi == nullptr || setup.view_uniforms == nullptr || setup.annotation_render_mode_uniforms == nullptr ||
      !ensureUniformBuffer(rhi, origin_offset_uniforms_, kGridUniformBytes) ||
      !ensureUniformBuffer(rhi, zero_offset_uniforms_, kOffsetUniformBytes)) {
    return false;
  }
  const std::array<float, 4> zero{};
  setup.updates->updateDynamicBuffer(zero_offset_uniforms_, 0, kOffsetUniformBytes, zero.data());
  setup_ = setup;
  setup_.updates = nullptr;  // the batch is valid only during initialize()
  shader_resources_ = createBindings(
      rhi, {
               QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, setup.view_uniforms),
               QRhiShaderResourceBinding::uniformBuffer(3, kGridStages, origin_offset_uniforms_),
               QRhiShaderResourceBinding::uniformBuffer(
                   8, QRhiShaderResourceBinding::FragmentStage, setup.render_mode_uniforms),
           });
  annotation_shader_resources_ = createBindings(
      rhi, {
               QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, setup.view_uniforms),
               // The connections bind line_pipeline_'s layout: binding 3 has the same stages.
               QRhiShaderResourceBinding::uniformBuffer(3, kGridStages, zero_offset_uniforms_),
               QRhiShaderResourceBinding::uniformBuffer(
                   8, QRhiShaderResourceBinding::FragmentStage, setup.annotation_render_mode_uniforms),
           });
  triangle_pipeline_ = setup.pipelines->add(
      {
          .vertex = loadRhiShader(QStringLiteral(":/scene3d_rhi/grid_cell.vert.qsb")),
          .fragment = loadRhiShader(QStringLiteral(":/scene3d_rhi/grid_cell.frag.qsb")),
          .input_layout = colorVertexLayout(),
          .bindings = shader_resources_,
      },
      setup.part);
  PipelineDesc desc{
      .topology = QRhiGraphicsPipeline::Lines,
      .vertex = loadRhiShader(
          setup.line_segments ? QStringLiteral(":/scene3d_rhi/grid_segment.vert.qsb")
                              : QStringLiteral(":/scene3d_rhi/grid.vert.qsb")),
      .fragment = loadRhiShader(QStringLiteral(":/scene3d_rhi/scene.frag.qsb")),
      .input_layout = setup.line_segments ? lineSegmentLayout() : colorVertexLayout(),
      .bindings = shader_resources_,
  };
  line_pipeline_ = setup.pipelines->add(desc, setup.part);
  desc.blend = annotationAlphaBlend();
  connection_line_pipeline_ = setup.pipelines->add(desc, setup.part);
  return ready();
}

bool GridRhiPass::createShadowReceiver(
    QRhiBuffer* lighting_uniforms, QRhiTexture* shadow_map, QRhiSampler* shadow_sampler,
    ScenePipelineRegistry& registry) {
  if (shadow_pipeline_ != nullptr) {
    return true;
  }
  if (setup_.rhi == nullptr || lighting_uniforms == nullptr || shadow_map == nullptr || shadow_sampler == nullptr) {
    return false;
  }
  shadow_shader_resources_ = createBindings(
      setup_.rhi,
      {
          QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, setup_.view_uniforms),
          QRhiShaderResourceBinding::uniformBuffer(1, QRhiShaderResourceBinding::FragmentStage, lighting_uniforms),
          QRhiShaderResourceBinding::sampledTexture(
              2, QRhiShaderResourceBinding::FragmentStage, shadow_map, shadow_sampler),
          QRhiShaderResourceBinding::uniformBuffer(3, kGridStages, origin_offset_uniforms_),
          QRhiShaderResourceBinding::uniformBuffer(
              8, QRhiShaderResourceBinding::FragmentStage, setup_.render_mode_uniforms),
      });
  PipelineDesc receiver{
      .vertex = loadRhiShader(QStringLiteral(":/scene3d_rhi/grid_cell.vert.qsb")),
      .fragment = loadRhiShader(QStringLiteral(":/scene3d_rhi/grid_cell_shadow.frag.qsb")),
      .input_layout = colorVertexLayout(),
      .bindings = shadow_shader_resources_,
  };
  shadow_pipeline_ = registry.add(receiver, setup_.part, true);
  receiver.depth_write = false;
  ground_pipeline_ = registry.add(receiver, setup_.part, true);
  if (shadow_pipeline_ == nullptr) {
    releaseShadowReceiver(registry);
    return false;
  }
  return true;
}

void GridRhiPass::releaseShadowReceiver(ScenePipelineRegistry& registry) {
  registry.remove(ground_pipeline_);
  ground_pipeline_ = nullptr;
  registry.remove(shadow_pipeline_);
  delete shadow_shader_resources_;
  shadow_pipeline_ = nullptr;
  shadow_shader_resources_ = nullptr;
}

void GridRhiPass::appendSegment(
    std::vector<LineSegment>& out, const glm::vec3& a, const glm::vec3& b, const glm::vec4& color) {
  out.push_back(
      LineSegment{
          {a.x, a.y, a.z, color.r, color.g, color.b, color.a}, {b.x, b.y, b.z, color.r, color.g, color.b, color.a}});
}

void GridRhiPass::build(
    const Settings& settings, const TransformBuffer* tf, const std::string& fixed_frame, PJ::Timepoint time,
    const glm::dvec3& render_origin) {
  const int divisions = std::max(settings.divisions, 1);
  const float cell = settings.extent_m / static_cast<float>(divisions);
  grid_uniforms_ = {static_cast<float>(-render_origin.x),       static_cast<float>(-render_origin.y),
                    static_cast<float>(-render_origin.z),       divisions % 2 == 1 ? 0.5F * cell : 0.0F,
                    static_cast<float>(settings.colors.line.r), static_cast<float>(settings.colors.line.g),
                    static_cast<float>(settings.colors.line.b), cell};

  if (grid_key_ != settings) {
    grid_key_ = settings;
    grid_cells_.clear();
    grid_lines_.clear();
    // One style fills the buffer: line primitives, or cells whose shader draws the lines.
    if (settings.grid_visible && settings.style == GridStyle::kFilledCells) {
      const glm::vec4 tone_a = opaque(settings.colors.tone_a);
      const glm::vec4 tone_b = opaque(settings.colors.tone_b);
      for (const GridVertex& vertex : buildCheckerboardCells(settings.extent_m, settings.divisions)) {
        const glm::vec4& tone = vertex.parity < 0.5F ? tone_a : tone_b;
        grid_cells_.push_back(ColorVertex{vertex.pos.x, vertex.pos.y, vertex.pos.z, tone.r, tone.g, tone.b, tone.a});
      }
    } else if (settings.grid_visible) {
      const glm::vec4 line = opaque(settings.colors.line);
      const std::vector<GridVertex> lines = buildGridLines(settings.extent_m, settings.divisions);
      for (std::size_t index = 0; index + 1 < lines.size(); index += 2) {
        appendSegment(grid_lines_, lines[index].pos, lines[index + 1].pos, line);
      }
    }
    grid_upload_pending_ = true;
    ++grid_build_count_;
  }

  ConnectionKey connection_key{
      settings.connections_visible,
      tf,
      tf != nullptr ? tf->revision() : 0U,
      viewSampling(),
      fixed_frame,
      time,
      render_origin};
  if (connection_key_ != connection_key) {
    connection_key_ = std::move(connection_key);
    connection_lines_.clear();
    if (tf != nullptr && !fixed_frame.empty() && settings.connections_visible) {
      buildTfConnectionSegments(*tf, fixed_frame, time, segments_, render_origin);
      const glm::vec4 color(look::kTfConnectionColor, 1.0F);
      for (const TfConnectionSegment& segment : segments_) {
        appendSegment(connection_lines_, segment.child, segment.parent, color);
      }
    }
    connection_upload_pending_ = true;
    ++connection_build_count_;
  }
}

void GridRhiPass::prepare(const RhiFrameContext& frame, bool shadow_active, const AABB* ground_bounds) {
  ground_visible_ = false;
  if (ground_bounds && ground_bounds->valid && ground_pipeline_) {
    // Camera-relative shadow footprint. No depth write, so data below z=0 remains visible.
    const auto& lo = ground_bounds->min;
    const auto& hi = ground_bounds->max;
    const float z = static_cast<float>(-frame.render_origin.z);
    const auto corner = [z](float x, float y) { return ColorVertex{x, y, z, 0, 0, 0, -1}; };
    const std::array corners{corner(lo.x, lo.y), corner(hi.x, lo.y), corner(hi.x, hi.y),
                             corner(lo.x, lo.y), corner(hi.x, hi.y), corner(lo.x, hi.y)};
    if (!ground_buffer_) {
      ground_buffer_ = frame.rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, sizeof(corners));
      if (ground_buffer_ && !ground_buffer_->create()) {
        delete ground_buffer_;
        ground_buffer_ = nullptr;
      }
    }
    if (ground_buffer_) {
      frame.updates->updateDynamicBuffer(ground_buffer_, 0, sizeof(corners), corners.data());
      ground_visible_ = true;
    }
  }
  receive_shadow_ = shadow_active && shadow_pipeline_ != nullptr;
  frame.updates->updateDynamicBuffer(origin_offset_uniforms_, 0, kGridUniformBytes, grid_uniforms_.data());
  // A failed allocation retries next frame.
  if (grid_upload_pending_) {
    const bool cells = !grid_cells_.empty();
    const auto bytes = static_cast<quint32>(
        cells ? grid_cells_.size() * sizeof(ColorVertex) : grid_lines_.size() * sizeof(LineSegment));
    grid_ready_ = ensureStaticVertexBuffer(frame.rhi, grid_buffer_, grid_capacity_, bytes, kMinimumGridBufferBytes);
    if (grid_ready_) {
      if (bytes != 0) {
        const void* data = cells ? static_cast<const void*>(grid_cells_.data()) : grid_lines_.data();
        PJ::uploadStaticBufferInPieces(frame.updates, grid_buffer_, 0, bytes, data);
      }
      grid_upload_pending_ = false;
    }
  }
  if (connection_upload_pending_) {
    const auto bytes = static_cast<quint32>(connection_lines_.size() * sizeof(LineSegment));
    connections_ready_ =
        ensureVertexBuffer(frame.rhi, connection_buffer_, connection_capacity_, bytes, kInitialConnectionBufferBytes);
    if (connections_ready_) {
      if (bytes != 0) {
        frame.updates->updateDynamicBuffer(connection_buffer_, 0, bytes, connection_lines_.data());
      }
      connection_upload_pending_ = false;
    }
  }
}

void GridRhiPass::submit(
    QRhiCommandBuffer* command_buffer, ScenePass pass, const ScenePipelineRegistry& registry,
    const QRhiViewport& viewport) const {
  if (!ready()) {
    return;
  }
  const auto draw = [&](const ScenePipeline* registered, QRhiShaderResourceBindings* resources, QRhiBuffer* buffer,
                        quint32 count, bool lines) {
    if (buffer == nullptr || count == 0U) {
      return;  // before resolve(): an empty part (the cells of the line style) builds no variant
    }
    QRhiGraphicsPipeline* pipeline = registry.resolve(registered, pass);
    if (pipeline == nullptr) {
      return;
    }
    command_buffer->setGraphicsPipeline(pipeline);
    command_buffer->setViewport(viewport);
    command_buffer->setShaderResources(resources);
    const QRhiCommandBuffer::VertexInput input(buffer, 0);
    command_buffer->setVertexInput(0, 1, &input);
    if (lines) {
      drawLines(*command_buffer, count, setup_.line_segments);
    } else {
      command_buffer->draw(count);
    }
  };
  if (ground_visible_) {
    draw(ground_pipeline_, shadow_shader_resources_, ground_buffer_, 6, false);
  }
  if (grid_ready_) {
    const bool shadowed =
        receive_shadow_ && !grid_cells_.empty() && registry.resolve(shadow_pipeline_, pass) != nullptr;
    draw(
        shadowed ? shadow_pipeline_ : triangle_pipeline_, shadowed ? shadow_shader_resources_ : shader_resources_,
        grid_buffer_, static_cast<quint32>(grid_cells_.size()), false);
    draw(line_pipeline_, shader_resources_, grid_buffer_, static_cast<quint32>(2U * grid_lines_.size()), true);
  }
  // Only the HDR target carries the data/annotation split in its alpha: the
  // direct pass and the depth replay's coverage draw the connections like grid lines.
  if (connections_ready_) {
    draw(
        pass == ScenePass::kHdrColor ? connection_line_pipeline_ : line_pipeline_, annotation_shader_resources_,
        connection_buffer_, static_cast<quint32>(2U * connection_lines_.size()), true);
  }
}

void GridRhiPass::release() {
  delete shadow_shader_resources_;
  delete annotation_shader_resources_;
  delete shader_resources_;
  delete ground_buffer_;
  ground_buffer_ = nullptr;
  ground_visible_ = false;
  ground_pipeline_ = nullptr;
  delete grid_buffer_;
  delete connection_buffer_;
  delete origin_offset_uniforms_;
  delete zero_offset_uniforms_;
  shadow_pipeline_ = nullptr;
  shadow_shader_resources_ = nullptr;
  connection_line_pipeline_ = nullptr;
  line_pipeline_ = nullptr;
  triangle_pipeline_ = nullptr;
  annotation_shader_resources_ = nullptr;
  shader_resources_ = nullptr;
  grid_buffer_ = nullptr;
  connection_buffer_ = nullptr;
  origin_offset_uniforms_ = nullptr;
  zero_offset_uniforms_ = nullptr;
  grid_capacity_ = 0;
  connection_capacity_ = 0;
  grid_ready_ = false;
  connections_ready_ = false;
  grid_upload_pending_ = true;
  connection_upload_pending_ = true;
  grid_key_.reset();
  connection_key_.reset();
  receive_shadow_ = false;
  setup_ = {};
}

}  // namespace pj::scene3d
