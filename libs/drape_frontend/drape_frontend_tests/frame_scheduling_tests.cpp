#include "testing/testing.hpp"

#include "drape_frontend/frontend_renderer.hpp"
#include "drape_frontend/message_subclasses.hpp"
#include "drape_frontend/threads_commutator.hpp"

#include "drape/drape_tests/testing_graphics_context.hpp"

#include <chrono>
#include <future>

namespace frame_scheduling_tests
{
using namespace std::chrono_literals;

class TestFactory : public dp::GraphicsContextFactory
{
public:
  dp::GraphicsContext * GetDrawContext() override { return &m_context; }
  dp::GraphicsContext * GetResourcesUploadContext() override { return &m_context; }

private:
  TestingGraphicsContext m_context;
};

class TestRenderer : public df::BaseRenderer
{
public:
  using BaseRenderer::CancelMessageWaiting;

  TestRenderer(df::ThreadsCommutator & commutator, TestFactory & factory, dp::FrameStatus status)
    : BaseRenderer(df::ThreadsCommutator::RenderThread,
                   Params(dp::ApiVersion::OpenGLES3, make_ref(&commutator), make_ref(&factory), nullptr, {}))
    , m_status(status)
  {
    StartThread();
  }

  ~TestRenderer() override { StopThread(); }

  unsigned m_attempts = 0;
  std::promise<std::chrono::steady_clock::time_point> m_firstAttempt;
  std::promise<std::chrono::steady_clock::time_point> m_secondAttempt;

private:
  class Routine : public threads::IRoutine
  {
  public:
    explicit Routine(TestRenderer & renderer) : m_renderer(renderer) {}
    void Do() override
    {
      while (!IsCancelled())
        m_renderer.IterateRenderLoop();
    }

  private:
    TestRenderer & m_renderer;
  };

  std::unique_ptr<threads::IRoutine> CreateRoutine() override { return std::make_unique<Routine>(*this); }
  void OnContextCreate() override {}
  void OnContextDestroy() override {}
  void AcceptMessage(ref_ptr<df::Message> message) override
  {
    ref_ptr<df::NotifyRenderThreadMessage>(message)->InvokeFunctor();
  }

  void RenderFrame() override
  {
    auto const attempt = ++m_attempts;
    if (attempt == 1)
      m_firstAttempt.set_value(std::chrono::steady_clock::now());
    if (attempt == 2)
      m_secondAttempt.set_value(std::chrono::steady_clock::now());
    ProcessFrameFailure(m_status);
  }

  dp::FrameStatus const m_status;
};

UNIT_TEST(FrameScheduling_SuspendedSurfaceWaitsForResume)
{
  df::ThreadsCommutator commutator;
  TestFactory factory;
  TestRenderer renderer(commutator, factory, dp::FrameStatus::Suspended);
  auto second = renderer.m_secondAttempt.get_future();
  TEST(renderer.m_firstAttempt.get_future().wait_for(5s) == std::future_status::ready, ());
  TEST(second.wait_for(100ms) == std::future_status::timeout, ());
  renderer.CancelMessageWaiting();
  TEST(second.wait_for(5s) == std::future_status::ready, ());
}

UNIT_TEST(FrameScheduling_DisableAndStopSuspendedSurface)
{
  df::ThreadsCommutator commutator;
  TestFactory factory;
  TestRenderer renderer(commutator, factory, dp::FrameStatus::Suspended);
  TEST(renderer.m_firstAttempt.get_future().wait_for(5s) == std::future_status::ready, ());

  auto disabled = std::async(std::launch::async, [&renderer] { renderer.SetRenderingDisabled(false); });
  auto const status = disabled.wait_for(5s);
  renderer.CancelMessageWaiting();
  disabled.get();
  TEST(status == std::future_status::ready, ());
}

UNIT_TEST(FrameScheduling_RecoveryRetriesWithoutMessages)
{
  df::ThreadsCommutator commutator;
  TestFactory factory;
  TestRenderer renderer(commutator, factory, dp::FrameStatus::RetryLater);
  auto second = renderer.m_secondAttempt.get_future();
  TEST(second.wait_for(5s) == std::future_status::ready, ());
  TEST(second.get() - renderer.m_firstAttempt.get_future().get() >= 16ms, ());
}

UNIT_TEST(FrameScheduling_DrainBacklogBetweenFailures)
{
  df::ThreadsCommutator commutator;
  TestFactory factory;
  std::promise<unsigned> attempts;
  auto post = [&commutator](auto fn)
  {
    commutator.PostMessage(df::ThreadsCommutator::RenderThread, make_unique_dp<df::NotifyRenderThreadMessage>(fn, 0),
                           df::MessagePriority::Normal);
  };
  auto done = attempts.get_future();
  TestRenderer renderer(commutator, factory, dp::FrameStatus::RetryLater);
  post([&](uint64_t)
  {
    auto const start = renderer.m_attempts;
    for (int i = 0; i < 20; ++i)
      post([](uint64_t) {});
    post([&, start](uint64_t) { attempts.set_value(renderer.m_attempts - start); });
  });
  TEST(done.wait_for(5s) == std::future_status::ready, ());
  auto const retries = done.get();
  TEST_LESS_OR_EQUAL(retries, 1, ("Allow a preemption during the message batch"));
}

UNIT_TEST(FrameScheduling_ResizeSurvivesFailedValidation)
{
  class Context : public TestingGraphicsContext
  {
  public:
    bool Validate() override { return m_available; }
    bool m_available = false;
  } context;

  bool pending = false;
  unsigned resizes = 0;
  auto prepare = [&](bool changed)
  { return df::PrepareFrameViewport(make_ref(&context), changed, pending, [&] { ++resizes; }); };
  TEST(!prepare(true), ());
  TEST(!prepare(false), ());
  TEST_EQUAL(resizes, 0, ());

  context.m_available = true;
  TEST(prepare(false), ());
  TEST_EQUAL(resizes, 1, ());
  TEST(prepare(false), ());
  TEST_EQUAL(resizes, 1, ());
}
}  // namespace frame_scheduling_tests
