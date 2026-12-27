#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/binary_protocol.h"
#include "core/binary_transport.h"

// Загрузчик одного раздела бинарного API: состояния, один активный запрос,
// атомарное применение через SectionSink и отмена при уходе с экрана.
namespace binproto {

constexpr size_t LOADER_PATH_MAX = 96;

enum class LoadState : uint8_t {
  Idle = 0,     // данных нет
  Loading,      // идёт загрузка
  Ready,        // данные применены
  Error,        // последняя загрузка не удалась (старые данные могли остаться)
};

const char* load_state_name(LoadState state);
bool transport_retryable(TransportStatus status);

class FrameSource {
 public:
  virtual ~FrameSource() {}
  virtual TransportStatus begin(const char* path, uint32_t timeout_ms) = 0;
  virtual TransportStatus next(FrameInfo& out) = 0;
  virtual void close() = 0;
};

class SectionSink {
 public:
  virtual ~SectionSink() {}
  virtual void reset() = 0;            // очистить только буфер загрузки
  virtual bool accept(const FrameInfo& frame) = 0;  // разобрать во временный буфер
  virtual bool commit() = 0;           // применить временный буфер целиком
  virtual void discard() = 0;          // выбросить незавершённую загрузку
  virtual bool hasData() const { return false; }
};

class SectionLoader {
 public:
  SectionLoader();
  ~SectionLoader();
  SectionLoader(const SectionLoader&) = delete;
  SectionLoader& operator=(const SectionLoader&) = delete;

  LoadState state() const { return state_; }
  bool hasData() const { return has_data_; }
  bool loading() const { return state_ == LoadState::Loading; }
  bool canRetry() const { return state_ == LoadState::Error && retryable_; }
  uint32_t framesRead() const { return frames_; }
  TransportStatus lastError() const { return last_error_; }
  const char* path() const { return path_; }

  // Начинает загрузку. Пока идёт любой запрос, возвращает TS_BUSY.
  TransportStatus start(FrameSource& source, SectionSink& sink,
                        const char* path, uint32_t timeout_ms);
  // Читает один кадр: TS_OK — ещё загружается, TS_END — готово, иначе ошибка.
  TransportStatus pump();
  // Повтор только после повреждённой/прерванной загрузки.
  TransportStatus retry();
  // Отмена при уходе с экрана: старое содержимое остаётся, буфер выбрасывается.
  void cancel();

  static bool anyActive();
  static void resetActiveForTest();

 private:
  TransportStatus beginRequest();
  TransportStatus fail(TransportStatus status, bool retryable);
  void releaseActive();

  LoadState state_;
  bool has_data_;
  bool retryable_;
  TransportStatus last_error_;
  FrameSource* source_;
  SectionSink* sink_;
  char path_[LOADER_PATH_MAX];
  uint32_t timeout_ms_;
  uint32_t frames_;
  static SectionLoader* active_;
};

}  // namespace binproto
