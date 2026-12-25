// libbacktrace as ART (Android 9's libart.so) uses it, without unwinding. tools/android9-art.sh builds this with
// system/core/libbacktrace/BacktraceMap.cpp, Android's own reading of /proc/self/maps (which Megler writes): ART's
// MemMap checks its mappings against that list. Backtrace::Create answers a Backtrace whose Unwind fails with "Attempt
// to use an unsupported feature", which ART's stack dumps print in place of frames. The members below are
// system/core/libbacktrace/Backtrace.cpp's (android-9.0.0_r47), less demangling and the unwinder behind Create.
//
// Copyright (C) 2013 The Android Open Source Project; Licensed under the Apache License, Version 2.0.

#include <inttypes.h>
#include <stdint.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>

#include <android-base/stringprintf.h>
#include <backtrace/Backtrace.h>
#include <backtrace/BacktraceMap.h>

using android::base::StringPrintf;

namespace {

class NoUnwind : public Backtrace {
 public:
  NoUnwind(pid_t pid, pid_t tid, BacktraceMap* map) : Backtrace(pid, tid, map) {}
  bool Unwind(size_t, void*) override {
    error_.error_code = BACKTRACE_UNWIND_ERROR_UNSUPPORTED_OPERATION;
    return false;
  }
  bool ReadWord(uint64_t, word_t* out_value) override { *out_value = static_cast<word_t>(-1); return false; }
  size_t Read(uint64_t, uint8_t*, size_t) override { return 0; }

 protected:
  std::string GetFunctionNameRaw(uint64_t, uint64_t* offset) override { *offset = 0; return ""; }
};

}  // namespace

Backtrace::Backtrace(pid_t pid, pid_t tid, BacktraceMap* map)
    : pid_(pid), tid_(tid), map_(map), map_shared_(true) {
  if (map_ == nullptr) {
    map_ = BacktraceMap::Create(pid);
    map_shared_ = false;
  }
}

Backtrace::~Backtrace() {
  if (map_ && !map_shared_) {
    delete map_;
    map_ = nullptr;
  }
}

std::string Backtrace::GetFunctionName(uint64_t pc, uint64_t* offset, const backtrace_map_t* map) {
  backtrace_map_t map_value;
  if (map == nullptr) {
    FillInMap(pc, &map_value);
    map = &map_value;
  }
  if (map->start == 0 || (map->flags & PROT_DEVICE_MAP)) return "";
  return GetFunctionNameRaw(pc, offset);
}

bool Backtrace::VerifyReadWordArgs(uint64_t ptr, word_t* out_value) {
  if (ptr & (sizeof(word_t) - 1)) {
    *out_value = static_cast<word_t>(-1);
    return false;
  }
  return true;
}

std::string Backtrace::FormatFrameData(size_t frame_num) {
  if (frame_num >= frames_.size()) return "";
  return FormatFrameData(&frames_[frame_num]);
}

std::string Backtrace::FormatFrameData(const backtrace_frame_data_t* frame) {
  std::string map_name = BacktraceMap::IsValid(frame->map) ? frame->map.Name() : "<unknown>";
  std::string line(StringPrintf("#%02zu pc %08" PRIx64 "  ", frame->num, frame->rel_pc));
  line += map_name;
  if (frame->map.offset != 0) line += StringPrintf(" (offset 0x%" PRIx64 ")", frame->map.offset);
  if (!frame->func_name.empty()) {
    line += " (" + frame->func_name;
    if (frame->func_offset) line += StringPrintf("+%" PRIu64, frame->func_offset);
    line += ')';
  }
  return line;
}

void Backtrace::FillInMap(uint64_t pc, backtrace_map_t* map) {
  if (map_ != nullptr) map_->FillIn(pc, map);
}

Backtrace* Backtrace::Create(pid_t pid, pid_t tid, BacktraceMap* map) {
  if (pid == BACKTRACE_CURRENT_PROCESS) {
    pid = getpid();
    if (tid == BACKTRACE_CURRENT_THREAD) tid = gettid();
  } else if (tid == BACKTRACE_CURRENT_THREAD) {
    tid = pid;
  }
  return new NoUnwind(pid, tid, map);
}

std::string Backtrace::GetErrorString(BacktraceUnwindError error) {
  switch (error.error_code) {
    case BACKTRACE_UNWIND_NO_ERROR: return "No error";
    case BACKTRACE_UNWIND_ERROR_UNSUPPORTED_OPERATION: return "Attempt to use an unsupported feature";
    default: return StringPrintf("libbacktrace error %d", static_cast<int>(error.error_code));
  }
}

// BacktraceMap.cpp's generic map, as it makes one where no unwinder is (its __APPLE__ branch).
BacktraceMap* BacktraceMap::Create(pid_t pid, bool /*uncached*/) {
  BacktraceMap* map = new BacktraceMap(pid);
  if (!map->Build()) {
    delete map;
    return nullptr;
  }
  return map;
}
