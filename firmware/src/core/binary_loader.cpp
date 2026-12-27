#include "core/binary_loader.h"
#ifdef ARDUINO
#include <Arduino.h>
#include "core/diagnostics.h"
#endif

#include <string.h>

namespace binproto {

SectionLoader* SectionLoader::active_ = nullptr;

const char* load_state_name(LoadState state) {
  switch (state) {
    case LoadState::Idle: return "idle";
    case LoadState::Loading: return "loading";
    case LoadState::Ready: return "ready";
    case LoadState::Error: return "error";
  }
  return "unknown";
}

bool transport_retryable(TransportStatus status) {
  switch (status) {
    case TS_NETWORK:
    case TS_TIMEOUT:
    case TS_FRAME:
    case TS_STREAM:
    case TS_BODY_SHORT:
    case TS_BODY_LONG:
      return true;
    default:
      return false;
  }
}

SectionLoader::SectionLoader()
    : state_(LoadState::Idle),
      has_data_(false),
      retryable_(false),
      last_error_(TS_OK),
      source_(nullptr),
      sink_(nullptr),
      timeout_ms_(0),
      frames_(0) {
  path_[0] = '\0';
}

SectionLoader::~SectionLoader() {
  if (state_ == LoadState::Loading) {
    if (source_) source_->close();
    if (sink_) sink_->discard();
  }
  if (active_ == this) active_ = nullptr;
}

bool SectionLoader::anyActive() {
  return active_ != nullptr;
}

void SectionLoader::resetActiveForTest() {
  active_ = nullptr;
}

void SectionLoader::releaseActive() {
  if (active_ == this) active_ = nullptr;
}

TransportStatus SectionLoader::beginRequest() {
#ifdef ARDUINO
  diagPoint("FW-03", "load-start");
#endif
  if (!source_ || !sink_) return TS_ARGUMENT;
  if (active_ != nullptr) return TS_BUSY;
    sink_->reset();
  frames_ = 0;
  last_error_ = TS_OK;
  retryable_ = false;
  TransportStatus status = source_->begin(path_, timeout_ms_);
  if (status != TS_OK) {
    return fail(status, transport_retryable(status));
  }
  state_ = LoadState::Loading;
  active_ = this;
  return TS_OK;
}

TransportStatus SectionLoader::start(FrameSource& source, SectionSink& sink,
                                     const char* path, uint32_t timeout_ms) {
  if (!path || !path[0] || strlen(path) >= LOADER_PATH_MAX) return TS_ARGUMENT;
  if (active_ != nullptr) return TS_BUSY;
  source_ = &source;
  sink_ = &sink;
  timeout_ms_ = timeout_ms;
  strncpy(path_, path, LOADER_PATH_MAX - 1);
  path_[LOADER_PATH_MAX - 1] = '\0';
  return beginRequest();
}

TransportStatus SectionLoader::fail(TransportStatus status, bool retryable) {
  if (source_) source_->close();
  if (sink_) sink_->discard();
#ifdef ARDUINO
  diagPoint("FW-03", "load-error");
#endif
  if (sink_ != nullptr) has_data_ = sink_->hasData();
  releaseActive();
  state_ = LoadState::Error;
  last_error_ = status;
  retryable_ = retryable;
  return status;
}

TransportStatus SectionLoader::pump() {
  if (state_ != LoadState::Loading || active_ != this) return TS_ARGUMENT;
  FrameInfo frame;
  TransportStatus status = source_->next(frame);
  if (status == TS_OK) {
    frames_++;
    if (!sink_->accept(frame)) return fail(TS_FRAME, true);
    return TS_OK;
  }
  if (status == TS_END) {
    if (!sink_->commit()) return fail(TS_STREAM, true);
    sink_->discard();
    releaseActive();
    source_->close();
    state_ = LoadState::Ready;
#ifdef ARDUINO
    diagPoint("FW-03", "load-ready");
#endif
    has_data_ = true;
    last_error_ = TS_OK;
    retryable_ = false;
    return TS_END;
  }
  return fail(status, transport_retryable(status));
}

TransportStatus SectionLoader::retry() {
  if (state_ != LoadState::Error || !retryable_) return TS_ARGUMENT;
  if (active_ != nullptr) return TS_BUSY;
  return beginRequest();
}

void SectionLoader::cancel() {
  if (state_ != LoadState::Loading || active_ != this) return;
  if (source_) source_->close();
  if (sink_) sink_->discard();
  if (sink_ != nullptr) has_data_ = sink_->hasData();
  releaseActive();
  last_error_ = TS_OK;
  retryable_ = false;
  frames_ = 0;
  state_ = has_data_ ? LoadState::Ready : LoadState::Idle;
#ifdef ARDUINO
  diagPoint("FW-03", "load-cancel");
#endif
}

}  // namespace binproto
