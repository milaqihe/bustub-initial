//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// rwmutex.h
//
// Identification: src/include/common/rwlatch.h
//
// Copyright (c) 2015-2019, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#pragma once

#include <pthread.h>

#include <cerrno>
#include <mutex>  // NOLINT
#include <system_error>

#include "common/macros.h"

namespace bustub {

/** Reader-writer latch with an explicit native lock lifetime, including address reuse. */
class ReaderWriterLatch {
 public:
  ReaderWriterLatch() { Check(pthread_rwlock_init(&mutex_, nullptr)); }
  ~ReaderWriterLatch() {
    if (pthread_rwlock_destroy(&mutex_) != 0) {
      std::terminate();
    }
  }
  DISALLOW_COPY_AND_MOVE(ReaderWriterLatch);

  /** Only the exclusive owner may reset an unlocked latch for a new logical page. */
  void Reset() {
    Check(pthread_rwlock_destroy(&mutex_));
    Check(pthread_rwlock_init(&mutex_, nullptr));
  }

  void WLock() { Check(pthread_rwlock_wrlock(&mutex_)); }
  auto TryWLock() -> bool { return Try(pthread_rwlock_trywrlock(&mutex_)); }
  void WUnlock() { Check(pthread_rwlock_unlock(&mutex_)); }
  void RLock() { Check(pthread_rwlock_rdlock(&mutex_)); }
  auto TryRLock() -> bool { return Try(pthread_rwlock_tryrdlock(&mutex_)); }
  void RUnlock() { Check(pthread_rwlock_unlock(&mutex_)); }

 private:
  static void Check(int result) {
    if (result != 0) {
      throw std::system_error(result, std::generic_category(), "reader-writer latch");
    }
  }
  static auto Try(int result) -> bool {
    if (result == EBUSY) {
      return false;
    }
    Check(result);
    return true;
  }
  pthread_rwlock_t mutex_;
};

}  // namespace bustub
