#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "pj_runtime/PlaybackRate.h"
#include "pj_runtime/Time.h"

namespace PJ {

// Authoritative tracker time + play/pause/loop state. Drives a QTimer while
// playing; every widget family subscribes to currentTimeChanged to stay in
// sync. Time is display-relative seconds (DisplaySeconds); the change SIGNALS
// stay bare double — they are a moc/vtable contract shared by every widget
// family's onTrackerTime(double), so they are deliberately not typed.
class PlaybackEngine : public QObject {
  Q_OBJECT
 public:
  using Ptr = std::shared_ptr<PlaybackEngine>;

  explicit PlaybackEngine(QObject* parent = nullptr);
  ~PlaybackEngine() override;

  PlaybackEngine(const PlaybackEngine&) = delete;
  PlaybackEngine& operator=(const PlaybackEngine&) = delete;

  [[nodiscard]] DisplaySeconds currentTime() const {
    return DisplaySeconds{current_time_};
  }
  [[nodiscard]] DisplaySeconds rangeMin() const {
    return DisplaySeconds{range_min_};
  }
  [[nodiscard]] DisplaySeconds rangeMax() const {
    return DisplaySeconds{range_max_};
  }
  /// The applied rate: `setPlaybackRate` snaps what it is given to what the speed scrubber can show
  /// (`snapPlaybackRate`).
  double playbackRate() const {
    return rate_;
  }
  double step() const {
    return step_;
  }
  bool isPlaying() const {
    return playing_;
  }
  bool isLooping() const {
    return looping_;
  }
  /// The cursor parks at the range's end while playing (live streaming follows its newest sample).
  bool holdsAtRangeMax() const {
    return hold_at_range_max_;
  }

  // Compute the clamped cursor time for one playback tick. Pure + static so the
  // branch precedence is unit-testable. While `hold_at_max` is set (live streaming),
  // parking at `range_max` takes precedence over `looping`, so a live stream stays
  // glued to the tip even if the loop toggle is on. Returns the clamped time; sets
  // *reached_end true only when neither hold nor loop applies and the cursor ran past
  // range_max (the caller then pauses). `reached_end` may be null.
  /// Why a seek a plugin or an agent asks for (`pj.playback.v1`) may not land now, or nullopt when it may. The
  /// engine's owner states the rule (AppSession: not while the transport follows a live stream); the user's own
  /// scrubbing is locked by the controls instead. [GUI thread]
  using SeekRefusal = std::function<std::optional<std::string>()>;
  void setExternalSeekRefusal(SeekRefusal refusal) {
    external_seek_refusal_ = std::move(refusal);
  }
  [[nodiscard]] std::optional<std::string> externalSeekRefusal() const {
    return external_seek_refusal_ ? external_seek_refusal_() : std::nullopt;
  }

  [[nodiscard]] static double clampTickTime(
      double next, double range_min, double range_max, bool hold_at_max, bool looping, bool* reached_end);

 public slots:
  /// `setRange`, `setRangeAndCurrentTime` and `setCurrentTime` ignore a non-finite range or time: NaN survives every
  /// clamp, so the cursor would stay NaN.
  void setRange(DisplayRange range);
  void setRangeAndCurrentTime(DisplayRange range, DisplaySeconds t);
  void setCurrentTime(DisplaySeconds t);
  /// Non-finite rates are ignored.
  void setPlaybackRate(double rate);
  void setStep(double step);
  void setLooping(bool looping);
  void setHoldAtRangeMax(bool hold);
  void play();
  void pause();
  void togglePlay();

 signals:
  void currentTimeChanged(double t);
  /// The cursor for controls that only show where playback is (a slider handle, a time readout, a needle): every
  /// second playback tick, every other change of the cursor as it happens, and the final time when playback pauses.
  /// Such a control repainting on every tick makes Qt repaint the window's backing store under every GPU view updated
  /// in the same frame (pj_app/docs/TECHNICAL_NOTES.md, "Raster repaints during playback").
  void coarseTimeChanged(double t);
  void rangeChanged(double min, double max);
  /// Emitted for every request that differs from the current rate, even when it snaps to the same rate, so a control
  /// still holding the raw request (the speed scrubber after a typed 0.25) shows the applied one.
  void playbackRateChanged(double rate);
  void playingChanged(bool playing);
  void loopingChanged(bool looping);

 private slots:
  void onTick();

 private:
  double clampedTime(double t) const;
  /// Emits currentTimeChanged, and coarseTimeChanged unless this is a playback tick between two coarse ones.
  void notifyTimeChanged(bool playback_tick);
  void applyRange(DisplayRange range);

  double current_time_ = 0.0;
  double range_min_ = 0.0;
  double range_max_ = 1.0;
  double rate_ = 1.0;
  double step_ = 0.0;
  bool playing_ = false;
  int ticks_since_coarse_ = 0;  // playback ticks sent as currentTimeChanged only since the last coarseTimeChanged
  bool looping_ = false;
  bool hold_at_range_max_ = false;
  SeekRefusal external_seek_refusal_;

  QTimer timer_;
  QElapsedTimer elapsed_;
};

}  // namespace PJ
