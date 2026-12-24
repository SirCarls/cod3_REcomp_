#include "game/texture_loading/texture_loader.h"

#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
#include <new>
#include <set>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "game/texture_loading/upload_allowance.h"
#include "game/texture_loading/worker_priority.h"

namespace texture_loading {

int SpareWorkers(int busy_game_threads) {
  return std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - busy_game_threads);
}

// Every request that is not finished, and the threads that work on them. One mutex guards it all and is never held
// while a step runs or a texture's pixels are freed.
class TextureLoader::Requests {
 public:
  explicit Requests(const LoaderSettings& settings)
      : most_prepared_bytes_(settings.most_prepared_bytes),
        allowance_(settings.upload_bytes_per_second, settings.most_upload_bytes_a_frame) {
    for (int i = 0; i < std::max(1, settings.workers); ++i) workers_.emplace_back([this] { Work(); });
  }

  ~Requests() {
    CancelEverything();
    {
      std::lock_guard lock(mutex_);
      closing_ = true;
    }
    work_changed_.notify_all();
    for (std::thread& worker : workers_) worker.join();
  }

  RequestId Ask(TextureRequest asked) {
    RequestId id;
    {
      std::lock_guard lock(mutex_);
      id = ++last_id_;
      Request& request = requests_[id];
      request.asked = std::move(asked);
      request.stopped = std::make_shared<std::atomic<bool>>(false);
      if (request.asked.urgency == Urgency::kLevelLoad) ++level_load_requests_;
      waiting_.insert(PlaceOf(id, request));
    }
    work_changed_.notify_one();
    return id;
  }

  void Hurry(RequestId id, Urgency urgency, float distance) {
    std::lock_guard lock(mutex_);
    const auto found = requests_.find(id);
    if (found == requests_.end()) return;
    Request& request = found->second;
    std::set<Place>* line = LineOf(request.state);
    if (line) line->erase(PlaceOf(id, request));
    level_load_requests_ -= request.asked.urgency == Urgency::kLevelLoad;
    level_load_requests_ += urgency == Urgency::kLevelLoad;
    request.asked.urgency = urgency;
    request.asked.distance = distance;
    if (line) line->insert(PlaceOf(id, request));
  }

  void Cancel(RequestId id) {
    Request removed;  // freed after the lock
    {
      std::lock_guard lock(mutex_);
      const auto found = requests_.find(id);
      if (found == requests_.end()) return;
      Forget(found->second);
      if (std::set<Place>* line = LineOf(found->second.state)) line->erase(PlaceOf(id, found->second));
      removed = std::move(found->second);
      requests_.erase(found);
    }
    work_changed_.notify_all();
  }

  void CancelEverything() {
    std::unordered_map<RequestId, Request> removed;  // freed after the lock
    {
      std::lock_guard lock(mutex_);
      for (auto& [id, request] : requests_) Forget(request);
      removed.swap(requests_);
      waiting_.clear();
      ready_.clear();
    }
    work_changed_.notify_all();
  }

  void BeginFrame(double seconds, bool loading_screen) {
    std::lock_guard lock(mutex_);
    allowance_.BeginFrame(seconds, loading_screen);
  }

  std::optional<ReadyTexture> TakeReady(Urgency least_urgent) {
    std::optional<ReadyTexture> taken;
    {
      std::lock_guard lock(mutex_);
      if (ready_.empty() || std::get<Urgency>(*ready_.begin()) > least_urgent) return std::nullopt;
      const RequestId id = std::get<RequestId>(*ready_.begin());
      Request& request = requests_.at(id);
      auto& textures = request.result.textures;
      const uint64_t bytes = textures.empty() ? 0 : textures[request.next].Bytes();
      if (!textures.empty() && !allowance_.Allows(bytes)) return std::nullopt;
      taken.emplace();
      taken->id = id;
      taken->number = request.next;
      taken->count = static_cast<uint32_t>(textures.size());
      taken->sizes = *request.asked.sizes;
      if (textures.empty()) {
        taken->refusal = std::move(request.result.refusal);
      } else {
        taken->texture = std::move(textures[request.next++]);
        allowance_.Spend(bytes);
        request.prepared_bytes -= bytes;
        prepared_bytes_ -= bytes;
      }
      if (taken->Last()) {
        ++(textures.empty() ? refused_ : taken_);
        level_load_requests_ -= request.asked.urgency == Urgency::kLevelLoad;
        ready_.erase(ready_.begin());
        requests_.erase(id);
      }
    }
    work_changed_.notify_all();  // there may be memory for the next step now
    return taken;
  }

