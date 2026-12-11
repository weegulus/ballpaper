#pragma once
#include <algorithm>
namespace ballpaper {
// Both motions start together. A longer departure delays the hold, never the
// selected card's expansion. The installed wallpaper stays beneath the reveal.
struct SelectionTiming {
  float departure, expansion, hold, reveal;
  float movingDuration() const { return std::max(departure,expansion); }
  float revealStart() const { return movingDuration()+hold; }
  float revealProgress(float elapsed) const { return std::clamp((elapsed-revealStart())/reveal,0.F,1.F); }
};
}
