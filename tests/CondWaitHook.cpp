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
extern "C" int pthread_cond_wait(pthread_cond_t* c, pthread_mutex_t* m)
{
  parkInWindow();
  using fn_t = int (*)(pthread_cond_t*, pthread_mutex_t*);
  // Under a sanitizer, go through the sanitizer's own interceptor rather than
  // straight to libc: RTLD_NEXT would skip it, the sanitizer would never see the
  // mutex being released, and every later lock of it would be reported as a
  // double lock.
  static fn_t real = [] {
    if(auto* tsan = dlsym(RTLD_DEFAULT, "__interceptor_pthread_cond_wait"))
      return (fn_t)tsan;
    return (fn_t)dlsym(RTLD_NEXT, "pthread_cond_wait");
  }();
  return real(c, m);
}
#endif