  bool HelpUntilReady() {
    std::unique_lock lock(mutex_);
    while (ready_.empty()) {
      if (requests_.empty()) return false;
      if (CanStartNext()) {
        WorkOnNext(lock);
      } else {
        work_changed_.wait(lock, [this] { return !ready_.empty() || requests_.empty() || CanStartNext(); });
      }
    }
    return true;
  }

  bool EverythingReady() const {
    std::lock_guard lock(mutex_);
    return level_load_requests_ == 0;
  }

  Progress GetProgress() const {
    std::lock_guard lock(mutex_);
    Progress progress;
    progress.waiting = static_cast<uint32_t>(waiting_.size());
    progress.ready = static_cast<uint32_t>(ready_.size());
    progress.running = static_cast<uint32_t>(requests_.size()) - progress.waiting - progress.ready;
    progress.taken = taken_;
    progress.refused = refused_;
    progress.canceled = canceled_;
    progress.prepared_bytes = prepared_bytes_;
    return progress;
  }

 private:
  enum class State : uint8_t { kWaiting, kRunning, kReady };
  using Place = std::tuple<Urgency, float, RequestId>;  // its place in a line: the smallest is next

  struct Request {
    TextureRequest asked;
    std::shared_ptr<std::atomic<bool>> stopped;
    State state = State::kWaiting;
    PreparedTextures result;
    uint32_t next = 0;            // the texture TakeReady returns next
    uint64_t prepared_bytes = 0;  // its ready pixels, counted in prepared_bytes_
  };

  static Place PlaceOf(RequestId id, const Request& request) {
    const float distance = request.asked.distance;
    return {request.asked.urgency, distance == distance ? distance : 0.0f, id};  // a distance that is no number: 0
  }

  std::set<Place>* LineOf(State state) {
    return state == State::kWaiting ? &waiting_ : state == State::kReady ? &ready_ : nullptr;
  }

  // Before a request that is not finished is removed
  void Forget(Request& request) {
    request.stopped->store(true, std::memory_order_relaxed);
    prepared_bytes_ -= request.prepared_bytes;  // a running step's memory stays counted until the step ends
    level_load_requests_ -= request.asked.urgency == Urgency::kLevelLoad;
    ++canceled_;
  }

  // The next request may start: its size is still to be measured, or there is memory for it. The most urgent one is
  // never passed over for a smaller one, which could hold it up for good.
  bool CanStartNext() const {
    if (waiting_.empty()) return false;
    const auto& sizes = requests_.at(std::get<RequestId>(*waiting_.begin())).asked.sizes;
    return !sizes || prepared_bytes_ == 0 ||
           (sizes->working_bytes <= most_prepared_bytes_ &&
            prepared_bytes_ <= most_prepared_bytes_ - sizes->working_bytes);
  }

  void Work() {
    LowerThisThreadsPriority();
    std::unique_lock lock(mutex_);
    while (true) {
      work_changed_.wait(lock, [this] { return closing_ || CanStartNext(); });
      if (closing_) return;
      WorkOnNext(lock);
    }
  }

  // The next step of the next request, on this thread. CanStartNext has said yes.
  void WorkOnNext(std::unique_lock<std::mutex>& lock) {
    const RequestId id = std::get<RequestId>(*waiting_.begin());
    waiting_.erase(waiting_.begin());
    Request& request = requests_.at(id);
    request.state = State::kRunning;
    if (request.asked.sizes) Prepare(lock, id, request);
    else Measure(lock, id, request);
    work_changed_.notify_all();
  }

