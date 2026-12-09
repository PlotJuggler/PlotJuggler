// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "pj_runtime/TfRunner.h"

#include <algorithm>
#include <utility>

#include "pj_runtime/DerivedTopics.h"

namespace PJ {

TfRunner::TfRunner(
    ObjectStore& store, const RecipeGraph& graph, GridRunner& runner, Hooks hooks, MaterializeQueue* queue)
    : store_(store),
      graph_(graph),
      runner_(runner),
      hooks_(std::move(hooks)),
      owned_queue_(queue == nullptr ? std::make_unique<MaterializeQueue>() : nullptr),
      queue_(queue != nullptr ? *queue : *owned_queue_) {
  lane_ = queue_.registerLane([this](const std::string& key) { return submit(key); });
}

TfRunner::~TfRunner() {
  for (auto& [key, entry] : nodes_) {
    runner_.cancel(entry.chunk);
  }
}

bool TfRunner::hasTransforms(const RecipeGraph::Node& node) {
  return std::ranges::any_of(node.recipe.outputs, [](const scripting::OutputSpec& output) {
    return output.type == scripting::OutputType::kObject &&
           output.object_type == sdk::BuiltinObjectType::kFrameTransforms;
  });
}

std::vector<ObjectTopicId> TfRunner::topicIdsOf(const Entry& entry) {
  std::vector<ObjectTopicId> ids;
  ids.reserve(entry.outputs.size());
  for (const Output& output : entry.outputs) {
    ids.push_back(output.topic);
  }
  return ids;
}

Status TfRunner::check(const RecipeGraph::Node& node, Span<const ObjectTopicId> sibling_topics) const {
  if (!hasTransforms(node)) {
    return okStatus();
  }
  const std::string key = node.recipe.key();
  std::vector<ObjectTopicId> own_topics(sibling_topics.begin(), sibling_topics.end());
  for (const auto* held : {&nodes_, &parked_}) {
    if (const auto found = held->find(key); found != held->end() && found->second.dataset == node.dataset) {
      for (const Output& out : found->second.outputs) {
        own_topics.push_back(out.topic);
      }
    }
  }
  const std::string expected_meta = derivedTopicMetadata(sdk::BuiltinObjectType::kFrameTransforms);
  for (const scripting::OutputSpec& spec : node.recipe.outputs) {
    if (spec.type != scripting::OutputType::kObject || spec.object_type != sdk::BuiltinObjectType::kFrameTransforms) {
      continue;
    }
    const std::string name = key + "/" + spec.name;
    const std::optional<ObjectTopicId> taken = store_.findTopic(node.dataset, name);
    if (taken && std::ranges::find(own_topics, *taken) == own_topics.end() &&
        store_.descriptor(*taken).metadata_json != expected_meta) {
      return unexpected("on-demand: cannot register '" + name + "': a topic of another kind holds the name");
    }
  }
  return okStatus();
}

std::vector<ObjectTopicId> TfRunner::retireConflicting(const RecipeGraph::Node& node) {
  const std::string key = node.recipe.key();
  std::vector<ObjectTopicId> retired;
  for (auto* held : {&nodes_, &parked_}) {
    const auto found = held->find(key);
    if (found == held->end() || found->second.dataset != node.dataset) {
      continue;
    }
    Entry& entry = found->second;
    bool touched = false;
    for (auto it = entry.outputs.begin(); it != entry.outputs.end();) {
      const bool claimed_non_tf = std::ranges::any_of(node.recipe.outputs, [&](const scripting::OutputSpec& spec) {
        return spec.type == scripting::OutputType::kObject &&
               spec.object_type != sdk::BuiltinObjectType::kFrameTransforms && spec.name == it->name;
      });
      if (!claimed_non_tf) {
        ++it;
        continue;
      }
      if (!touched) {
        queue_.erase(lane_, key);
        cancel(entry);
        touched = true;
      }
      store_.removeTopic(it->topic);
      retired.push_back(it->topic);
      it = entry.outputs.erase(it);
    }
  }
  return retired;
}

Expected<std::vector<ObjectTopicId>> TfRunner::install(const RecipeGraph::Node& node) {
  const std::string key = node.recipe.key();
  queue_.erase(lane_, key);
  std::optional<Entry> previous;
  bool from_parked = false;
  for (auto* held : {&nodes_, &parked_}) {
    if (auto found = held->find(key); found != held->end()) {
      cancel(found->second);
      previous = std::move(found->second);
      from_parked = (held == &parked_);
      held->erase(found);
    }
  }
  std::vector<ObjectTopicId> retired;
  if (!hasTransforms(node)) {
    if (previous) {
      const DatasetId prev_dataset = previous->dataset;
      for (const Output& old : previous->outputs) {
        store_.removeTopic(old.topic);
        retired.push_back(old.topic);
      }
      if (hooks_.transforms_rebuilt) {
        hooks_.transforms_rebuilt(prev_dataset);
      }
    }
    queue_.schedule();
    return retired;
  }

  std::vector<Output> unused = previous ? previous->outputs : std::vector<Output>{};
  const bool same_dataset = previous && previous->dataset == node.dataset;
  std::vector<Output> outputs;
  std::vector<ObjectTopicId> kept_topics;
  const std::string meta = derivedTopicMetadata(sdk::BuiltinObjectType::kFrameTransforms);
  for (const scripting::OutputSpec& spec : node.recipe.outputs) {
    if (spec.type != scripting::OutputType::kObject || spec.object_type != sdk::BuiltinObjectType::kFrameTransforms) {
      continue;
    }
    Output output{spec.name, {}};
    const auto match =
        std::ranges::find_if(unused, [&](const Output& old) { return same_dataset && old.name == output.name; });
    if (match != unused.end()) {
      output.topic = match->topic;
      kept_topics.push_back(output.topic);
      unused.erase(match);
    }
    outputs.push_back(std::move(output));
  }

  std::string failure;
  std::vector<ObjectTopicId> newly_registered;
  for (Output& output : outputs) {
    if (output.topic != ObjectTopicId{}) {
      continue;
    }
    const std::string name = key + "/" + output.name;
    const bool existed = store_.findTopic(node.dataset, name).has_value();
    auto topic = store_.findOrRegisterTopic({node.dataset, name, meta});
    if (topic) {
      output.topic = *topic;
      if (!existed) {
        newly_registered.push_back(*topic);
      }
      // During dataset merge ObjectStore reparented the previous topic onto the anchor, preserving its id.
      if (const auto reparented = std::ranges::find(unused, *topic, &Output::topic); reparented != unused.end()) {
        kept_topics.push_back(*topic);
        unused.erase(reparented);
      }
    } else {
      failure = "on-demand: cannot register '" + name + "': " + topic.error();
    }
  }
  if (!failure.empty()) {
    for (const ObjectTopicId topic : newly_registered) {
      store_.removeTopic(topic);
    }
    if (previous) {
      (from_parked ? parked_ : nodes_).insert_or_assign(key, std::move(*previous));
      if (!from_parked) {
        enqueue(key);
      }
    }
    queue_.schedule();
    return unexpected(std::move(failure));
  }

  for (const Output& old : unused) {
    store_.removeTopic(old.topic);
    retired.push_back(old.topic);
  }
  clearObjectTopics(store_, kept_topics);

  Entry entry;
  entry.dataset = node.dataset;
  entry.pinned_t = node.recipe.pinned_t;
  entry.outputs = std::move(outputs);
  nodes_.insert_or_assign(key, std::move(entry));
  if (previous && hooks_.transforms_rebuilt) {
    hooks_.transforms_rebuilt(previous->dataset);
  }
  pump(key);
  return retired;
}

std::vector<ObjectTopicId> TfRunner::remove(std::string_view key) {
  queue_.erase(lane_, key);
  std::vector<ObjectTopicId> retired;
  std::unordered_set<DatasetId> rebuilt;
  for (auto* held : {&nodes_, &parked_}) {
    if (const auto found = held->find(key); found != held->end()) {
      cancel(found->second);
      rebuilt.insert(found->second.dataset);
      for (const Output& output : found->second.outputs) {
        store_.removeTopic(output.topic);
        retired.push_back(output.topic);
      }
      held->erase(found);
    }
  }
  if (hooks_.transforms_rebuilt) {
    for (const DatasetId dataset : rebuilt) {
      hooks_.transforms_rebuilt(dataset);
    }
  }
  queue_.schedule();
  return retired;
}

void TfRunner::park(std::string_view key) {
  queue_.erase(lane_, key);
  if (const auto found = nodes_.find(key); found != nodes_.end()) {
    cancel(found->second);
    parked_.insert_or_assign(found->first, std::move(found->second));
    nodes_.erase(found);
  }
  queue_.schedule();
}

std::vector<ObjectTopicId> TfRunner::sweepParked() {
  std::vector<ObjectTopicId> retired;
  std::unordered_set<DatasetId> rebuilt;
  for (auto& [key, entry] : std::exchange(parked_, {})) {
    (void)key;
    rebuilt.insert(entry.dataset);
    for (const Output& output : entry.outputs) {
      store_.removeTopic(output.topic);
      retired.push_back(output.topic);
    }
  }
  if (hooks_.transforms_rebuilt) {
    for (const DatasetId dataset : rebuilt) {
      hooks_.transforms_rebuilt(dataset);
    }
  }
  return retired;
}

void TfRunner::invalidate(std::string_view key) {
  const auto found = nodes_.find(key);
  if (found == nodes_.end()) {
    return;
  }
  const std::string key_copy = found->first;
  Entry& entry = found->second;
  const DatasetId dataset = entry.dataset;
  queue_.erase(lane_, key);
  cancel(entry);
  clearObjectTopics(store_, topicIdsOf(entry));
  entry.watermark.reset();
  entry.seen = {};
  entry.state = {};
  entry.last_publish = {};
  entry.dirty = false;
  entry.unpublished_writes = false;
  if (hooks_.transforms_rebuilt) {
    hooks_.transforms_rebuilt(dataset);
  }
  pump(key_copy);
}

void TfRunner::suspend(DatasetId dataset) {
  ++holds_[dataset];
  bool cleared = false;
  for (auto& [key, entry] : nodes_) {
    if (entry.dataset != dataset) {
      continue;
    }
    queue_.erase(lane_, key);
    cancel(entry);
    clearObjectTopics(store_, topicIdsOf(entry));
    entry.watermark.reset();
    entry.seen = {};
    entry.state = {};
    entry.last_publish = {};
    entry.dirty = false;
    entry.unpublished_writes = false;
    cleared = true;
  }
  if (cleared && hooks_.transforms_rebuilt) {
    hooks_.transforms_rebuilt(dataset);
  }
  queue_.schedule();
}

void TfRunner::resume(DatasetId dataset) {
  const auto held = holds_.find(dataset);
  if (held == holds_.end() || --held->second > 0) {
    return;
  }
  holds_.erase(held);
  for (auto& [key, entry] : nodes_) {
    if (entry.dataset == dataset) {
      enqueue(key);
    }
  }
  queue_.schedule();
}

void TfRunner::appendLive(DatasetId dataset) {
  live_.insert(dataset);
  for (auto& [key, entry] : nodes_) {
    if (entry.dataset == dataset && (!entry.pinned_t || entry.state.entries == 0)) {
      enqueue(key);
    }
  }
  queue_.schedule();
}

void TfRunner::endLive(DatasetId dataset) {
  if (live_.erase(dataset) == 0) {
    return;
  }
  for (auto& [key, entry] : nodes_) {
    if (entry.dataset == dataset && (!entry.pinned_t || entry.state.entries == 0)) {
      enqueue(key);
    }
  }
  queue_.schedule();
}

bool TfRunner::has(std::string_view key) const {
  return nodes_.contains(key);
}

std::optional<TfRunner::State> TfRunner::state(std::string_view key) const {
  const auto found = nodes_.find(key);
  return found != nodes_.end() ? std::optional<State>{found->second.state} : std::nullopt;
}

std::vector<ObjectTopicId> TfRunner::topicsOf(std::string_view key) const {
  const auto found = nodes_.find(key);
  return found != nodes_.end() ? topicIdsOf(found->second) : std::vector<ObjectTopicId>{};
}

std::vector<ObjectTopicId> TfRunner::allTopicsOf(std::string_view key) const {
  std::vector<ObjectTopicId> ids;
  for (const auto* held : {&nodes_, &parked_}) {
    if (const auto found = held->find(key); found != held->end()) {
      for (const Output& output : found->second.outputs) {
        ids.push_back(output.topic);
      }
    }
  }
  return ids;
}

std::optional<std::string> TfRunner::keyOf(ObjectTopicId topic) const {
  for (const auto& [key, entry] : nodes_) {
    if (std::ranges::any_of(entry.outputs, [topic](const Output& output) { return output.topic == topic; })) {
      return key;
    }
  }
  return std::nullopt;
}

bool TfRunner::wanted(const Entry& entry) const {
  return !entry.outputs.empty() && !holds_.contains(entry.dataset);
}

void TfRunner::enqueue(const std::string& key) {
  const auto found = nodes_.find(key);
  if (found == nodes_.end() || !wanted(found->second)) {
    return;
  }
  found->second.state.complete = false;
  if (found->second.chunk != nullptr) {
    found->second.dirty = true;
    return;
  }
  queue_.enqueue(lane_, key);
}

void TfRunner::pump(const std::string& key) {
  enqueue(key);
  queue_.schedule();
}

bool TfRunner::submit(const std::string& key) {
  const auto found = nodes_.find(key);
  const RecipeGraph::Node* node = graph_.find(key);
  if (found == nodes_.end() || node == nullptr) {
    return false;
  }
  Entry& entry = found->second;
  if (entry.chunk != nullptr || !wanted(entry)) {
    return false;
  }
  if (entry.pinned_t) {
    Expected<std::shared_ptr<GridRunner::Job>> chunk = runner_.submitTransforms(
        *node, std::nullopt, std::nullopt, {}, 1,
        [this, key](GridRunner::TransformBatch batch) { collect(key, std::move(batch)); });
    if (!chunk) {
      return false;
    }
    entry.chunk = std::move(*chunk);
    if (entry.chunk != nullptr) {
      entry.state.complete = false;
      return true;
    }
    entry.state.complete = true;
    if (std::exchange(entry.unpublished_writes, false) && hooks_.transforms_published) {
      entry.last_publish = std::chrono::steady_clock::now();
      const DatasetId dataset = entry.dataset;
      hooks_.transforms_published(dataset);
    }
    return false;
  }
  const bool live = live_.contains(entry.dataset) && hooks_.live_edge;
  const std::optional<Timestamp> until = live ? hooks_.live_edge(*node) : std::nullopt;
  if (!live || until) {
    Expected<std::shared_ptr<GridRunner::Job>> chunk = runner_.submitTransforms(
        *node, entry.watermark, until, entry.seen, kInstantsPerChunk,
        [this, key](GridRunner::TransformBatch batch) { collect(key, std::move(batch)); });
    if (!chunk) {
      return false;
    }
    entry.chunk = std::move(*chunk);
    if (entry.chunk != nullptr) {
      entry.state.complete = false;
      return true;
    }
  }
  entry.state.complete = true;
  if (std::exchange(entry.unpublished_writes, false) && hooks_.transforms_published) {
    entry.last_publish = std::chrono::steady_clock::now();
    const DatasetId dataset = entry.dataset;
    hooks_.transforms_published(dataset);
  }
  return false;
}

void TfRunner::collect(const std::string& key, GridRunner::TransformBatch batch) {
  queue_.onChunkFinished();
  const auto found = nodes_.find(key);
  if (found == nodes_.end()) {
    return;
  }
  Entry& entry = found->second;
  entry.chunk = nullptr;
  if (!batch.error.empty()) {
    entry.dirty = false;
    return;
  }
  const bool was_empty = entry.state.entries == 0;
  const bool restarted = batch.restarted;
  if (restarted) {
    clearObjectTopics(store_, topicIdsOf(entry));
    entry.watermark.reset();
    entry.state = {};
    entry.last_publish = {};
    entry.unpublished_writes = false;
  }
  bool wrote_any = false;
  for (GridRunner::TransformBatch::Entry& item : batch.entries) {
    for (std::size_t index = 0; index < entry.outputs.size() && index < item.payloads.size(); ++index) {
      if (!item.payloads[index] || item.payloads[index]->empty()) {
        continue;
      }
      if (store_.pushOwned(entry.outputs[index].topic, item.stamp, std::move(*item.payloads[index])).has_value()) {
        wrote_any = true;
      }
    }
    ++entry.state.entries;
  }
  if (!entry.pinned_t) {
    if (batch.through) {
      entry.watermark = *batch.through;
    }
    entry.seen = batch.seen;
  }
  const bool rerun_needed =
      (batch.has_more || std::exchange(entry.dirty, false)) && (!entry.pinned_t || entry.state.entries == 0);
  if (rerun_needed && wanted(entry)) {
    queue_.enqueue(lane_, key);
  } else {
    entry.state.complete = true;
  }
  const DatasetId dataset = entry.dataset;
  const auto now = std::chrono::steady_clock::now();
  if (restarted) {
    entry.last_publish = now;
    entry.unpublished_writes = false;
    if (hooks_.transforms_rebuilt) {
      hooks_.transforms_rebuilt(dataset);
    }
    return;
  }
  const bool has_unpublished = entry.unpublished_writes || wrote_any;
  if (!has_unpublished) {
    return;
  }
  const bool due = was_empty || !rerun_needed || entry.last_publish == std::chrono::steady_clock::time_point{} ||
                   (now - entry.last_publish) >= kPublishInterval;
  if (due) {
    entry.last_publish = now;
    entry.unpublished_writes = false;
    if (hooks_.transforms_published) {
      hooks_.transforms_published(dataset);
    }
  } else {
    entry.unpublished_writes = true;
  }
}

void TfRunner::cancel(Entry& entry) {
  queue_.cancelChunk(runner_, entry.chunk);
}

}  // namespace PJ
