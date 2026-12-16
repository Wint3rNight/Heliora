#pragma once

#include "vk_mem_alloc.h"
#include <chrono>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>

class PerformanceMetrics {
public:
  PerformanceMetrics() = default;
  ~PerformanceMetrics() = default;

  PerformanceMetrics(const PerformanceMetrics &) = delete;
  PerformanceMetrics &operator=(const PerformanceMetrics &) = delete;

  // GPU pass identifiers for per-pass timing
  enum class GpuPass {
    Shadow = 0,
    PointShadow = 1,
    GBuffer = 2,
    SSGI = 3,
    Lit = 4,
    Bloom = 5,
    AutoExposure = 6,
    Composite = 7,
    ImGui = 8,
    Skinning = 9, // the character bent once a frame, before the G-buffer
    Ssao = 10     // on the compute queue, next to the shadows
  };
  static constexpr int NUM_GPU_PASSES = 11;

  enum class CpuPhase {
    WaitFence = 0,
    Acquire = 1,
    ImageFence = 2,
    Update = 3,
    Record = 4,
    Upload = 5,
    Submit = 6,
    Present = 7,
    Physics = 8,  // fixed steps plus copying moved poses into scene nodes
    Ui = 9,       // building the ImGui frame, before anything is recorded
    Animation = 10 // the character's animator, pose and skinning matrices
  };
  static constexpr int NUM_CPU_PHASES = 11;

  // Lifecycle
  void init(VkDevice device, VkPhysicalDevice physicalDevice,
            uint32_t graphicsQueueFamilyIndex, uint32_t computeQueueFamilyIndex,
            uint32_t queryFrameCount = 1);
  void cleanup(VkDevice device);

  // Per-frame API
  void beginFrame();
  void collectGpuResults(VkDevice device, uint32_t frameIndex);
  void setActiveGpuQueryFrame(uint32_t frameIndex);
  void resetGpuQueries(VkCommandBuffer cmd);
  void markGpuQueriesSubmitted(uint32_t frameIndex);

  // Per-pass GPU timestamps — call begin/end around each render pass
  void beginPassTimestamp(VkCommandBuffer cmd, GpuPass pass);
  void endPassTimestamp(VkCommandBuffer cmd, GpuPass pass);

  void recordDrawCall(uint32_t indexCount);
  void recordQueueSubmit(uint32_t count = 1);
  void recordPipelineBind(uint32_t count = 1);
  void recordDynamicStateChange(uint32_t count = 1);
  void recordCpuPhase(CpuPhase phase, double milliseconds);
  void endFrame();

  // Queries
  double getAverageFrameTimeMs() const;
  double getLastFrameTimeMs() const { return lastFrameTimeMs; }
  double getAverageFps() const;
  uint32_t getLastDrawCallCount() const;
  uint32_t getLastTriangleCount() const;
  uint32_t getLastQueueSubmitCount() const { return lastQueueSubmits; }
  uint32_t getLastPipelineBindCount() const { return lastPipelineBinds; }
  uint32_t getLastDynamicStateChangeCount() const {
    return lastDynamicStateChanges;
  }
  // The graphics queue's passes added up. SSAO runs at the same time as them,
  // on the compute queue, so it isn't in the sum.
  double getLastGpuTimeMs() const;
  double getAverageGpuTimeMs() const;
  double getPassGpuTimeMs(GpuPass pass) const;
  double getAveragePassGpuTimeMs(GpuPass pass) const;
  double getCpuPhaseTimeMs(CpuPhase phase) const;
  double getAverageCpuPhaseTimeMs(CpuPhase phase) const;
  double getCpuActiveTimeMs() const;
  double getAverageCpuActiveTimeMs() const;
  double getCpuSyncWaitTimeMs() const;
  double getAverageCpuSyncWaitTimeMs() const;
  double getCpuPhaseTotalMs() const;
  double getAverageCpuPhaseTotalMs() const;

  struct VramStats {
    uint64_t usedBytes = 0, budgetBytes = 0;
  };
  static VramStats queryVram(VmaAllocator allocator);

  void printReport(VmaAllocator allocator) const;

  uint64_t getTotalFrames() const { return totalFrames; }

private:
  using Clock = std::chrono::high_resolution_clock;
  using TimePoint = Clock::time_point;

  TimePoint frameStart{};
  double rollingSum = 0.0;
  static constexpr size_t HISTORY_SIZE = 300;
  std::vector<double> frameTimeHistory;
  size_t historyIndex = 0;
  bool historyFull = false;

  double minFrameTime = std::numeric_limits<double>::max();
  double maxFrameTime = 0.0;
  double lastFrameTimeMs = 0.0;
  uint64_t totalFrames = 0;

  uint32_t currentDrawCalls = 0, currentTriangles = 0;
  uint32_t lastDrawCalls = 0, lastTriangles = 0;
  uint32_t currentQueueSubmits = 0, lastQueueSubmits = 0;
  uint32_t currentPipelineBinds = 0, lastPipelineBinds = 0;
  uint32_t currentDynamicStateChanges = 0, lastDynamicStateChanges = 0;

  // GPU timing — each frame-in-flight owns NUM_GPU_PASSES * 2 query slots.
  // Results are read only after that frame slot's fence has completed, so the
  // performance overlay does not force a same-frame CPU/GPU sync.
  VkQueryPool timestampQueryPool = VK_NULL_HANDLE;
  float timestampPeriod = 0.0f;
  bool gpuTimingAvailable = false;
  uint32_t gpuQueryFrameCount = 1;
  uint32_t activeGpuQueryFrame = 0;
  std::vector<uint8_t> gpuQueryFrameValid;
  double lastPassGpuMs[NUM_GPU_PASSES] = {};
  double totalPassGpuMs[NUM_GPU_PASSES] = {};
  uint64_t gpuTimingFrames = 0;

  double lastCpuPhaseMs[NUM_CPU_PHASES] = {};
  double totalCpuPhaseMs[NUM_CPU_PHASES] = {};
  uint64_t cpuPhaseSamples[NUM_CPU_PHASES] = {};
  // Sums since the last [perf] line, so its CPU means cover the same 120
  // frames as the GPU numbers, not everything since startup.
  double windowCpuPhaseMs[NUM_CPU_PHASES] = {};
  uint32_t windowCpuPhaseSamples[NUM_CPU_PHASES] = {};

  uint32_t gpuQueryBase(uint32_t frameIndex) const {
    return (frameIndex % gpuQueryFrameCount) * NUM_GPU_PASSES * 2;
  }
};
