#pragma once

/*
 * SeqHistory: data kept by frame number (DataStream::getSeq), so an image of
 * frame N can be paired with the data of frame N, not with whatever arrived
 * last (a slow module on its own thread would otherwise mix frames).
 */

#include <cstddef>
#include <deque>
#include <utility>

namespace mantle {

template <class T>
struct SeqHistory {
  std::deque<std::pair<long, T> > items;
  size_t max_items = 16;

  void add(long seq, const T &v) {
    if(!items.empty() && seq < items.back().first) items.clear();  // looped / seeked back
    items.push_back(std::make_pair(seq, v));
    while(items.size() > max_items) items.pop_front();
  }
  // the item for frame 'seq'; else the newest before it; else the oldest.
  // off = frames between the item and 'seq'. False if empty
  bool pick(long seq, T &out, long *off = nullptr) const {
    if(items.empty()) return false;
    const std::pair<long, T> *best = nullptr;
    for(const auto &it : items)
      if(it.first <= seq && (best == nullptr || it.first >= best->first)) best = &it;
    if(best == nullptr) best = &items.front();
    out = best->second;
    if(off) *off = seq - best->first;
    return true;
  }
  void clear() { items.clear(); }
};

}  // namespace mantle
