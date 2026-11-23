// Quest libr15.so VA 0x2a48e70; ReVault binary 576.
// ReVault raw parent 100335312, reconstruction node 100600389; grade M.
#include "wwise_post.hpp"

#include <cstdint>

#include <pthread.h>

namespace NRadEngine::nevr_reconstruction {

// @0x2a48e70 — LockAudioMutex
/* @confidence: M — calls the imported pthread mutex lock and maps zero/nonzero to 1/2. */
std::uint32_t LockAudioMutex(void* mutex) {
    return pthread_mutex_lock(static_cast<pthread_mutex_t*>(mutex)) == 0 ? 1U : 2U;
}

}  // namespace NRadEngine::nevr_reconstruction
