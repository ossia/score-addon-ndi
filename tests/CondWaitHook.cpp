// pthread_cond_wait hook of ReadbackPoolTest: an interposing dylib on macOS,
// part of the test executable elsewhere.
#include <dlfcn.h>
#include <pthread.h>

#include <atomic>
#include <thread>

#if defined(__APPLE__)
#define NDI_TEST_HOOK_EXPORT __attribute__((visibility("default")))
#else
#define NDI_TEST_HOOK_EXPORT
#endif

NDI_TEST_HOOK_EXPORT std::atomic<bool> g_holdInWindow{false};
NDI_TEST_HOOK_EXPORT std::atomic<bool> g_reachedWindow{false};

namespace
{
void parkInWindow()
{
  if(g_holdInWindow.load(std::memory_order_acquire))
  {
    g_reachedWindow.store(true, std::memory_order_release);
    while(g_holdInWindow.load(std::memory_order_acquire))
      std::this_thread::yield();
  }
}
}

#if defined(__APPLE__)
namespace
{
int hookedCondWait(pthread_cond_t* c, pthread_mutex_t* m)
{
  parkInWindow();
  return pthread_cond_wait(c, m);
}

struct InterposeTuple
{
  const void* replacement;
  const void* replacee;
};
__attribute__((used, section("__DATA,__interpose"))) const InterposeTuple interposeCondWait{
    reinterpret_cast<const void*>(&hookedCondWait),
    reinterpret_cast<const void*>(&pthread_cond_wait)};
}
#else
namespace
{
using cond_wait_fn = int (*)(pthread_cond_t*, pthread_mutex_t*);
std::atomic<cond_wait_fn> g_realCondWait{nullptr};
}

extern "C" int pthread_cond_wait(pthread_cond_t* c, pthread_mutex_t* m)
{
  parkInWindow();
  cond_wait_fn real = g_realCondWait.load(std::memory_order_acquire);
  if(!real)
  {
    // Under a sanitizer, go through the sanitizer's own interceptor rather than
    // straight to libc: RTLD_NEXT would skip it, the sanitizer would never see the
    // mutex being released, and every later lock of it would be reported as a
    // double lock.
    if(auto* tsan = dlsym(RTLD_DEFAULT, "__interceptor_pthread_cond_wait"))
      real = (cond_wait_fn)tsan;
    else
      real = (cond_wait_fn)dlsym(RTLD_NEXT, "pthread_cond_wait");
    g_realCondWait.store(real, std::memory_order_release);
  }
  return real(c, m);
}
#endif
