#pragma once
#include <atomic>

namespace Ndi
{
//! Two values sent together from any thread without waiting: a call that
//! finds another one sending leaves its value to that one, which sends the
//! latest pair before it returns.
class LatestPair
{
public:
  template <typename Send>
  void set_first(float v, Send&& send) noexcept
  {
    m_first.store(v);
    flush(send);
  }

  template <typename Send>
  void set_second(float v, Send&& send) noexcept
  {
    m_second.store(v);
    flush(send);
  }

private:
  template <typename Send>
  void flush(Send& send) noexcept
  {
    m_pending.store(true);
    while(m_pending.load())
    {
      if(m_sending.exchange(true))
        return;
      if(m_pending.exchange(false))
        send(m_first.load(), m_second.load());
      m_sending.store(false);
    }
  }

  std::atomic<float> m_first{};
  std::atomic<float> m_second{};
  std::atomic_bool m_pending{};
  std::atomic_bool m_sending{};
};
}