  void Measure(std::unique_lock<std::mutex>& lock, RequestId id, Request& request) {
    auto step = std::move(request.asked.measure);
    const StopSignal stop(request.stopped);
    lock.unlock();
    std::optional<TextureSizes> sizes;
    std::string refusal = "its size is not known";
    try {
      if (step) sizes = step(stop);
    } catch (const std::exception& problem) {
      refusal = problem.what();
    }
    step = nullptr;  // what it holds is freed before the lock is taken again
    lock.lock();
    const auto found = requests_.find(id);
    if (found == requests_.end()) return;  // canceled meanwhile
    Request& still_wanted = found->second;
    if (sizes) {
      still_wanted.asked.sizes = sizes;
      still_wanted.state = State::kWaiting;
      waiting_.insert(PlaceOf(id, still_wanted));
    } else {
      still_wanted.asked.sizes.emplace();
      Finish(id, still_wanted, PreparedTextures{{}, std::move(refusal)});
    }
  }

  void Prepare(std::unique_lock<std::mutex>& lock, RequestId id, Request& request) {
    auto step = std::move(request.asked.prepare);
    const StopSignal stop(request.stopped);
    const uint64_t working_bytes = request.asked.sizes->working_bytes;
    prepared_bytes_ += working_bytes;
    lock.unlock();
    PreparedTextures result;
    try {
      if (step) result = step(stop);
      if (result.textures.empty() && result.refusal.empty()) result.refusal = "nothing was prepared";
    } catch (const std::exception& problem) {
      result = {{}, problem.what()};
    }
    step = nullptr;
    lock.lock();
    prepared_bytes_ -= working_bytes;
    const auto found = requests_.find(id);
    if (found == requests_.end()) {  // canceled meanwhile
      lock.unlock();
      result = {};
      lock.lock();
      return;
    }
    Finish(id, found->second, std::move(result));
  }

  void Finish(RequestId id, Request& request, PreparedTextures result) {
    for (const PreparedTexture& texture : result.textures) request.prepared_bytes += texture.Bytes();
    prepared_bytes_ += request.prepared_bytes;
    request.result = std::move(result);
    request.state = State::kReady;
    ready_.insert(PlaceOf(id, request));
  }

  const uint64_t most_prepared_bytes_;
  mutable std::mutex mutex_;
  std::condition_variable work_changed_;
  std::unordered_map<RequestId, Request> requests_;
  std::set<Place> waiting_, ready_;
  UploadAllowance allowance_;
  RequestId last_id_ = 0;
  uint32_t level_load_requests_ = 0;
  uint64_t prepared_bytes_ = 0;
  uint64_t taken_ = 0, refused_ = 0, canceled_ = 0;
  bool closing_ = false;
  std::vector<std::thread> workers_;  // last: they use all of the above
};

TextureLoader::TextureLoader(const LoaderSettings& settings) : requests_(std::make_unique<Requests>(settings)) {}
TextureLoader::~TextureLoader() = default;
RequestId TextureLoader::Ask(TextureRequest request) { return requests_->Ask(std::move(request)); }
void TextureLoader::Hurry(RequestId id, Urgency urgency, float distance) { requests_->Hurry(id, urgency, distance); }
void TextureLoader::Cancel(RequestId id) { requests_->Cancel(id); }
void TextureLoader::CancelEverything() { requests_->CancelEverything(); }
void TextureLoader::BeginFrame(double seconds_since_last_frame, bool loading_screen) {
  requests_->BeginFrame(seconds_since_last_frame, loading_screen);
}
std::optional<ReadyTexture> TextureLoader::TakeReady(Urgency least_urgent) {
  return requests_->TakeReady(least_urgent);
}
bool TextureLoader::HelpUntilReady() { return requests_->HelpUntilReady(); }
bool TextureLoader::EverythingReady() const { return requests_->EverythingReady(); }
TextureLoader::Progress TextureLoader::GetProgress() const { return requests_->GetProgress(); }

}  // namespace texture_loading
