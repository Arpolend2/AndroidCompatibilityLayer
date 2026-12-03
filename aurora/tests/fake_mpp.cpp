#include "../codec_mpp_abi.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace {
struct Packet { int64_t pts = 0; bool eos = false; };
struct Frame { int type; int64_t pts; };
struct Context {
    std::deque<Frame> frames;
    Frame delayed{0, 0};
    bool hasDelayed = false;
    int timeout = 0;
    bool nonblockingSet = false;
};
int mode;
int freed;
int infoReady;
int resets;
int typeSeen;
int putCalls;
int nonblockingGets;
int timedGets;
int nonblockingControls;
int failPut;
Context *lastContext;
std::vector<uint8_t> pixels(48);

int put(void *context, void *packet)
{
    if (mode == 1) return -1;
    if (mode == 7 && putCalls++ == 0) return ACL_MPP_BUFFER_FULL;
    Context *ctx = static_cast<Context *>(context);
    Packet *p = static_cast<Packet *>(packet);
    if (failPut && !p->eos && --failPut == 0) return -1;
    if (p->eos) {
        if (ctx->hasDelayed) { ctx->frames.push_back(ctx->delayed); ctx->hasDelayed = false; }
        ctx->frames.push_back(Frame{2, p->pts});
    }
    else {
        ctx->frames.push_back(Frame{1, p->pts});
        Frame frame{mode == 2 ? 3 : mode == 3 ? 4 : 0, p->pts};
        if (mode == 12) { ctx->delayed = frame; ctx->hasDelayed = true; }
        else ctx->frames.push_back(frame);
    }
    return 0;
}
int get(void *context, void **out)
{
    Context *ctx = static_cast<Context *>(context);
    if (ctx->timeout == 0) ++nonblockingGets;
    else ++timedGets;
    *out = nullptr;
    if (ctx->frames.empty()) return ACL_MPP_TIMEOUT;
    *out = new Frame(ctx->frames.front());
    ctx->frames.pop_front();
    return 0;
}
int reset(void *context)
{
    ++resets;
    if (mode == 8) return -1;
    Context *ctx = static_cast<Context *>(context);
    ctx->frames.clear();
    ctx->hasDelayed = false;
    return 0;
}
int control(void *context, int cmd, void *param)
{
    Context *ctx = static_cast<Context *>(context);
    if (cmd == ACL_MPP_OUTPUT_BLOCK_TIMEOUT) {
        if (!param) return -1;
        const int timeout = *static_cast<int *>(param);
        if (!timeout) ++nonblockingControls;
        if ((mode == 13 && timeout == 0) || (mode == 14 && timeout == 10 && ctx->nonblockingSet))
            return -1;
        ctx->timeout = timeout;
        if (!timeout) ctx->nonblockingSet = true;
    }
    if (cmd == ACL_MPP_INFO_READY) {
        ++infoReady;
        if (mode == 4) return -1;
    }
    return 0;
}
AclMppApi api = {sizeof(AclMppApi), 1, nullptr, put, get, nullptr, nullptr, nullptr,
                 nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, reset, control};
}

extern "C" {
void fake_mpp_mode(int value) { mode = value; freed = infoReady = resets = typeSeen = putCalls = nonblockingGets = timedGets = nonblockingControls = failPut = 0; }
/* The nth packet queued from now on is refused, once. */
void fake_mpp_fail_put(int nth) { failPut = nth; }
int fake_mpp_freed() { return freed; }
int fake_mpp_info_ready() { return infoReady; }
int fake_mpp_resets() { return resets; }
int fake_mpp_coding() { return typeSeen; }
int fake_mpp_nonblocking_gets() { return nonblockingGets; }
int fake_mpp_timed_gets() { return timedGets; }
int fake_mpp_nonblocking_controls() { return nonblockingControls; }
int fake_mpp_deliver_delayed()
{
    if (!lastContext || !lastContext->hasDelayed) return 0;
    lastContext->frames.push_back(lastContext->delayed);
    lastContext->hasDelayed = false;
    return 1;
}
int mpp_create(void **ctx, AclMppApi **out) { lastContext = new Context; *ctx = lastContext; *out = &api; return 0; }
int mpp_init(void *, int, int type) { typeSeen = type; return mode == 5 ? -1 : 0; }
int mpp_destroy(void *ctx) { if (ctx == lastContext) lastContext = nullptr; delete static_cast<Context *>(ctx); return 0; }
#ifndef FAKE_MPP_OMIT_OPTIONAL
int mpp_check_support_format(int, int type) { return mode != 11 && (type == ACL_MPP_AVC || type == ACL_MPP_HEVC) ? 0 : -1; }
#endif
int mpp_packet_init(void **out, void *, size_t) { *out = new Packet; return 0; }
int mpp_packet_deinit(void **packet) { delete static_cast<Packet *>(*packet); *packet = nullptr; return 0; }
void mpp_packet_set_pts(void *packet, int64_t pts) { static_cast<Packet *>(packet)->pts = pts; }
int mpp_packet_set_eos(void *packet) { static_cast<Packet *>(packet)->eos = true; return 0; }
int mpp_frame_deinit(void **frame) { ++freed; delete static_cast<Frame *>(*frame); *frame = nullptr; return 0; }
uint32_t mpp_frame_get_width(void *) { return mode == 17 ? 3 : 4; }
uint32_t mpp_frame_get_height(void *) { return 3; }
uint32_t mpp_frame_get_hor_stride(void *) { return mode == 15 || mode == 18 ? 4 : 8; }
uint32_t mpp_frame_get_ver_stride(void *) { return mode == 18 ? 6 : 4; }
uint32_t mpp_frame_get_offset_x(void *) { return mode == 16 ? 2 : 0; }
uint32_t mpp_frame_get_offset_y(void *) { return mode == 18 ? 2 : 0; }
uint32_t mpp_frame_get_info_change(void *f) { return static_cast<Frame *>(f)->type == 1; }
uint32_t mpp_frame_get_eos(void *f) { return static_cast<Frame *>(f)->type == 2; }
uint32_t mpp_frame_get_errinfo(void *f) { return static_cast<Frame *>(f)->type == 3; }
uint32_t mpp_frame_get_discard(void *f) { return static_cast<Frame *>(f)->type == 4; }
int64_t mpp_frame_get_pts(void *f) { return static_cast<Frame *>(f)->pts; }
int mpp_frame_get_fmt(void *) { return mode == 6 ? 1 : 0; }
#ifndef FAKE_MPP_OMIT_OPTIONAL
int mpp_frame_get_color_range(void *) { return 1; }
int mpp_frame_get_colorspace(void *) { return 1; }
#endif
void *mpp_frame_get_buffer(void *f) { return static_cast<Frame *>(f)->type == 0 ? pixels.data() : nullptr; }
void *mpp_buffer_get_ptr_with_caller(void *p, const char *)
{
    for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<uint8_t>(i);
    return p;
}
int mpp_buffer_get_fd_with_caller(void *, const char *) { return 123; }
size_t mpp_buffer_get_size_with_caller(void *, const char *) { return mode == 9 ? 35 : pixels.size(); }
}
